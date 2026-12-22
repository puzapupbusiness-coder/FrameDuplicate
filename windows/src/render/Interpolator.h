// Построение промежуточного кадра между двумя кадрами игры.
//
// Interpolate — по оптическому потоку (этап 3, shaders/Interpolate.hlsl): каждый пиксель берётся
// из того места кадров A и B, откуда он приехал, с учётом перекрытий.
// Blend — простое смешивание lerp(A, B, t) (этап 2, shaders/Blend.hlsl): запасной вариант,
// движущиеся объекты двоятся.
#pragma once
#include "render/GameProfile.h"

#include "common/Common.h"

#include <d3d11.h>

class Interpolator {
public:
    bool Init(ID3D11Device* device);
    void SetProfile(const GameProfile& p) { profile_ = p; }  // FrameBoost
    // FrameBoost 4.14: flow, luma and the pin mask are at 1/scale of the output size
    void SetScale(UINT scale, UINT lumaW, UINT lumaH) { selectedKey_ = 0; scale_ = scale; lumaW_ = lumaW; lumaH_ = lumaH; }
    // FrameBoost 4.16: several frames of one pair (3x+, Auto) share one vector choice made for the middle
    // moment: the choice was the most expensive part and ran for every frame (Auto at 240 Hz fell behind).
    // pairKey identifies the pair; 0 = don't share.
    void SetPair(uint64_t pairKey) { pairKey_ = pairKey; }

    // Кадр между a (t = 0) и b (t = 1) в rtv размером width × height (размеры кадров такие же)
    void Blend(ID3D11DeviceContext* ctx, ID3D11ShaderResourceView* a, ID3D11ShaderResourceView* b, float t,
               ID3D11RenderTargetView* rtv, UINT width, UINT height);

    // То же по оптическому потоку: flowAB — поток A→B, flowBA — B→A (сетка блоков 8×8 gridW × gridH),
    // lumaA / lumaB — яркость кадров (для выбора вектора в каждой точке), cutState — флаг смены сцены
    // (OpticalFlow::CutState): при смене сцены выводится кадр A; hudMask — маска HUD (OpticalFlow::HudMask)
    void Interpolate(ID3D11DeviceContext* ctx, ID3D11ShaderResourceView* a, ID3D11ShaderResourceView* b,
                     ID3D11ShaderResourceView* flowAB, ID3D11ShaderResourceView* flowBA,
                     ID3D11ShaderResourceView* lumaA, ID3D11ShaderResourceView* lumaB,
                     ID3D11ShaderResourceView* cutState, ID3D11ShaderResourceView* hudMask, UINT gridW, UINT gridH,
                     float t, ID3D11RenderTargetView* rtv, UINT width, UINT height);

private:
    void DrawFullscreen(ID3D11DeviceContext* ctx, ID3D11PixelShader* ps, ID3D11Buffer* params, UINT srvCount,
                        ID3D11ShaderResourceView* const* srvs, ID3D11RenderTargetView* rtv, UINT width, UINT height);

    ComPtr<ID3D11VertexShader> vs_;
    ComPtr<ID3D11PixelShader> blendPs_, interpPs_;
    // FrameBoost: vector choice once per 2x2 pixels (compute), then warp + blend (pixel shader)
    ComPtr<ID3D11ComputeShader> selectCs_, medianCs_;  // FrameBoost 4.19: + 3x3 vector median
    ComPtr<ID3D11ShaderResourceView> quadSrv_;
    ComPtr<ID3D11UnorderedAccessView> quadUav_;
    ComPtr<ID3D11ShaderResourceView> quad2Srv_;
    ComPtr<ID3D11UnorderedAccessView> quad2Uav_;
    UINT quadW_ = 0, quadH_ = 0;
    ComPtr<ID3D11Buffer> blendParams_, interpParams_;
    ComPtr<ID3D11RasterizerState> raster_;
    ComPtr<ID3D11SamplerState> linear_;
    GameProfile profile_;
    UINT scale_ = 1, lumaW_ = 0, lumaH_ = 0;
    uint64_t pairKey_ = 0, selectedKey_ = 0;
};
