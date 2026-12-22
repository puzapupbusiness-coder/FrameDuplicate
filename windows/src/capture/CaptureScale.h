#pragma once
#include "capture/FrameRing.h"
#include "render/GpuDevice.h"
#include "common/Log.h"
#include <d3dcompiler.h>

// Record the resize on a separate context. ExecuteCommandList(TRUE) restores
// render state atomically on the multithread-protected immediate context.
struct CaptureScale {
    ComPtr<ID3D11DeviceContext> deferred;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11RenderTargetView> targets[FrameRing::kSlots];
    ComPtr<ID3D11Texture2D> fallback;
    ComPtr<ID3D11ShaderResourceView> fallbackView;
    UINT width = 0, height = 0;
    bool reported = false;
    bool Init(ID3D11Device* device, FrameRing& ring) {
        width = ring.Width(); height = ring.Height();
        const char source[] = R"(
            Texture2D<float4> src : register(t0);
            float4 VS(uint i: SV_VertexID) : SV_Position {
                return float4(float2((i<<1)&2,i&2)*float2(2,-2)+float2(-1,1),0,1);
            }
            float4 PS(float4 pos: SV_Position) : SV_Target {
                int3 p=int3(int2(pos.xy)*2,0);
                return 0.25*(src.Load(p)+src.Load(p+int3(1,0,0))+
                             src.Load(p+int3(0,1,0))+src.Load(p+int3(1,1,0)));
            }
        )";
        ComPtr<ID3DBlob> v,p;
        if (FAILED(device->CreateDeferredContext(0,&deferred)) ||
            FAILED(D3DCompile(source,sizeof(source)-1,nullptr,nullptr,nullptr,"VS","vs_5_0",0,0,&v,nullptr)) ||
            FAILED(D3DCompile(source,sizeof(source)-1,nullptr,nullptr,nullptr,"PS","ps_5_0",0,0,&p,nullptr)) ||
            FAILED(device->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&vs)) ||
            FAILED(device->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,&ps))) return false;
        for (int i=0;i<FrameRing::kSlots;++i)
            if (FAILED(device->CreateRenderTargetView(ring.CaptureTexture(i),nullptr,&targets[i]))) return false;
        return true;
    }
    bool Submit(GpuDevice& gpu, ID3D11Texture2D* tex, int slot, D3D11_BOX box) {
        D3D11_TEXTURE2D_DESC td{};
        tex->GetDesc(&td);
        if (box.right>td.Width || box.bottom>td.Height || box.right-box.left!=2*width ||
            box.bottom-box.top!=2*height) return false;
        ComPtr<ID3D11ShaderResourceView> view;
        if (!box.left && !box.top && (td.BindFlags&D3D11_BIND_SHADER_RESOURCE))
            gpu.device->CreateShaderResourceView(tex,nullptr,&view);
        if (!view) {
            if (!fallbackView) {
                td.Width=width*2; td.Height=height*2; td.MipLevels=td.ArraySize=1;
                td.MiscFlags=td.CPUAccessFlags=0; td.Usage=D3D11_USAGE_DEFAULT;
                td.BindFlags=D3D11_BIND_SHADER_RESOURCE;
                if (FAILED(gpu.device->CreateTexture2D(&td,nullptr,&fallback)) ||
                    FAILED(gpu.device->CreateShaderResourceView(fallback.Get(),nullptr,&fallbackView))) return false;
            }
            deferred->CopySubresourceRegion(fallback.Get(),0,0,0,0,tex,0,&box);
            view=fallbackView;
        }
        if (!reported) {
            Log::Info("WGC resize {}x{} -> {}x{} ({})",width*2,height*2,width,height,
                      view.Get()==fallbackView.Get() ? "crop copy" : "direct surface");
            reported=true;
        }
        const D3D11_VIEWPORT vp{0,0,float(width),float(height),0,1};
        deferred->RSSetViewports(1,&vp);
        deferred->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        deferred->VSSetShader(vs.Get(),nullptr,0);
        deferred->PSSetShader(ps.Get(),nullptr,0);
        deferred->PSSetShaderResources(0,1,view.GetAddressOf());
        deferred->OMSetRenderTargets(1,targets[slot].GetAddressOf(),nullptr);
        deferred->Draw(3,0);
        ComPtr<ID3D11CommandList> list;
        if (FAILED(deferred->FinishCommandList(FALSE,&list))) return false;
        gpu.context->ExecuteCommandList(list.Get(),TRUE);
        return true;
    }
};
