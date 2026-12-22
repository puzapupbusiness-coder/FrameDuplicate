#include "render/OpticalFlow.h"

#include "common/Log.h"

#include "shaders/FlowSearch_CSMain.h"
#include "shaders/HudMask_CSMain.h"
#include "shaders/HudMask_CSPin.h"
#include "shaders/FlowMedian_CSMain.h"
#include "shaders/FlowUpsample_CSMain.h"
#include "shaders/GlobalMotion_CSMain.h"
#include "shaders/Pyramid_DownCS.h"
#include "shaders/Pyramid_LumaCS.h"
#include "shaders/SceneCut_CountCS.h"
#include "shaders/SceneCut_DecideCS.h"

#include <algorithm>

namespace {

constexpr UINT kBlock = 8;
// Самый грубый уровень — не меньше стольких блоков по каждой стороне
constexpr UINT kMinCoarseBlocks = 4;
// Радиус перебора: на самом грубом уровне — полный перебор (±4 пикселя уровня 5 = ±128 полного
// разрешения), на средних — уточнение ±2, на полном разрешении — ±1
constexpr int kCoarseRadius = 3;  // FrameBoost 4.13: with temporal and global candidates 3 is enough (bench +0.07 dB)
constexpr int kMidRadius = 2;
constexpr int kFineRadius = 1;
// Штраф за пиксель отклонения от предсказанного вектора (в единицах средней ошибки яркости 0…1)
constexpr float kLambda = 0.0003f;  // FrameBoost 4.13: weaker smoothness — +0.8 dB on the bench (repeating textures)  // FrameBoost: 0.002 → 0.001 (CPU bench: better with sub-pixel + median)
// FrameBoost: wider comparison window on coarse levels, sub-pixel vectors on the full-resolution level
constexpr int kCoarseOverlap = 4;
// FrameBoost: the search stops at half resolution (level 1) and the vectors are spread onto the
// full-resolution grid. ~25% less work than the original full-resolution search, same quality on the bench.
constexpr int kFinestSearchLevel = 1;
struct UpsampleParams { float scale; float pad[3]; };
// Смена сцены: блок «плохой», если средняя ошибка яркости в обе стороны выше kCutBadError;
// смена сцены — если плохих блоков больше kCutFraction и средняя ошибка блоков выше kCutMeanError.
// Стенд --flow-test: обычные пары — 0–0.1 % плохих блоков и ошибка ~0.000, смены сцены — ~50 % и ~0.12.
constexpr float kCutBadError = 0.10f;
constexpr float kCutFraction = 0.03f;
constexpr float kCutMeanError = 0.045f;

struct CutParams {
    UINT gridW, gridH;
    float badError, cutFraction;
    float cutMeanError;
    float pad[3];
};

struct SearchParams {
    int levelW, levelH;
    int gridW, gridH;
    int coarseW, coarseH;
    int searchRadius;
    int hasCoarse;
    float lambda;
    int overlap;   // FrameBoost
    int subpixel;  // FrameBoost
    float globalScale;  // FrameBoost: global vector → this level (0 = no global candidate)
};
static_assert(sizeof(SearchParams) % 16 == 0);

UINT Groups(UINT n, UINT group) { return (n + group - 1) / group; }

}  // namespace

