#include "capture/WgcCapture.h"

#include "capture/DuplicateFilter.h"
#include "capture/FrameRing.h"
#include "common/Log.h"
#include "render/GpuDevice.h"
#include "capture/CaptureScale.h"

#include <windows.h>
#include <inspectable.h>
#include <d3d11.h>
#include <dxgi.h>
#include <algorithm>

// ---------------------------------------------------------------------------
// The few WinRT interfaces WGC needs, declared by hand (vtable order = the Windows metadata order).
// ---------------------------------------------------------------------------
struct SizeInt32 {
    int32_t Width, Height;
};
using HSTRING_ = void*;
using boolean_ = unsigned char;
constexpr int32_t kPixelFormatBGRA8 = 87;  // DirectXPixelFormat::B8G8R8A8UIntNormalized

MIDL_INTERFACE("3628E81B-3CAC-4C60-B7F4-23CE0E0C3356")
IGraphicsCaptureItemInterop : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE CreateForWindow(HWND window, REFIID riid, void** result) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateForMonitor(HMONITOR monitor, REFIID riid, void** result) = 0;
};
MIDL_INTERFACE("79C3F95B-31F7-4EC2-A464-632EF5D30760")
IGraphicsCaptureItem : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_DisplayName(HSTRING_* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_Size(SizeInt32* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_Closed(IUnknown* handler, int64_t* token) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_Closed(int64_t token) = 0;
};
MIDL_INTERFACE("FA50C623-38DA-4B32-ACF3-FA9734AD800E")
IDirect3D11CaptureFrame : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_Surface(IInspectable** value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_SystemRelativeTime(int64_t* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_ContentSize(SizeInt32* value) = 0;
};
MIDL_INTERFACE("814E42A9-F70F-4AD7-939B-FDDCC6EB880D")
IGraphicsCaptureSession : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE StartCapture() = 0;
};
MIDL_INTERFACE("2C39AE40-7D2E-5044-804E-8B6799D4CF9E")
IGraphicsCaptureSession2 : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_IsCursorCaptureEnabled(boolean_* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsCursorCaptureEnabled(boolean_ value) = 0;
};
MIDL_INTERFACE("F2CDD966-22AE-5EA1-9596-3A289344C3BE")
IGraphicsCaptureSession3 : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_IsBorderRequired(boolean_* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_IsBorderRequired(boolean_ value) = 0;
};
// FrameBoost 4.17: Windows 11 24H2+ delivers WGC frames at most every 16.7 ms (60 FPS) unless told otherwise —
// that capped every game at 60 FPS as soon as FrameBoost started (a 240 FPS game showed as 60)
struct WgcTimeSpan { int64_t Duration; };
MIDL_INTERFACE("67C0EA62-1F85-5061-925A-239BE0AC09CB")
IGraphicsCaptureSession5 : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE get_MinUpdateInterval(WgcTimeSpan* value) = 0;
    virtual HRESULT STDMETHODCALLTYPE put_MinUpdateInterval(WgcTimeSpan value) = 0;
};
MIDL_INTERFACE("2224A540-5974-49AA-B232-0882536F4CB5")
IGraphicsCaptureSessionStatics : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE IsSupported(boolean_* result) = 0;
};
MIDL_INTERFACE("24EB6D22-1975-422E-82E7-780DBD8DDF24")
IDirect3D11CaptureFramePool : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE Recreate(IInspectable* device, int32_t pixelFormat, int32_t buffers, SizeInt32 size) = 0;
    virtual HRESULT STDMETHODCALLTYPE TryGetNextFrame(IDirect3D11CaptureFrame** result) = 0;
    virtual HRESULT STDMETHODCALLTYPE add_FrameArrived(IUnknown* handler, int64_t* token) = 0;
    virtual HRESULT STDMETHODCALLTYPE remove_FrameArrived(int64_t token) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateCaptureSession(IGraphicsCaptureItem* item, IGraphicsCaptureSession** result) = 0;
    virtual HRESULT STDMETHODCALLTYPE get_DispatcherQueue(IInspectable** value) = 0;
};
MIDL_INTERFACE("589B103F-6BBC-5DF5-A991-02E28B3B66D5")
IDirect3D11CaptureFramePoolStatics2 : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE CreateFreeThreaded(IInspectable* device, int32_t pixelFormat, int32_t buffers,
                                                         SizeInt32 size, IDirect3D11CaptureFramePool** result) = 0;
};
MIDL_INTERFACE("30D5A829-7FA4-4026-83BB-D75BAE4EA99E")
IClosable : public IInspectable {
    virtual HRESULT STDMETHODCALLTYPE Close() = 0;
};
MIDL_INTERFACE("A9B3D012-3DF2-4EE3-B8D1-8695F457D3C1")
IDirect3DDxgiInterfaceAccess : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetInterface(REFIID iid, void** p) = 0;
};
#ifdef __MINGW32__
__CRT_UUID_DECL(IGraphicsCaptureItemInterop, 0x3628E81B, 0x3CAC, 0x4C60, 0xB7, 0xF4, 0x23, 0xCE, 0x0E, 0x0C, 0x33, 0x56)
__CRT_UUID_DECL(IGraphicsCaptureItem, 0x79C3F95B, 0x31F7, 0x4EC2, 0xA4, 0x64, 0x63, 0x2E, 0xF5, 0xD3, 0x07, 0x60)
__CRT_UUID_DECL(IDirect3D11CaptureFrame, 0xFA50C623, 0x38DA, 0x4B32, 0xAC, 0xF3, 0xFA, 0x97, 0x34, 0xAD, 0x80, 0x0E)
__CRT_UUID_DECL(IGraphicsCaptureSession, 0x814E42A9, 0xF70F, 0x4AD7, 0x93, 0x9B, 0xFD, 0xDC, 0xC6, 0xEB, 0x88, 0x0D)
__CRT_UUID_DECL(IGraphicsCaptureSession2, 0x2C39AE40, 0x7D2E, 0x5044, 0x80, 0x4E, 0x8B, 0x67, 0x99, 0xD4, 0xCF, 0x9E)
__CRT_UUID_DECL(IGraphicsCaptureSession3, 0xF2CDD966, 0x22AE, 0x5EA1, 0x95, 0x96, 0x3A, 0x28, 0x93, 0x44, 0xC3, 0xBE)
__CRT_UUID_DECL(IGraphicsCaptureSession5, 0x67C0EA62, 0x1F85, 0x5061, 0x92, 0x5A, 0x23, 0x9B, 0xE0, 0xAC, 0x09, 0xCB)
__CRT_UUID_DECL(IGraphicsCaptureSessionStatics, 0x2224A540, 0x5974, 0x49AA, 0xB2, 0x32, 0x08, 0x82, 0x53, 0x6F, 0x4C, 0xB5)
__CRT_UUID_DECL(IDirect3D11CaptureFramePool, 0x24EB6D22, 0x1975, 0x422E, 0x82, 0xE7, 0x78, 0x0D, 0xBD, 0x8D, 0xDF, 0x24)
__CRT_UUID_DECL(IDirect3D11CaptureFramePoolStatics2, 0x589B103F, 0x6BBC, 0x5DF5, 0xA9, 0x91, 0x02, 0xE2, 0x8B, 0x3B, 0x66, 0xD5)
__CRT_UUID_DECL(IClosable, 0x30D5A829, 0x7FA4, 0x4026, 0x83, 0xBB, 0xD7, 0x5B, 0xAE, 0x4E, 0xA9, 0x9E)
__CRT_UUID_DECL(IDirect3DDxgiInterfaceAccess, 0xA9B3D012, 0x3DF2, 0x4EE3, 0xB8, 0xD1, 0x86, 0x95, 0xF4, 0x57, 0xD3, 0xC1)

