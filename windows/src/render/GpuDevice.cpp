#include "render/GpuDevice.h"

#include "common/Log.h"

#include <dxgi1_6.h>

bool GpuDevice::CreateForMonitor(HMONITOR monitor, bool multithreadProtected, bool secondGpu) {
    Reset();

    HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) {
        Log::Error("CreateDXGIFactory2: {}", HrToString(hr));
        return false;
    }

    // Ищем адаптер, у которого среди выходов есть нужный монитор
    for (UINT i = 0; !adapter; ++i) {
        ComPtr<IDXGIAdapter1> a;
        if (factory->EnumAdapters1(i, &a) == DXGI_ERROR_NOT_FOUND) break;
        for (UINT j = 0;; ++j) {
            ComPtr<IDXGIOutput> o;
            if (a->EnumOutputs(j, &o) == DXGI_ERROR_NOT_FOUND) break;
            DXGI_OUTPUT_DESC od{};
            o->GetDesc(&od);
            if (od.Monitor == monitor) {
                adapter = a;
                output = o;
                break;
            }
        }
    }
    if (!adapter) {
        Log::Error("No GPU found for the monitor that shows the window");
        return false;
    }

    // FrameBoost: on laptops the monitor hangs off the weak integrated GPU while games run on the dedicated
    // one. Do the frame generation on the high-performance GPU (the output stays for vblank timing).
    {
        ComPtr<IDXGIFactory6> f6;
        ComPtr<IDXGIAdapter1> fast;
        if (SUCCEEDED(factory.As(&f6)) &&
            SUCCEEDED(f6->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&fast)))) {
            DXGI_ADAPTER_DESC1 a{}, b{};
            adapter->GetDesc1(&a);
            fast->GetDesc1(&b);
            const bool differs = a.AdapterLuid.LowPart != b.AdapterLuid.LowPart || a.AdapterLuid.HighPart != b.AdapterLuid.HighPart;
            if (differs && !(b.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) && b.DedicatedVideoMemory > a.DedicatedVideoMemory) {
                Log::Info("Monitor GPU: {} — using the high-performance GPU instead: {}", ToUtf8(a.Description), ToUtf8(b.Description));
                adapter = fast;
            }
        }
    }

    onSecondGpu = false;
    if (secondGpu) {
        DXGI_ADAPTER_DESC1 mine{};
        adapter->GetDesc1(&mine);
        for (UINT i = 0;; ++i) {
            ComPtr<IDXGIAdapter1> a;
            if (factory->EnumAdapters1(i, &a) == DXGI_ERROR_NOT_FOUND) break;
            DXGI_ADAPTER_DESC1 d{};
            a->GetDesc1(&d);
            if (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
            if (d.AdapterLuid.LowPart == mine.AdapterLuid.LowPart && d.AdapterLuid.HighPart == mine.AdapterLuid.HighPart) continue;
            Log::Info("Second GPU: frame generation on {} (game GPU: {})", ToUtf8(d.Description), ToUtf8(mine.Description));
            adapter = a;
            onSecondGpu = true;
            break;
        }
        if (!onSecondGpu) Log::Warn("Second GPU: no other GPU found — using {}", ToUtf8(mine.Description));
    }

    ComPtr<IDXGIFactory5> f5;
    if (SUCCEEDED(factory.As(&f5))) {
        BOOL allow = FALSE;
        if (SUCCEEDED(f5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allow, sizeof(allow))))
            tearingSupported = allow != FALSE;
    }

    if (!CreateDevice(multithreadProtected)) return false;

    DXGI_ADAPTER_DESC1 ad{};
    adapter->GetDesc1(&ad);
    Log::Info("GPU: {} (VRAM {} MB), tearing: {}", ToUtf8(adapterName), ad.DedicatedVideoMemory / (1024 * 1024),
              tearingSupported);
    return true;
}

bool GpuDevice::CreateOnSameAdapter(const GpuDevice& other, bool multithreadProtected) {
    Reset();
    factory = other.factory;
    adapter = other.adapter;
    output = other.output;
    tearingSupported = other.tearingSupported;
    return CreateDevice(multithreadProtected);
}

bool GpuDevice::CreateDevice(bool multithreadProtected) {
    DXGI_ADAPTER_DESC1 ad{};
    adapter->GetDesc1(&ad);
    adapterName = ad.Description;

    UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#ifdef _DEBUG
    flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    HRESULT hr = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags, levels,
                                   UINT(std::size(levels)), D3D11_SDK_VERSION, &device, nullptr, &context);
#ifdef _DEBUG
    if (FAILED(hr)) {
        // Отладочный слой не установлен (компонент «Graphics Tools») — работаем без него
        flags &= ~D3D11_CREATE_DEVICE_DEBUG;
        hr = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags, levels,
                               UINT(std::size(levels)), D3D11_SDK_VERSION, &device, nullptr, &context);
    }
#endif
    if (FAILED(hr)) {
        Log::Error("D3D11CreateDevice: {}", HrToString(hr));
        return false;
    }

    // Если к устройству обращаются несколько потоков (WGC отдаёт кадры из пула потоков),
    // включаем встроенную блокировку D3D11
    if (multithreadProtected) {
        ComPtr<ID3D11Multithread> mt;
        if (SUCCEEDED(context.As(&mt))) mt->SetMultithreadProtected(TRUE);
    }
    return true;
}

const char* GpuPriorityName(int level) {
    switch (level) {
        case kGpuPriorityRealtime: return "realtime";
        case kGpuPriorityHigh: return "high";
        case kGpuPriorityAbove: return "above normal";
        default: return "normal";
    }
}

int SetProcessGpuPriority(int level) {
    // Функция из gdi32.dll (тонкая обёртка над ядром графики); в заголовках SDK её прототип
    // лежит в d3dkmthk.h, поэтому берём адрес вручную.
    // Значения D3DKMT_SCHEDULINGPRIORITYCLASS: 2 = NORMAL, 4 = HIGH, 5 = REALTIME.
    using SetClassFn = LONG(APIENTRY*)(HANDLE, int);
    const HMODULE gdi = GetModuleHandleW(L"gdi32.dll") ? GetModuleHandleW(L"gdi32.dll") : LoadLibraryW(L"gdi32.dll");
    const auto fn = gdi ? reinterpret_cast<SetClassFn>(GetProcAddress(gdi, "D3DKMTSetProcessSchedulingPriorityClass"))
                        : nullptr;
    if (!fn) {
        Log::Warn("GPU priority: D3DKMTSetProcessSchedulingPriorityClass is unavailable");
        return kGpuPriorityNormal;
    }
    if (level == kGpuPriorityRealtime) {
        if (fn(GetCurrentProcess(), 5) == 0) {
            Log::Info("Process GPU priority: realtime");
            return kGpuPriorityRealtime;
        }
        level = kGpuPriorityHigh;  // система не дала REALTIME — пробуем HIGH
    }
    const LONG status = fn(GetCurrentProcess(), level == kGpuPriorityHigh ? 4 : level == kGpuPriorityAbove ? 3 : 2);
    if (status != 0) {
        Log::Warn("Process GPU priority {} not set: NTSTATUS 0x{:08X}", GpuPriorityName(level), uint32_t(status));
        return kGpuPriorityNormal;
    }
    Log::Info("Process GPU priority: {}", GpuPriorityName(level));
    return level;
}

void GpuDevice::Reset() {
    if (context) context->ClearState();
    context.Reset();
    device.Reset();
    output.Reset();
    adapter.Reset();
    factory.Reset();
    adapterName.clear();
    tearingSupported = false;
}
