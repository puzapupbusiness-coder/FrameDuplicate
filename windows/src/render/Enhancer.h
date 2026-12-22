// Picture page: the last pass over a finished picture (shaders/Enhance.hlsl).
#pragma once
#include "common/Common.h"
#include "render/PictureSettings.h"

#include <d3d11.h>

class Enhancer {
public:
    bool Init(ID3D11Device* device);
    // Makes the texture the picture is drawn into first. False: draw without the pass.
    bool Prepare(UINT width, UINT height);
    ID3D11Texture2D* Texture() const { return texture_.Get(); }
    ID3D11RenderTargetView* Rtv() const { return rtv_.Get(); }
    void Draw(ID3D11DeviceContext* ctx, const PictureSettings& s, ID3D11RenderTargetView* out);

private:
    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11VertexShader> vs_;
    ComPtr<ID3D11PixelShader> ps_;
    ComPtr<ID3D11Buffer> params_;
    ComPtr<ID3D11RasterizerState> raster_;
    ComPtr<ID3D11Texture2D> texture_;
    ComPtr<ID3D11RenderTargetView> rtv_;
    ComPtr<ID3D11ShaderResourceView> srv_;
    UINT width_ = 0, height_ = 0;
};