bool OpticalFlow::Init(ID3D11Device* device, UINT width, UINT height, UINT scale, bool eco) {
    scale = std::max(1u, scale);
    width = (width + scale - 1) / scale;
    height = (height + scale - 1) / scale;
    HRESULT hr = device->CreateComputeShader(FG_SHADER(g_Pyramid_LumaCS), nullptr, &lumaCs_);
    if (SUCCEEDED(hr)) {
        D3D11_SAMPLER_DESC sd{};
        sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
        sd.MaxLOD = D3D11_FLOAT32_MAX;
        hr = device->CreateSamplerState(&sd, &linear_);
    }
    if (SUCCEEDED(hr)) hr = device->CreateComputeShader(FG_SHADER(g_Pyramid_DownCS), nullptr, &downCs_);
    if (SUCCEEDED(hr))
        hr = device->CreateComputeShader(FG_SHADER(g_FlowSearch_CSMain), nullptr, &searchCs_);
    if (SUCCEEDED(hr)) hr = device->CreateComputeShader(FG_SHADER(g_FlowMedian_CSMain), nullptr, &medianCs_);
    if (SUCCEEDED(hr)) hr = device->CreateComputeShader(FG_SHADER(g_FlowUpsample_CSMain), nullptr, &upsampleCs_);
    if (SUCCEEDED(hr)) hr = device->CreateComputeShader(FG_SHADER(g_GlobalMotion_CSMain), nullptr, &globalCs_);

    // Уровни: делим пополам, пока на следующем уровне останется хотя бы kMinCoarseBlocks блоков
    numLevels_ = 0;
    UINT w = width, h = height;
    while (numLevels_ < kMaxLevels) {
        levels_[numLevels_] = {w, h, Groups(w, kBlock), Groups(h, kBlock)};
        ++numLevels_;
        const UINT nw = (w + 1) / 2, nh = (h + 1) / 2;
        if (Groups(nw, kBlock) < kMinCoarseBlocks || Groups(nh, kBlock) < kMinCoarseBlocks) break;
        w = nw;
        h = nh;
    }
    // FrameBoost 4.8: keep the same detail at any resolution — the finest searched level is ~1300 px wide or
    // less (1080p/1440p: level 1, 4K: level 2), the global search runs two levels coarser
    startLevel_ = 0;
    if (numLevels_ > 2) {
        startLevel_ = kFinestSearchLevel;
        while (startLevel_ + 2 < numLevels_ && levels_[startLevel_].w > 1300) ++startLevel_;
    }
    globalLevel_ = std::min(startLevel_ + 2, numLevels_ - 1);
    for (int d = 0; d < 2 && SUCCEEDED(hr); ++d) {  // FrameBoost: global motion result, one uint
        D3D11_BUFFER_DESC gb{};
        gb.ByteWidth = 16;
        gb.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        gb.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
        ComPtr<ID3D11Buffer> buf;
        hr = device->CreateBuffer(&gb, nullptr, &buf);
        D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};
        ud.Format = DXGI_FORMAT_R32_TYPELESS;
        ud.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        ud.Buffer.NumElements = 4;
        ud.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
        if (SUCCEEDED(hr)) hr = device->CreateUnorderedAccessView(buf.Get(), &ud, &globalUav_[d]);
        D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
        sd.Format = DXGI_FORMAT_R32_TYPELESS;
        sd.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
        sd.BufferEx.NumElements = 4;
        sd.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
        if (SUCCEEDED(hr)) hr = device->CreateShaderResourceView(buf.Get(), &sd, &globalSrv_[d]);
    }
    if (SUCCEEDED(hr)) {
        const UpsampleParams up{float(1u << startLevel_), {}};
        D3D11_BUFFER_DESC ub{};
        ub.ByteWidth = sizeof(up);
        ub.Usage = D3D11_USAGE_IMMUTABLE;
        ub.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        const D3D11_SUBRESOURCE_DATA ud{&up, 0, 0};
        hr = device->CreateBuffer(&ub, &ud, &upsampleParams_);
    }

    for (int d = 0; d < 15 && SUCCEEDED(hr); ++d) {  // FrameBoost: temporal candidate parameters
        const float tp[4] = {d == 14 ? 0.f : (d % 2 ? -1.f : 1.f) * (0.5f + 0.25f * (d/2)), 0.f, 0.f, 0.f};
        D3D11_BUFFER_DESC tb{};
        tb.ByteWidth = sizeof(tp);
        tb.Usage = D3D11_USAGE_IMMUTABLE;
        tb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        const D3D11_SUBRESOURCE_DATA td0{tp, 0, 0};
        hr = device->CreateBuffer(&tb, &td0, &temporalParams_[d]);
    }
    hasPrev_ = false;
    for (int l = 0; l < numLevels_ && SUCCEEDED(hr); ++l) {
        const Level& lv = levels_[l];
        // Яркость: R8 — для сравнения блоков точности хватает, а читать вчетверо меньше
        D3D11_TEXTURE2D_DESC td{};
        td.Width = lv.w;
        td.Height = lv.h;
        td.MipLevels = td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8_UNORM;
        td.SampleDesc.Count = 1;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        for (int p = 0; p < 2 && SUCCEEDED(hr); ++p) {
            ComPtr<ID3D11Texture2D> tex;
            hr = device->CreateTexture2D(&td, nullptr, &tex);
            if (SUCCEEDED(hr)) hr = device->CreateShaderResourceView(tex.Get(), nullptr, &pyrSrv_[p][l]);
            if (SUCCEEDED(hr)) hr = device->CreateUnorderedAccessView(tex.Get(), nullptr, &pyrUav_[p][l]);
        }
        // Поток: вектор (x, y), ошибка; float16 — хватает и для дробных значений после сглаживания
        D3D11_TEXTURE2D_DESC fd = td;
        fd.Width = lv.gw;
        fd.Height = lv.gh;
        fd.Format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        for (int d = 0; d < 2 && SUCCEEDED(hr); ++d) {
            ComPtr<ID3D11Texture2D> tex;
            hr = device->CreateTexture2D(&fd, nullptr, &tex);
            if (SUCCEEDED(hr)) hr = device->CreateShaderResourceView(tex.Get(), nullptr, &flowSrv_[d][l]);
            if (SUCCEEDED(hr)) hr = device->CreateUnorderedAccessView(tex.Get(), nullptr, &flowUav_[d][l]);
            flowTex_[d][l] = tex;
            if (d == 0 && SUCCEEDED(hr)) {  // FrameBoost: previous pair's flow
                hr = device->CreateTexture2D(&fd, nullptr, &prevTex_[l]);
                if (SUCCEEDED(hr)) hr = device->CreateShaderResourceView(prevTex_[l].Get(), nullptr, &prevSrv_[l]);
                if (SUCCEEDED(hr)) hr = device->CreateUnorderedAccessView(prevTex_[l].Get(), nullptr, &prevUav_[l]);
            }
            if (l == startLevel_ && SUCCEEDED(hr)) {  // FrameBoost: median-filtered flow of the finest searched level
                ComPtr<ID3D11Texture2D> mt;
                hr = device->CreateTexture2D(&fd, nullptr, &mt);
                if (SUCCEEDED(hr)) hr = device->CreateShaderResourceView(mt.Get(), nullptr, &medSrv_[d]);
                if (SUCCEEDED(hr)) hr = device->CreateUnorderedAccessView(mt.Get(), nullptr, &medUav_[d]);
            }
            if (l == 0 && startLevel_ > 0 && SUCCEEDED(hr)) {  // FrameBoost: flow spread onto the level-0 grid
                ComPtr<ID3D11Texture2D> ot;
                hr = device->CreateTexture2D(&fd, nullptr, &ot);
                if (SUCCEEDED(hr)) hr = device->CreateShaderResourceView(ot.Get(), nullptr, &outSrv_[d]);
                if (SUCCEEDED(hr)) hr = device->CreateUnorderedAccessView(ot.Get(), nullptr, &outUav_[d]);
            }
        }

        const bool coarsest = l == numLevels_ - 1;
        SearchParams sp{};
        sp.levelW = int(lv.w);
        sp.levelH = int(lv.h);
        sp.gridW = int(lv.gw);
        sp.gridH = int(lv.gh);
        sp.coarseW = coarsest ? 1 : int(levels_[l + 1].gw);
        sp.coarseH = coarsest ? 1 : int(levels_[l + 1].gh);
        sp.searchRadius = coarsest ? kCoarseRadius : (l == startLevel_ ? kFineRadius : kMidRadius);
        sp.hasCoarse = coarsest ? 0 : 1;
        sp.lambda = kLambda;
        sp.overlap = !eco && l > startLevel_ ? kCoarseOverlap : 0;
        sp.subpixel = l == startLevel_ ? 1 : 0;
        sp.globalScale = float(1u << globalLevel_) / float(1u << l);
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth = sizeof(sp);
        cb.Usage = D3D11_USAGE_IMMUTABLE;
        cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        const D3D11_SUBRESOURCE_DATA data{&sp, 0, 0};
        if (SUCCEEDED(hr)) hr = device->CreateBuffer(&cb, &data, &params_[l]);
    }

    // Смена сцены: шейдеры, параметры, буфер состояния (UAV для compute, SRV для интерполяции) и копия для CPU
    if (SUCCEEDED(hr)) hr = device->CreateComputeShader(FG_SHADER(g_SceneCut_CountCS), nullptr, &cutCountCs_);
    if (SUCCEEDED(hr))
        hr = device->CreateComputeShader(FG_SHADER(g_SceneCut_DecideCS), nullptr, &cutDecideCs_);
    if (SUCCEEDED(hr)) {
        const CutParams cp{levels_[0].gw, levels_[0].gh, kCutBadError, kCutFraction, kCutMeanError, {}};
        D3D11_BUFFER_DESC cb{};
        cb.ByteWidth = sizeof(cp);
        cb.Usage = D3D11_USAGE_IMMUTABLE;
        cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        const D3D11_SUBRESOURCE_DATA data{&cp, 0, 0};
        hr = device->CreateBuffer(&cb, &data, &cutParams_);
    }
    if (SUCCEEDED(hr)) {
        D3D11_BUFFER_DESC bd{};
        bd.ByteWidth = 32;
        bd.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;
        bd.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
        const UINT zeros[8] = {};
        const D3D11_SUBRESOURCE_DATA data{zeros, 0, 0};
        hr = device->CreateBuffer(&bd, &data, &state_);
    }
    if (SUCCEEDED(hr)) {
        D3D11_UNORDERED_ACCESS_VIEW_DESC ud{};
        ud.Format = DXGI_FORMAT_R32_TYPELESS;
        ud.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        ud.Buffer.NumElements = 8;
        ud.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
        hr = device->CreateUnorderedAccessView(state_.Get(), &ud, &stateUav_);
    }
    if (SUCCEEDED(hr)) {
        D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
        sd.Format = DXGI_FORMAT_R32_TYPELESS;
        sd.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
        sd.BufferEx.NumElements = 8;
        sd.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
        hr = device->CreateShaderResourceView(state_.Get(), &sd, &stateSrv_);
    }
    if (SUCCEEDED(hr)) {
        D3D11_BUFFER_DESC sb{};
        sb.ByteWidth = 32;
        sb.Usage = D3D11_USAGE_STAGING;
        sb.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        hr = device->CreateBuffer(&sb, nullptr, &stateStaging_);
    }

    // Маска HUD: счётчик на пиксель. R32_UINT — единственный целый формат, который любая видеокарта
    // с D3D11 умеет и читать, и писать из compute-шейдера (8 МБ на 1080p)
    if (SUCCEEDED(hr)) hr = device->CreateComputeShader(FG_SHADER(g_HudMask_CSMain), nullptr, &hudCs_);
    if (SUCCEEDED(hr)) hr = device->CreateComputeShader(FG_SHADER(g_HudMask_CSPin), nullptr, &pinCs_);
    if (SUCCEEDED(hr)) {  // FrameBoost: static-element parameters (default profile until SetProfile)
        D3D11_BUFFER_DESC hb{};
        hb.ByteWidth = 48;
        hb.Usage = D3D11_USAGE_DEFAULT;
        hb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        hr = device->CreateBuffer(&hb, nullptr, &hudParams_);
        ComPtr<ID3D11DeviceContext> ic;
        device->GetImmediateContext(&ic);
        if (SUCCEEDED(hr)) SetProfile(ic.Get(), GameProfile{});
    }
    if (SUCCEEDED(hr)) {
        D3D11_TEXTURE2D_DESC td{};
        td.Width = width;
        td.Height = height;
        td.MipLevels = td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R32_UINT;
        td.SampleDesc.Count = 1;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        ComPtr<ID3D11Texture2D> tex;
        hr = device->CreateTexture2D(&td, nullptr, &tex);
        if (SUCCEEDED(hr)) hr = device->CreateShaderResourceView(tex.Get(), nullptr, &hudSrv_);
        if (SUCCEEDED(hr)) hr = device->CreateUnorderedAccessView(tex.Get(), nullptr, &hudUav_);
        ComPtr<ID3D11Texture2D> pin, edge;  // FrameBoost: pin mask and edge history
        if (SUCCEEDED(hr)) hr = device->CreateTexture2D(&td, nullptr, &pin);
        if (SUCCEEDED(hr)) hr = device->CreateShaderResourceView(pin.Get(), nullptr, &pinSrv_);
        if (SUCCEEDED(hr)) hr = device->CreateUnorderedAccessView(pin.Get(), nullptr, &pinUav_);
        td.Format = DXGI_FORMAT_R32_UINT;
        td.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
        if (SUCCEEDED(hr)) hr = device->CreateTexture2D(&td, nullptr, &edge);
        if (SUCCEEDED(hr)) hr = device->CreateUnorderedAccessView(edge.Get(), nullptr, &edgeUav_);
    }

    if (FAILED(hr)) {
        Log::Error("Optical flow: failed to create resources: {}", HrToString(hr));
        return false;
    }
    Log::Info("Optical flow (compute): {} levels, analysis at {}x{} (1/{} of the frame), search from level {}",
              numLevels_, levels_[0].w, levels_[0].h, scale, startLevel_);
    return true;
}