#endif
namespace {
// Windows.Graphics.DirectX.Direct3D11.IDirect3DDevice
const IID kIID_IDirect3DDevice = {0xA37624AB, 0x8D5F, 0x4650, {0x9D, 0x3E, 0x9E, 0xAE, 0x3D, 0x9B, 0xC6, 0x70}};
// TypedEventHandler<Direct3D11CaptureFramePool, IInspectable>
const IID kIID_FrameArrivedHandler = {0x51A947F7, 0x79CF, 0x5A3E, {0xA3, 0xA5, 0x12, 0x89, 0xCF, 0xA6, 0xDF, 0xE8}};
const IID kIID_IAgileObject = {0x94EA2B94, 0xE9CC, 0x49E0, {0xC0, 0xFF, 0xEE, 0x64, 0xCA, 0x8F, 0x5B, 0x90}};

// combase / d3d11 functions, loaded at run time (no import libraries needed)
using RoGetActivationFactoryFn = HRESULT(WINAPI*)(HSTRING_, REFIID, void**);
using WindowsCreateStringFn = HRESULT(WINAPI*)(const wchar_t*, UINT32, HSTRING_*);
using WindowsDeleteStringFn = HRESULT(WINAPI*)(HSTRING_);
using CreateD3DDeviceFn = HRESULT(WINAPI*)(IDXGIDevice*, IInspectable**);

template <class T>
T Proc(const wchar_t* dll, const char* name) {
    HMODULE m = GetModuleHandleW(dll);
    if (!m) m = LoadLibraryW(dll);
    return m ? reinterpret_cast<T>(reinterpret_cast<void*>(GetProcAddress(m, name))) : nullptr;
}

HRESULT Factory(const wchar_t* cls, REFIID iid, void** out) {
    static auto ro = Proc<RoGetActivationFactoryFn>(L"combase.dll", "RoGetActivationFactory");
    static auto mk = Proc<WindowsCreateStringFn>(L"combase.dll", "WindowsCreateString");
    static auto del = Proc<WindowsDeleteStringFn>(L"combase.dll", "WindowsDeleteString");
    if (!ro || !mk || !del) return E_NOTIMPL;
    HSTRING_ s = nullptr;
    HRESULT hr = mk(cls, UINT32(wcslen(cls)), &s);
    if (FAILED(hr)) return hr;
    hr = ro(s, iid, out);
    del(s);
    return hr;
}

// FrameArrived handler: a tiny free-threaded COM object
class FrameHandler final : public IUnknown {
public:
    // A late callback owns only this COM object, never a pointer into Session.
    HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    ~FrameHandler() { if (wake) CloseHandle(wake); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, kIID_FrameArrivedHandler) || IsEqualIID(riid, kIID_IAgileObject)) {
            *ppv = this;
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++refs_; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG r = --refs_;
        if (r == 0) delete this;
        return r;
    }
    // TypedEventHandler::Invoke(sender, args) — the slot right after IUnknown
    virtual HRESULT STDMETHODCALLTYPE Invoke(IInspectable*, IInspectable*) {
        SetEvent(wake);
        return S_OK;
    }


private:
    std::atomic<ULONG> refs_{1};

};
}  // namespace

