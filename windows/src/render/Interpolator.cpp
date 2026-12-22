#include "render/Interpolator.h"

#include "common/Log.h"

#include "shaders/Blend_PSMain.h"
#include "shaders/Blend_VSMain.h"
#include "shaders/Interpolate_PSMain.h"
#include "shaders/Interpolate_SelectCS.h"
#include "shaders/Interpolate_MedianCS.h"

#include <cstring>

namespace {
struct BlendParams {
    float t;
    float pad[3];
};
struct InterpParams {
    float t;
    float errBias;  // добавка к ошибке блока в весах: см. Interpolate.hlsl
    float invW, invH;
    float invGridPixelsX, invGridPixelsY;
    float gridW, gridH;
    float quadSize;  // FrameBoost
    float hudFrames;
    float invLumaW, invLumaH;  // FrameBoost 4.14: 1 / internal (flow) size
    float scale;               // output pixels per internal pixel (1, or 2 at 4K)
    float selT;                // FrameBoost 4.16
    float pad3[2];
};
static_assert(sizeof(InterpParams) % 16 == 0);

// При ошибках блоков около нуля веса кадров — просто по времени; заметная ошибка (блок не нашёлся,
// например его закрыл движущийся объект) быстро уводит вес к другому кадру
constexpr float kErrBias = 0.02f;

HRESULT CreateDynamicCb(ID3D11Device* device, UINT size, ID3D11Buffer** out) {
    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth = size;
    cb.Usage = D3D11_USAGE_DYNAMIC;
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cb.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    return device->CreateBuffer(&cb, nullptr, out);
}

template <typename T>
void Upload(ID3D11DeviceContext* ctx, ID3D11Buffer* buffer, const T& value) {
    D3D11_MAPPED_SUBRESOURCE m{};
    if (SUCCEEDED(ctx->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        memcpy(m.pData, &value, sizeof(T));
        ctx->Unmap(buffer, 0);
    }
}
}  // namespace

bool Interpolator::Init(ID3D11Device* device) {
    HRESULT hr = device->CreateVertexShader(FG_SHADER(g_Blend_VSMain), nullptr, &vs_);
    if (SUCCEEDED(hr)) hr = device->CreatePixelShader(FG_SHADER(g_Blend_PSMain), nullptr, &blendPs_);
    if (SUCCEEDED(hr))
        hr = device->CreatePixelShader(FG_SHADER(g_Interpolate_PSMain), nullptr, &interpPs_);
    if (SUCCEEDED(hr)) hr = device->CreateComputeShader(FG_SHADER(g_Interpolate_SelectCS), nullptr, &selectCs_);
    if (SUCCEEDED(hr)) hr = device->CreateComputeShader(FG_SHADER(g_Interpolate_MedianCS), nullptr, &medianCs_);
    if (SUCCEEDED(hr)) hr = CreateDynamicCb(device, sizeof(BlendParams), &blendParams_);
    if (SUCCEEDED(hr)) hr = CreateDynamicCb(device, sizeof(InterpParams), &interpParams_);

    // Без отсечения граней: полноэкранному треугольнику не важен порядок обхода вершин
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    if (SUCCEEDED(hr)) hr = device->CreateRasterizerState(&rd, &raster_);

    // Билинейная выборка с прижатием к краю: сдвинутые за край точки берут крайний пиксель
    D3D11_SAMPLER_DESC sd{};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    if (SUCCEEDED(hr)) hr = device->CreateSamplerState(&sd, &linear_);

    if (FAILED(hr)) Log::Error("Interpolator: failed to create shaders: {}", HrToString(hr));
    return SUCCEEDED(hr);
}

void Interpolator::DrawFullscreen(ID3D11DeviceContext* ctx, ID3D11PixelShader* ps, ID3D11Buffer* params,
                                  UINT srvCount, ID3D11ShaderResourceView* const* srvs, ID3D11RenderTargetView* rtv,
                                  UINT width, UINT height) {
    const D3D11_VIEWPORT vp{0, 0, float(width), float(height), 0, 1};
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(vs_.Get(), nullptr, 0);
    ctx->PSSetShader(ps, nullptr, 0);
    ctx->PSSetShaderResources(0, srvCount, srvs);
    ctx->PSSetConstantBuffers(0, 1, &params);
    ctx->PSSetSamplers(0, 1, linear_.GetAddressOf());
    ctx->RSSetState(raster_.Get());
    ctx->RSSetViewports(1, &vp);
    ctx->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    ctx->OMSetRenderTargets(1, &rtv, nullptr);
    ctx->Draw(3, 0);

    // Отвязываем входы: кадры — общие текстуры с устройством захвата, поток — UAV в compute-проходах
    ID3D11ShaderResourceView* nullSrv[9] = {};
    ctx->PSSetShaderResources(0, srvCount, nullSrv);
}

void Interpolator::Blend(ID3D11DeviceContext* ctx, ID3D11ShaderResourceView* a, ID3D11ShaderResourceView* b,
                         float t, ID3D11RenderTargetView* rtv, UINT width, UINT height) {
    Upload(ctx, blendParams_.Get(), BlendParams{t, {}});
    ID3D11ShaderResourceView* srvs[2] = {a, b};
    DrawFullscreen(ctx, blendPs_.Get(), blendParams_.Get(), 2, srvs, rtv, width, height);
}

void Interpolator::Interpolate(ID3D11DeviceContext* ctx, ID3D11ShaderResourceView* a, ID3D11ShaderResourceView* b,
                               ID3D11ShaderResourceView* flowAB, ID3D11ShaderResourceView* flowBA,
                               ID3D11ShaderResourceView* lumaA, ID3D11ShaderResourceView* lumaB,
                               ID3D11ShaderResourceView* cutState, ID3D11ShaderResourceView* hudMask, UINT gridW,
                               UINT gridH, float t, ID3D11RenderTargetView* rtv, UINT width, UINT height) {
    InterpParams p{};
    p.t = t;
    p.errBias = profile_.singleCost;  // FrameBoost: the slot now carries the one-frame threshold
    p.hudFrames = float(profile_.hudFrames);
    p.invW = 1.0f / float(width);
    p.invH = 1.0f / float(height);
    p.invLumaW = 1.0f / float(lumaW_ ? lumaW_ : width);
    p.invLumaH = 1.0f / float(lumaH_ ? lumaH_ : height);
    p.scale = float(scale_);
    const bool share = pairKey_ != 0 && t < 1.0f;
    p.selT = share ? 0.5f : t;
    p.invGridPixelsX = 1.0f / float(gridW * 8);
    p.invGridPixelsY = 1.0f / float(gridH * 8);
    p.gridW = float(gridW);
    p.gridH = float(gridH);
    // FrameBoost 4.8: one vector per 2x2 pixels up to 1440p, per 4x4 at 4K (same detail, 4x less work)
    const UINT qs = height > 1600 ? 4 : 2;
    p.quadSize = float(qs);
    Upload(ctx, interpParams_.Get(), p);

    // FrameBoost: per-2x2 vector texture (created on first use / size change)
    const UINT qw = (width + qs - 1) / qs, qh = (height + qs - 1) / qs;
    if (qw != quadW_ || qh != quadH_ || !quadSrv_) {
        quadSrv_.Reset();
        quadUav_.Reset();
        quad2Srv_.Reset();
        quad2Uav_.Reset();
        ComPtr<ID3D11Device> device;
        ctx->GetDevice(&device);
        D3D11_TEXTURE2D_DESC td{};
        td.Width = qw;
        td.Height = qh;
        td.MipLevels = td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        td.SampleDesc.Count = 1;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        ComPtr<ID3D11Texture2D> tex;
        HRESULT hr = device->CreateTexture2D(&td, nullptr, &tex);
        if (SUCCEEDED(hr)) hr = device->CreateShaderResourceView(tex.Get(), nullptr, &quadSrv_);
        if (SUCCEEDED(hr)) hr = device->CreateUnorderedAccessView(tex.Get(), nullptr, &quadUav_);
        ComPtr<ID3D11Texture2D> tex2;
        if (SUCCEEDED(hr)) hr = device->CreateTexture2D(&td, nullptr, &tex2);
        if (SUCCEEDED(hr)) hr = device->CreateShaderResourceView(tex2.Get(), nullptr, &quad2Srv_);
        if (SUCCEEDED(hr)) hr = device->CreateUnorderedAccessView(tex2.Get(), nullptr, &quad2Uav_);
        if (FAILED(hr)) {
            Log::Error("Interpolator: failed to create the vector texture: {}", HrToString(hr));
            quadSrv_.Reset();
            quadUav_.Reset();
            Blend(ctx, a, b, t, rtv, width, height);
            return;
        }
        quadW_ = qw;
        selectedKey_ = 0;  // a new vector texture holds no choice yet
        quadH_ = qh;
    }
    const bool reuse = share && selectedKey_ == pairKey_;
    selectedKey_ = share ? pairKey_ : 0;
    if (!reuse) {
    ID3D11ShaderResourceView* srvs[8] = {a, b, flowAB, flowBA, lumaA, lumaB, cutState, hudMask};
    ctx->CSSetShader(selectCs_.Get(), nullptr, 0);
    ctx->CSSetShaderResources(0, 8, srvs);
    ctx->CSSetSamplers(0, 1, linear_.GetAddressOf());
    ID3D11Buffer* cb = interpParams_.Get();
    ctx->CSSetConstantBuffers(0, 1, &cb);
    ctx->CSSetUnorderedAccessViews(0, 1, quadUav_.GetAddressOf(), nullptr);
    ctx->Dispatch((qw + 7) / 8, (qh + 7) / 8, 1);
    ID3D11UnorderedAccessView* nullUav = nullptr;
    ID3D11ShaderResourceView* nullSrv[8] = {};
    ctx->CSSetUnorderedAccessViews(0, 1, &nullUav, nullptr);
    ctx->CSSetShaderResources(0, 8, nullSrv);
    // FrameBoost 4.19: vector median → second texture
    ID3D11ShaderResourceView* msrvs[9] = {nullptr, nullptr, nullptr, nullptr, lumaA, lumaB, nullptr, nullptr, quadSrv_.Get()};
    ctx->CSSetShader(medianCs_.Get(), nullptr, 0);
    ctx->CSSetShaderResources(0, 9, msrvs);
    ctx->CSSetUnorderedAccessViews(0, 1, quad2Uav_.GetAddressOf(), nullptr);
    ctx->Dispatch((qw + 7) / 8, (qh + 7) / 8, 1);
    ID3D11ShaderResourceView* nullSrv9[9] = {};
    ctx->CSSetUnorderedAccessViews(0, 1, &nullUav, nullptr);
    ctx->CSSetShaderResources(0, 9, nullSrv9);
    }

    ID3D11ShaderResourceView* psSrvs[9] = {a, b, nullptr, nullptr, lumaA, nullptr, cutState, hudMask, quad2Srv_.Get()};
    DrawFullscreen(ctx, interpPs_.Get(), interpParams_.Get(), 9, psSrvs, rtv, width, height);
}