void OpticalFlow::BuildPyramid(ID3D11DeviceContext* ctx, ID3D11ShaderResourceView* frame, int pyramid) {
    ID3D11ShaderResourceView* nullSrv = nullptr;
    ID3D11UnorderedAccessView* nullUav = nullptr;

    ctx->CSSetShader(lumaCs_.Get(), nullptr, 0);
    ctx->CSSetSamplers(0, 1, linear_.GetAddressOf());
    ctx->CSSetShaderResources(0, 1, &frame);
    ctx->CSSetUnorderedAccessViews(0, 1, pyrUav_[pyramid][0].GetAddressOf(), nullptr);
    ctx->Dispatch(Groups(levels_[0].w, 16), Groups(levels_[0].h, 16), 1);

    ctx->CSSetShader(downCs_.Get(), nullptr, 0);
    for (int l = 1; l < numLevels_; ++l) {
        // Прошлый уровень только что был UAV — отвязываем, прежде чем читать его как SRV
        ctx->CSSetUnorderedAccessViews(0, 1, &nullUav, nullptr);
        ctx->CSSetShaderResources(0, 1, pyrSrv_[pyramid][l - 1].GetAddressOf());
        ctx->CSSetUnorderedAccessViews(0, 1, pyrUav_[pyramid][l].GetAddressOf(), nullptr);
        ctx->Dispatch(Groups(levels_[l].w, 16), Groups(levels_[l].h, 16), 1);
    }
    ctx->CSSetUnorderedAccessViews(0, 1, &nullUav, nullptr);
    ctx->CSSetShaderResources(0, 1, &nullSrv);
}

