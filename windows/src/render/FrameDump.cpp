#include "render/FrameDump.h"

#include "common/Common.h"
#include "common/Log.h"

#include <wincodec.h>

#include <cstring>
#include <thread>
#include <vector>
#include <objbase.h>

bool SaveTexturePng(ID3D11Device* device, ID3D11DeviceContext* ctx, ID3D11Texture2D* tex,
                    const std::filesystem::path& file) {
    D3D11_TEXTURE2D_DESC d{};
    tex->GetDesc(&d);
    D3D11_TEXTURE2D_DESC sd{};
    sd.Width = d.Width;
    sd.Height = d.Height;
    sd.MipLevels = sd.ArraySize = 1;
    sd.Format = d.Format;
    sd.SampleDesc.Count = 1;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    HRESULT hr = device->CreateTexture2D(&sd, nullptr, &staging);
    if (FAILED(hr)) return false;
    ctx->CopyResource(staging.Get(), tex);

    D3D11_MAPPED_SUBRESOURCE m{};
    hr = ctx->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &m);  // ждёт GPU — для отладки это нормально
    if (FAILED(hr)) return false;
    // Плотная копия строк с непрозрачной альфой: у захваченного рабочего стола альфа бывает нулевой,
    // и PNG вышел бы прозрачным
    const UINT stride = d.Width * 4;
    std::vector<BYTE> pixels(size_t(stride) * d.Height);
    for (UINT y = 0; y < d.Height; ++y) {
        const BYTE* src = static_cast<const BYTE*>(m.pData) + size_t(y) * m.RowPitch;
        BYTE* dst = pixels.data() + size_t(y) * stride;
        memcpy(dst, src, stride);
        for (UINT x = 0; x < d.Width; ++x) dst[x * 4 + 3] = 0xFF;
    }
    ctx->Unmap(staging.Get(), 0);

    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    if (SUCCEEDED(hr)) hr = wic->CreateStream(&stream);
    if (SUCCEEDED(hr)) hr = stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE);
    if (SUCCEEDED(hr)) hr = wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    if (SUCCEEDED(hr)) hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr)) hr = encoder->CreateNewFrame(&frame, nullptr);
    if (SUCCEEDED(hr)) hr = frame->Initialize(nullptr);
    if (SUCCEEDED(hr)) hr = frame->SetSize(d.Width, d.Height);
    // Кодировщик может подменить формат на «ближайший поддерживаемый» — тогда наши данные
    // ему не подходят (так было с 32bppBGR → 24 бита: кадр выходил полосатым)
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&fmt);
    if (SUCCEEDED(hr) && fmt != GUID_WICPixelFormat32bppBGRA) hr = WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT;
    if (SUCCEEDED(hr)) hr = frame->WritePixels(d.Height, stride, UINT(pixels.size()), pixels.data());
    if (SUCCEEDED(hr)) hr = frame->Commit();
    if (SUCCEEDED(hr)) hr = encoder->Commit();

    if (FAILED(hr)) Log::Warn("Failed to save {}: {}", ToUtf8(file.wstring()), HrToString(hr));
    return SUCCEEDED(hr);
}

namespace {
bool EncodePng(const std::vector<BYTE>& pixels, UINT w, UINT h, const std::filesystem::path& file) {
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic));
    if (SUCCEEDED(hr)) hr = wic->CreateStream(&stream);
    if (SUCCEEDED(hr)) hr = stream->InitializeFromFilename(file.c_str(), GENERIC_WRITE);
    if (SUCCEEDED(hr)) hr = wic->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder);
    if (SUCCEEDED(hr)) hr = encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr)) hr = encoder->CreateNewFrame(&frame, nullptr);
    if (SUCCEEDED(hr)) hr = frame->Initialize(nullptr);
    if (SUCCEEDED(hr)) hr = frame->SetSize(w, h);
    WICPixelFormatGUID fmt = GUID_WICPixelFormat32bppBGRA;
    if (SUCCEEDED(hr)) hr = frame->SetPixelFormat(&fmt);
    if (SUCCEEDED(hr) && fmt != GUID_WICPixelFormat32bppBGRA) hr = WINCODEC_ERR_UNSUPPORTEDPIXELFORMAT;
    if (SUCCEEDED(hr)) hr = frame->WritePixels(h, w * 4, UINT(pixels.size()), const_cast<BYTE*>(pixels.data()));
    if (SUCCEEDED(hr)) hr = frame->Commit();
    if (SUCCEEDED(hr)) hr = encoder->Commit();
    if (FAILED(hr)) Log::Warn("Failed to save {}: {}", ToUtf8(file.wstring()), HrToString(hr));
    return SUCCEEDED(hr);
}
}  // namespace

struct AsyncFrameSaver::Job {
    ComPtr<ID3D11Texture2D> staging;
    std::filesystem::path file;
    UINT w = 0, h = 0;
};

void AsyncFrameSaver::Queue(ID3D11Device* device, ID3D11DeviceContext* ctx, ID3D11Texture2D* tex,
                            const std::filesystem::path& file) {
    D3D11_TEXTURE2D_DESC d{};
    tex->GetDesc(&d);
    D3D11_TEXTURE2D_DESC sd{};
    sd.Width = d.Width;
    sd.Height = d.Height;
    sd.MipLevels = sd.ArraySize = 1;
    sd.Format = d.Format;
    sd.SampleDesc.Count = 1;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    auto job = std::make_shared<Job>();
    if (FAILED(device->CreateTexture2D(&sd, nullptr, &job->staging))) return;
    ctx->CopyResource(job->staging.Get(), tex);
    job->file = file;
    job->w = d.Width;
    job->h = d.Height;
    jobs_.push_back(job);
}

void AsyncFrameSaver::Poll(ID3D11DeviceContext* ctx) {
    for (size_t i = 0; i < jobs_.size();) {
        Job& j = *jobs_[i];
        D3D11_MAPPED_SUBRESOURCE m{};
        if (ctx->Map(j.staging.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m) != S_OK) {
            ++i;
            continue;
        }
        const UINT stride = j.w * 4;
        auto pixels = std::make_shared<std::vector<BYTE>>(size_t(stride) * j.h);
        for (UINT y = 0; y < j.h; ++y)
            memcpy(pixels->data() + size_t(y) * stride, static_cast<const BYTE*>(m.pData) + size_t(y) * m.RowPitch, stride);
        ctx->Unmap(j.staging.Get(), 0);
        const UINT w = j.w, h = j.h;
        const std::filesystem::path file = j.file;
        std::thread([pixels, w, h, file] {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            for (size_t k = 3; k < pixels->size(); k += 4) (*pixels)[k] = 0xFF;
            EncodePng(*pixels, w, h, file);
            CoUninitialize();
        }).detach();
        jobs_.erase(jobs_.begin() + i);
        return;  // one per frame: the 33 MB row copy is ~5 ms at 4K
    }
}
