#include "render/Enhancer.h"

#include "common/Log.h"

#include "shaders/Blend_VSMain.h"
#include "shaders/Enhance_PSMain.h"

bool Enhancer::Init(ID3D11Device* device) {
    device_ = device;
    HRESULT hr = device->CreateVertexShader(FG_SHADER(g_Blend_VSMain), nullptr, &vs_);
    if (SUCCEEDED(hr)) hr = device->CreatePixelShader(FG_SHADER(g_Enhance_PSMain), nullptr, &ps_);
    D3D11_BUFFER_DESC cb{};
    cb.ByteWidth = 16;
    cb.Usage = D3D11_USAGE_DEFAULT;
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (SUCCEEDED(hr)) hr = device->CreateBuffer(&cb, nullptr, &params_);
    D3D11_RASTERIZER_DESC rd{};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.DepthClipEnable = TRUE;
    if (SUCCEEDED(hr)) hr = device->CreateRasterizerState(&rd, &raster_);
    if (FAILED(hr)) {
        Log::Error("Enhancer: failed to create the shader: {}", HrToString(hr));
        ps_.Reset();
    }
    return SUCCEEDED(hr);
}

bool Enhancer::Prepare(UINT width, UINT height) {
    if (!ps_) return false;
    if (rtv_ && width == width_ && height == height_) return true;
    texture_.Reset();
    rtv_.Reset();
    srv_.Reset();
    D3D11_TEXTURE2D_DESC td{};
    td.Width = width;
    td.Height = height;
    td.MipLevels = td.ArraySize = 1;
    td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;  // the same as the captured frames and the overlay
    td.SampleDesc.Count = 1;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    HRESULT hr = device_->CreateTexture2D(&td, nullptr, &texture_);
    if (SUCCEEDED(hr)) hr = device_->CreateShaderResourceView(texture_.Get(), nullptr, &srv_);
    if (SUCCEEDED(hr)) hr = device_->CreateRenderTargetView(texture_.Get(), nullptr, &rtv_);
    if (FAILED(hr)) {
        Log::Error("Enhancer: failed to create the texture: {}", HrToString(hr));
        ps_.Reset();  // do not try again on every picture
        return false;
    }
    width_ = width;
    height_ = height;
    return true;
}

void Enhancer::Draw(ID3D11DeviceContext* ctx, const PictureSettings& s, ID3D11RenderTargetView* out) {
    const float p[4] = {s.sharpness / 100.0f, s.vibrance / 100.0f, s.contrast / 100.0f, s.shadows / 100.0f};
    ctx->UpdateSubresource(params_.Get(), 0, nullptr, p, 0, 0);
    const D3D11_VIEWPORT vp{0, 0, float(width_), float(height_), 0, 1};
    ctx->OMSetRenderTargets(1, &out, nullptr);  // first: the picture must no longer be a target when it is read
    ctx->OMSetBlendState(nullptr, nullptr, 0xFFFFFFFF);
    ctx->IASetInputLayout(nullptr);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx->VSSetShader(vs_.Get(), nullptr, 0);
    ctx->PSSetShader(ps_.Get(), nullptr, 0);
    ctx->PSSetShaderResources(0, 1, srv_.GetAddressOf());
    ctx->PSSetConstantBuffers(0, 1, params_.GetAddressOf());
    ctx->RSSetState(raster_.Get());
    ctx->RSSetViewports(1, &vp);
    ctx->Draw(3, 0);
    ID3D11ShaderResourceView* none = nullptr;
    ctx->PSSetShaderResources(0, 1, &none);
}