void OpticalFlow::Compute(ID3D11DeviceContext* ctx, int from, int to, int dir, float ratio) {
    ID3D11ShaderResourceView* nullSrv[4] = {};
    ID3D11UnorderedAccessView* nullUav = nullptr;

    ctx->CSSetShader(searchCs_.Get(), nullptr, 0);
    // FrameBoost: global (camera) motion on the 1/8 level, a candidate for every block
    {
        const UINT clear[4] = {0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu};
        ctx->ClearUnorderedAccessViewUint(globalUav_[dir].Get(), clear);
        ID3D11ShaderResourceView* gs[2] = {pyrSrv_[from][globalLevel_].Get(), pyrSrv_[to][globalLevel_].Get()};
        ctx->CSSetShader(globalCs_.Get(), nullptr, 0);
        ctx->CSSetShaderResources(0, 2, gs);
        ctx->CSSetUnorderedAccessViews(0, 1, globalUav_[dir].GetAddressOf(), nullptr);
        ctx->Dispatch(97 * 49, 1, 1);  // one workgroup per candidate shift
        ctx->CSSetUnorderedAccessViews(0, 1, &nullUav, nullptr);
        ctx->CSSetShaderResources(0, 2, nullSrv);
        ctx->CSSetShaderResources(3, 1, globalSrv_[dir].GetAddressOf());
    }
    ctx->CSSetShader(searchCs_.Get(), nullptr, 0);
    // FrameBoost: keep the last A→B flow before this pair overwrites it (A→B runs first for every pair)
    if (dir == 0) {
        if (hasPrevFlow_)
            for (int l = startLevel_; l < numLevels_; ++l) {
                // Rebind the two banks instead of copying every level on every pair.
                std::swap(prevTex_[l], flowTex_[0][l]);
                std::swap(prevSrv_[l], flowSrv_[0][l]);
                std::swap(prevUav_[l], flowUav_[0][l]);
            }
        hasPrev_ = hasPrevFlow_;
        hasPrevFlow_ = true;
    }
    const bool reliable = hasPrev_ && ratio >= .5f && ratio <= 2.f;
    const int bank = reliable ? 2 * int((ratio - .5f)*4.f + .5f) + dir : 14;
    ctx->CSSetConstantBuffers(1, 1, temporalParams_[bank].GetAddressOf());
    for (int l = numLevels_ - 1; l >= startLevel_; --l) {
        ctx->CSSetUnorderedAccessViews(0, 1, &nullUav, nullptr);
        ID3D11ShaderResourceView* srvs[3] = {pyrSrv_[from][l].Get(), pyrSrv_[to][l].Get(),
                                             l + 1 < numLevels_ ? flowSrv_[dir][l + 1].Get() : nullptr};
        ctx->CSSetShaderResources(0, 3, srvs);
        ctx->CSSetShaderResources(4, 1, hasPrev_ ? prevSrv_[l].GetAddressOf() : &nullSrv[0]);
        ctx->CSSetUnorderedAccessViews(0, 1, flowUav_[dir][l].GetAddressOf(), nullptr);
        ctx->CSSetConstantBuffers(0, 1, params_[l].GetAddressOf());
        ctx->Dispatch(Groups(levels_[l].gw, 8), Groups(levels_[l].gh, 8), 1);
    }
    ctx->CSSetUnorderedAccessViews(0, 1, &nullUav, nullptr);
    ctx->CSSetShaderResources(0, 4, nullSrv);
    ctx->CSSetShaderResources(4, 1, nullSrv);

    // FrameBoost: 3x3 vector median of the finest searched level
    ctx->CSSetShader(medianCs_.Get(), nullptr, 0);
    ctx->CSSetShaderResources(0, 1, flowSrv_[dir][startLevel_].GetAddressOf());
    ctx->CSSetUnorderedAccessViews(0, 1, medUav_[dir].GetAddressOf(), nullptr);
    ctx->Dispatch(Groups(levels_[startLevel_].gw, 8), Groups(levels_[startLevel_].gh, 8), 1);
    ctx->CSSetUnorderedAccessViews(0, 1, &nullUav, nullptr);
    ctx->CSSetShaderResources(0, 1, nullSrv);
    // FrameBoost: spread onto the full-resolution block grid
    if (startLevel_ > 0) {
        ctx->CSSetShader(upsampleCs_.Get(), nullptr, 0);
        ctx->CSSetShaderResources(0, 1, medSrv_[dir].GetAddressOf());
        ctx->CSSetUnorderedAccessViews(0, 1, outUav_[dir].GetAddressOf(), nullptr);
        ctx->CSSetConstantBuffers(0, 1, upsampleParams_.GetAddressOf());
        ctx->Dispatch(Groups(levels_[0].gw, 8), Groups(levels_[0].gh, 8), 1);
        ctx->CSSetUnorderedAccessViews(0, 1, &nullUav, nullptr);
        ctx->CSSetShaderResources(0, 1, nullSrv);
    }
}