struct WgcAbi {
    CaptureScale scale;
    UINT divisor = 1;
    ComPtr<IInspectable> device;  // IDirect3DDevice
    ComPtr<IGraphicsCaptureItem> item;
    ComPtr<IDirect3D11CaptureFramePool> pool;
    ComPtr<IGraphicsCaptureSession> session;
    FrameHandler* handler = nullptr;
    int64_t token = 0;
    SizeInt32 poolSize{};
};

bool WgcCapture::Start(GpuDevice& gpu, const TargetInfo& target, FrameRing& ring, DuplicateFilter& dedup) {
    gpu_ = &gpu;
    ring_ = &ring;
    dedup_ = &dedup;
    clientOffset_ = {target.captureRect.left - target.frameBounds.left, target.captureRect.top - target.frameBounds.top};
    abi_ = new WgcAbi();
    auto fail = [&](const char* what, HRESULT hr) {
        Log::Error("WGC: {} ({})", what, HrToString(hr));
        Stop();
        return false;
    };

    if (UINT(target.Width()) == ring.Width()*2 && UINT(target.Height()) == ring.Height()*2) {
        abi_->divisor = 2;
        if (!abi_->scale.Init(gpu.device.Get(),ring)) return fail("could not initialize GPU resize",E_FAIL);
    }
    ComPtr<IGraphicsCaptureSessionStatics> sessionStatics;
    HRESULT hr = Factory(L"Windows.Graphics.Capture.GraphicsCaptureSession", __uuidof(IGraphicsCaptureSessionStatics),
                         reinterpret_cast<void**>(sessionStatics.GetAddressOf()));
    if (FAILED(hr)) return fail("not available on this Windows", hr);
    boolean_ supported = 0;
    sessionStatics->IsSupported(&supported);
    if (!supported) return fail("not supported", E_NOTIMPL);

    // WinRT wrapper of our D3D11 capture device
    static auto createDevice = Proc<CreateD3DDeviceFn>(L"d3d11.dll", "CreateDirect3D11DeviceFromDXGIDevice");
    if (!createDevice) return fail("CreateDirect3D11DeviceFromDXGIDevice missing", E_NOTIMPL);
    ComPtr<IDXGIDevice> dxgi;
    gpu.device.As(&dxgi);
    ComPtr<IInspectable> insp;
    hr = createDevice(dxgi.Get(), insp.GetAddressOf());
    if (SUCCEEDED(hr)) hr = insp->QueryInterface(kIID_IDirect3DDevice, reinterpret_cast<void**>(abi_->device.GetAddressOf()));
    if (FAILED(hr)) return fail("could not wrap the D3D11 device", hr);

    // capture item for the chosen window
    ComPtr<IGraphicsCaptureItemInterop> interop;
    hr = Factory(L"Windows.Graphics.Capture.GraphicsCaptureItem", __uuidof(IGraphicsCaptureItemInterop),
                 reinterpret_cast<void**>(interop.GetAddressOf()));
    if (SUCCEEDED(hr))
        hr = interop->CreateForWindow(target.hwnd, __uuidof(IGraphicsCaptureItem), reinterpret_cast<void**>(abi_->item.GetAddressOf()));
    if (FAILED(hr)) return fail("could not capture this window", hr);
    abi_->item->get_Size(&abi_->poolSize);

    ComPtr<IDirect3D11CaptureFramePoolStatics2> poolStatics;
    hr = Factory(L"Windows.Graphics.Capture.Direct3D11CaptureFramePool", __uuidof(IDirect3D11CaptureFramePoolStatics2),
                 reinterpret_cast<void**>(poolStatics.GetAddressOf()));
    if (SUCCEEDED(hr))
        hr = poolStatics->CreateFreeThreaded(abi_->device.Get(), kPixelFormatBGRA8, abi_->divisor==2 ? 2 : 3, abi_->poolSize, abi_->pool.GetAddressOf());
    if (SUCCEEDED(hr)) hr = abi_->pool->CreateCaptureSession(abi_->item.Get(), abi_->session.GetAddressOf());
    if (FAILED(hr)) return fail("could not create the frame pool", hr);

    // no cursor (the real one is drawn on top anyway) and, on Windows 11, no yellow border
    ComPtr<IGraphicsCaptureSession2> s2;
    if (SUCCEEDED(abi_->session.As(&s2))) s2->put_IsCursorCaptureEnabled(0);
    {   // FrameBoost 4.17: lift the 60 FPS default (1 ms; values below 1 ms fall back to ~50 FPS)
        ComPtr<IGraphicsCaptureSession5> s5;
        if (SUCCEEDED(abi_->session.As(&s5))) {
            const HRESULT h5 = s5->put_MinUpdateInterval(WgcTimeSpan{10000});
            Log::Info("WGC: minimum update interval 1 ms {}", SUCCEEDED(h5) ? "set" : "not accepted");
        } else {
            Log::Info("WGC: no frame-rate cap on this Windows version");
        }
    }
    ComPtr<IGraphicsCaptureSession3> s3;
    if (SUCCEEDED(abi_->session.As(&s3))) {
        if (FAILED(s3->put_IsBorderRequired(0))) Log::Info("WGC: the yellow capture border can't be hidden here");
    }

    running_ = true;
    pubStop_ = false;
    received_ = dropped_ = 0;
    if (!ring.SameDevice()) publisher_ = std::thread([this] { PublisherLoop(); });
    abi_->handler = new FrameHandler();
    if (!abi_->handler->wake) return fail("capture event", HRESULT_FROM_WIN32(GetLastError()));
    worker_ = std::thread([this] {
        const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        SetThreadDescription(GetCurrentThread(), L"FrameDuplicate: WGC latest");
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
        while (running_) {
            if (WaitForSingleObject(abi_->handler->wake, INFINITE) != WAIT_OBJECT_0 || !running_) break;
            DrainLatest();
        }
        if (SUCCEEDED(init)) CoUninitialize();
    });
    hr = abi_->pool->add_FrameArrived(abi_->handler, &abi_->token);
    if (SUCCEEDED(hr)) hr = abi_->session->StartCapture();
    if (FAILED(hr)) return fail("could not start", hr);
    Log::Info("WGC: capturing window {}x{}, client offset ({}, {})", abi_->poolSize.Width, abi_->poolSize.Height,
              clientOffset_.x, clientOffset_.y);
    return true;
}

void WgcCapture::Stop() {
    running_ = false;
    if (worker_.joinable()) {
        SetEvent(abi_->handler->wake);
        worker_.join();
    }
    if (publisher_.joinable()) {
        {
            std::lock_guard lk(pendMutex_);
            pubStop_ = true;
        }
        pendCv_.notify_all();
        publisher_.join();
    }
    {
        std::lock_guard lk(pendMutex_);
        for (Pending& p : pending_) ring_->Publish(p.slot, p.meta, false);  // free the slots
        pending_.clear();
        freeQueries_.clear();
    }
    if (!abi_) return;

    if (abi_->pool && abi_->token) abi_->pool->remove_FrameArrived(abi_->token);
    ComPtr<IClosable> c;
    if (abi_->session && SUCCEEDED(abi_->session.As(&c))) c->Close();
    c.Reset();
    if (abi_->pool && SUCCEEDED(abi_->pool.As(&c))) c->Close();
    if (abi_->handler) abi_->handler->Release();
    delete abi_;
    abi_ = nullptr;
}

void WgcCapture::DrainLatest() {
    ComPtr<IDirect3D11CaptureFrame> frame;
    int64_t arrival = 0;
    // Bound work to one pool. Skip queued history BEFORE touching the GPU.
    const int capacity = abi_->divisor == 2 ? 2 : 3;
    for (int i = 0; i < capacity && running_; ++i) {
        ComPtr<IDirect3D11CaptureFrame> next;
        if (FAILED(abi_->pool->TryGetNextFrame(next.GetAddressOf())) || !next) break;
        arrival = QpcNow();
        ++received_;
        if (frame) {
            ComPtr<IClosable> old;
            if (SUCCEEDED(frame.As(&old))) old->Close();
            ++dropped_;
        }
        frame = std::move(next);
        int64_t stamp = 0;
        // Deliver fresh frames individually. Coalesce only an actual backlog.
        if (SUCCEEDED(frame->get_SystemRelativeTime(&stamp)) && stamp > 0 &&
            QpcToMs(arrival - Hns100ToQpc(stamp)) < 40.0) {
            // Event signals can be coalesced. Drain again after submitting this copy.
            SetEvent(abi_->handler->wake);
            break;
        }
    }
    if (!frame || !running_) return;
    SizeInt32 size{};
    frame->get_ContentSize(&size);
    int64_t when = 0;
    frame->get_SystemRelativeTime(&when);

    ComPtr<IInspectable> surface;
    ComPtr<IDirect3DDxgiInterfaceAccess> access;
    ComPtr<ID3D11Texture2D> texture;
    if (SUCCEEDED(frame->get_Surface(surface.GetAddressOf())) && SUCCEEDED(surface.As(&access)) &&
        SUCCEEDED(access->GetInterface(IID_PPV_ARGS(&texture)))) {
        // cut out the client area (no title bar or border)
        D3D11_BOX box{};
        box.left = UINT(std::clamp<LONG>(clientOffset_.x, 0, size.Width));
        box.top = UINT(std::clamp<LONG>(clientOffset_.y, 0, size.Height));
        box.right = std::min<UINT>(box.left + ring_->Width()*abi_->divisor, UINT(size.Width));
        box.bottom = std::min<UINT>(box.top + ring_->Height()*abi_->divisor, UINT(size.Height));
        box.back = 1;
        if (box.right > box.left && box.bottom > box.top) {
            bool backedUp = false;
            if (!ring_->SameDevice()) {
                std::lock_guard lock(pendMutex_);
                backedUp = pending_.size() >= 2;
            }
            const int slot = backedUp ? -1 : ring_->BeginWrite();
            if (slot < 0) ++dropped_;
            if (slot >= 0 && abi_->divisor==2 && !abi_->scale.Submit(*gpu_,texture.Get(),slot,box)) {
                if (++dropped_ == 1) Log::Warn("WGC: resize skipped, surface unavailable");
                ring_->EndWrite(slot,{},false);
            } else if (slot >= 0) {
                if (abi_->divisor==1) gpu_->context->CopySubresourceRegion(ring_->CaptureTexture(slot), 0, 0, 0, 0, texture.Get(), 0, &box);
                // FrameBoost: no duplicate check here. On Windows 11 WGC sends a frame only when the window
                // presents, and the check waited for the GPU on every frame — with the game holding the GPU
                // at 100% that stall lost frames and dropped the output below the game's frame rate.
                FrameMeta meta;
                meta.captureQpc = Hns100ToQpc(when);
                meta.arrivalQpc = arrival;
                if (ring_->SameDevice()) {
                    // No query/fence round trip: next reads are on the same immediate context.
                    ring_->EndWrite(slot, meta);
                } else {
                    // FrameBoost 4.22: mutex released right after the copy; the frame is published by
                    // PublisherLoop when the GPU has finished the copy, so the render device never waits on it
                    ring_->ReleaseWrite(slot);
                    ComPtr<ID3D11Query> q;
                    {
                        std::lock_guard lk(pendMutex_);
                        if (!freeQueries_.empty()) {
                            q = freeQueries_.front();
                            freeQueries_.pop_front();
                        }
                    }
                    if (!q) {
                        D3D11_QUERY_DESC qd{D3D11_QUERY_EVENT, 0};
                        gpu_->device->CreateQuery(&qd, &q);
                    }
                    if (q) gpu_->context->End(q.Get());
                    gpu_->context->Flush();
                    {
                        std::lock_guard lk(pendMutex_);
                        pending_.push_back({slot, meta, q, QpcNow()});
                    }
                    pendCv_.notify_one();
                }
            }
        }
    }
    ComPtr<IClosable> fc;
    if (SUCCEEDED(frame.As(&fc))) fc->Close();

    // window resized: recreate the pool (the main thread restarts the session on geometry changes)
    if (size.Width != abi_->poolSize.Width || size.Height != abi_->poolSize.Height) {
        abi_->poolSize = size;
        abi_->pool->Recreate(abi_->device.Get(), kPixelFormatBGRA8, abi_->divisor==2 ? 2 : 3, size);
    }
}