void OpticalFlow::DetectSceneCut(ID3D11DeviceContext* ctx) {
    ID3D11ShaderResourceView* srvs[2] = {Flow(0), Flow(1)};
    ID3D11ShaderResourceView* nullSrv[2] = {};
    ID3D11UnorderedAccessView* nullUav = nullptr;
    ctx->CSSetShaderResources(0, 2, srvs);
    ctx->CSSetUnorderedAccessViews(0, 1, stateUav_.GetAddressOf(), nullptr);
    ctx->CSSetConstantBuffers(0, 1, cutParams_.GetAddressOf());
    ctx->CSSetShader(cutCountCs_.Get(), nullptr, 0);
    ctx->Dispatch(Groups(levels_[0].gw, 16), Groups(levels_[0].gh, 16), 1);
    ctx->CSSetShader(cutDecideCs_.Get(), nullptr, 0);
    ctx->Dispatch(1, 1, 1);
    ctx->CSSetUnorderedAccessViews(0, 1, &nullUav, nullptr);
    ctx->CSSetShaderResources(0, 2, nullSrv);
}

uint64_t OpticalFlow::PollSceneCuts(ID3D11DeviceContext* ctx) {
    if (statePending_) {
        D3D11_MAPPED_SUBRESOURCE m{};
        if (ctx->Map(stateStaging_.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m) == S_OK) {
            sceneCuts_ = static_cast<const UINT*>(m.pData)[2];
            ctx->Unmap(stateStaging_.Get(), 0);
            statePending_ = false;
        }
    }
    if (!statePending_) {
        ctx->CopyResource(stateStaging_.Get(), state_.Get());
        statePending_ = true;
    }
    return sceneCuts_;
}