void WgcCapture::PublisherLoop() {
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    for (;;) {
        Pending p;
        {
            std::unique_lock lk(pendMutex_);
            pendCv_.wait(lk, [&] { return pubStop_.load() || !pending_.empty(); });
            if (pubStop_) break;
            p = pending_.front();
        }
        // An old copy must still retire before its texture can be recycled.
        const HRESULT status = p.done ? gpu_->context->GetData(p.done.Get(), nullptr, 0,
                                       D3D11_ASYNC_GETDATA_DONOTFLUSH) : E_FAIL;
        const bool ready = status != S_FALSE;
        if (!ready) {
            if (timer) {
                LARGE_INTEGER due;
                due.QuadPart = -5000;  // 0.5 ms
                SetWaitableTimerEx(timer, &due, 0, nullptr, nullptr, nullptr, 0);
                WaitForSingleObject(timer, 2);
            } else {
                Sleep(1);
            }
            continue;
        }
        {
            std::lock_guard lk(pendMutex_);
            if (pubStop_) break;
            pending_.pop_front();
            if (status == S_OK) freeQueries_.push_back(p.done);
        }
        // Newer frames already finished: publish them all in order (handled by the next iterations)
        const bool usable = status == S_OK && QpcToMs(QpcNow() - p.queuedQpc) <= 150.0;
        if (!usable) ++dropped_;
        ring_->Publish(p.slot, p.meta, usable);
    }
    if (timer) CloseHandle(timer);
}