bool OpticalFlow::ReadLastCut(ID3D11DeviceContext* ctx, float* badFraction, float* meanError) {
    ctx->CopyResource(stateStaging_.Get(), state_.Get());
    statePending_ = false;
    D3D11_MAPPED_SUBRESOURCE m{};
    if (FAILED(ctx->Map(stateStaging_.Get(), 0, D3D11_MAP_READ, 0, &m))) return false;
    const UINT* v = static_cast<const UINT*>(m.pData);
    const bool cut = v[1] != 0;
    if (badFraction) *badFraction = float(v[3]) / float(levels_[0].gw * levels_[0].gh);
    if (meanError) *meanError = float(v[5]) / 1024.0f;
    ctx->Unmap(stateStaging_.Get(), 0);
    return cut;
}

void OpticalFlow::UpdateHudMask(ID3D11DeviceContext* ctx, ID3D11ShaderResourceView* a, ID3D11ShaderResourceView* b) {
    ID3D11ShaderResourceView* srvs[3] = {a, b, globalSrv_[0].Get()};  // FrameBoost: + camera motion of the last pair
    ID3D11ShaderResourceView* nullSrv[3] = {};
    ID3D11UnorderedAccessView* uavs[3] = {hudUav_.Get(), edgeUav_.Get(), pinUav_.Get()};
    ID3D11UnorderedAccessView* nullUav[3] = {};
    ctx->CSSetShader(hudCs_.Get(), nullptr, 0);
    ctx->CSSetSamplers(0, 1, linear_.GetAddressOf());
    ctx->CSSetConstantBuffers(0, 1, hudParams_.GetAddressOf());
    ctx->CSSetShaderResources(0, 3, srvs);
    ctx->CSSetUnorderedAccessViews(0, 3, uavs, nullptr);
    ctx->Dispatch(Groups(levels_[0].w, 16), Groups(levels_[0].h, 16), 1);
    ctx->CSSetShader(pinCs_.Get(), nullptr, 0);  // FrameBoost: final keep-in-place mask
    ctx->Dispatch(Groups(levels_[0].w, 16), Groups(levels_[0].h, 16), 1);
    ctx->CSSetUnorderedAccessViews(0, 3, nullUav, nullptr);
    ctx->CSSetShaderResources(0, 3, nullSrv);
}

void OpticalFlow::SetProfile(ID3D11DeviceContext* ctx, const GameProfile& p) {
    profile_ = p;
    struct {
        float tolerance, holdDiff;
        uint32_t established, holdDecay, cap;
        float edgeRate, pinEdge;
        uint32_t dilateR, pinFrames, pad[3];
    } d{p.hudTolerance, p.hudHoldDiff, p.hudEstablished, p.hudHoldDecay, p.hudCap, p.edgeRate, p.pinEdge,
        std::max(2u, uint32_t(levels_[0].h * 2 / 1080)), p.hudFrames, {}};
    static_assert(sizeof(d) == 48);
    if (hudParams_) ctx->UpdateSubresource(hudParams_.Get(), 0, nullptr, &d, 0, 0);
}

void OpticalFlow::ResetHudMask(ID3D11DeviceContext* ctx) {
    const UINT zeros[4] = {};
    ctx->ClearUnorderedAccessViewUint(hudUav_.Get(), zeros);
    if (pinUav_) ctx->ClearUnorderedAccessViewUint(pinUav_.Get(), zeros);
    if (edgeUav_) ctx->ClearUnorderedAccessViewUint(edgeUav_.Get(), zeros);
    const UINT unknown[4] = {~0u,~0u,~0u,~0u};
    if (globalUav_[0]) ctx->ClearUnorderedAccessViewUint(globalUav_[0].Get(), unknown);
}
