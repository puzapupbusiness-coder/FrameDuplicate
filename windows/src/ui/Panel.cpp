#include "ui/Panel.h"

#include "app/App.h"
#include "app/Settings.h"
#include "common/Common.h"
#include "common/Log.h"
#include "tools/TestScene.h"
#include "ui/Strings.h"

#include <dwmapi.h>
#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>
#include <algorithm>
#include <cstring>
#include <filesystem>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {
constexpr wchar_t kPanelClass[] = L"ElmujaFGenPanel";  // "ElmujaFGen" prefix: QueryTarget skips our own windows
constexpr UINT_PTR kTimerFrame = 1;

double MonitorHz(HWND hwnd) {
    HMONITOR mon = MonitorFromWindow(hwnd ? hwnd : GetDesktopWindow(), MONITOR_DEFAULTTOPRIMARY);
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfoW(mon, &mi);
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1) return dm.dmDisplayFrequency;
    return 60;
}

DWORD WindowsBuild() {
    using Fn = LONG(WINAPI*)(OSVERSIONINFOW*);
    static DWORD build = [] {
        OSVERSIONINFOW vi{};
        vi.dwOSVersionInfoSize = sizeof(vi);
        if (auto fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"))))
            fn(&vi);
        return vi.dwBuildNumber;
    }();
    return build;
}

// Inter font, embedded as RCDATA (res/frameboost.rc)
ImFont* LoadEmbeddedFont(int id, float px) {
    HRSRC r = FindResourceW(nullptr, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10) /* RT_RCDATA */);
    if (!r) return nullptr;
    HGLOBAL g = LoadResource(nullptr, r);
    void* data = g ? LockResource(g) : nullptr;
    const DWORD size = SizeofResource(nullptr, r);
    if (!data || !size) return nullptr;
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;  // resource memory stays valid for the life of the process
    cfg.OversampleH = 2;
    return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(data, int(size), px, &cfg);
}
}  // namespace

// ---------------------------------------------------------------------------
bool Panel::Create(App* app) {
    app_ = app;
    HDC sdc = GetDC(nullptr);
    scale_ = std::max(1.f, GetDeviceCaps(sdc, LOGPIXELSX) / 96.f);
    ReleaseDC(nullptr, sdc);
    SetLanguage(LanguageFromCode(app_->Prefs().language.c_str()));

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = &Panel::WndProcThunk;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hIcon = LoadIconW(wc.hInstance, MAKEINTRESOURCEW(1));
    wc.hIconSm = wc.hIcon;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
    wc.lpszClassName = kPanelClass;
    RegisterClassExW(&wc);

    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    const int W = int(420 * scale_), H = std::min(int(800 * scale_), int(wa.bottom - wa.top - 40 * scale_));
    const int x = wa.right - W - int(28 * scale_), y = wa.top + (wa.bottom - wa.top - H) / 2;
    hwnd_ = CreateWindowExW(WS_EX_APPWINDOW, kPanelClass, L"FrameDuplicate",
                            WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU, x, y, W, H, nullptr,
                            nullptr, wc.hInstance, this);
    if (!hwnd_) return false;
    ApplyBackdrop();
    // re-run WM_NCCALCSIZE so the frame is removed
    SetWindowPos(hwnd_, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);

    DXGI_SWAP_CHAIN_DESC sd{};
    sd.BufferCount = 1;
    sd.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hwnd_;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;  // blt model: DWM keeps our alpha, so the blur shows through
    const D3D_FEATURE_LEVEL fls[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL fl;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, fls, 2,
                                               D3D11_SDK_VERSION, &sd, &swap_, &dev_, &fl, &ctx_);
    if (FAILED(hr))
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, fls, 2,
                                           D3D11_SDK_VERSION, &sd, &swap_, &dev_, &fl, &ctx_);
    if (FAILED(hr)) return false;
    CreateRenderTarget();

    imgui_ = ImGui::CreateContext();
    ImGui::SetCurrentContext(imgui_);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    ApplyPanelStyle(scale_);
    const float px = 15.f * scale_;
    fonts_.regular = LoadEmbeddedFont(101, px);
    fonts_.medium = LoadEmbeddedFont(102, px);
    fonts_.semibold = LoadEmbeddedFont(103, px);
    fonts_.bold = LoadEmbeddedFont(104, px);
    if (!fonts_.regular) fonts_.regular = io.Fonts->AddFontDefault();
    if (!fonts_.medium) fonts_.medium = fonts_.regular;
    if (!fonts_.semibold) fonts_.semibold = fonts_.medium;
    if (!fonts_.bold) fonts_.bold = fonts_.semibold;
    ImGui_ImplWin32_Init(hwnd_);
    ImGui_ImplDX11_Init(dev_, ctx_);

    ShowWindow(hwnd_, SW_SHOWNORMAL);
    UpdateWindow(hwnd_);
    SetTimer(hwnd_, kTimerFrame, 16, nullptr);
    RefreshWindows();
    if (app_->JustUpdated()) {
        char t[200];
        snprintf(t, sizeof t, T(S_UPD_DONE), FB_VERSION);
        message_ = t;
    }
    updater_.Check(false);
    legacyThread_ = std::thread([this] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        auto found = FindLegacyInstalls();
        auto old = FindOldCopies();
        {
            std::lock_guard<std::mutex> lock(legacyMx_);
            legacy_ = std::move(found);
            oldCopies_ = std::move(old);
        }
        legacyDone_ = true;
        CoUninitialize();
    });
    return true;
}

void Panel::ApplyBackdrop() {
    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd_, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
    DWORD corner = 2;  // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd_, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &corner, sizeof(corner));
    // the whole client area is "glass": DWM shows the backdrop wherever our pixels are transparent
    const MARGINS m{-1, -1, -1, -1};
    DwmExtendFrameIntoClientArea(hwnd_, &m);
    const DWORD build = WindowsBuild();
    if (build >= 22621) {
        DWORD type = 3;  // DWMSBT_TRANSIENTWINDOW: acrylic (blur of what is behind the window)
        DwmSetWindowAttribute(hwnd_, 38 /* DWMWA_SYSTEMBACKDROP_TYPE */, &type, sizeof(type));
    } else if (build >= 22000) {
        BOOL mica = TRUE;
        DwmSetWindowAttribute(hwnd_, 1029 /* DWMWA_MICA_EFFECT (21H2) */, &mica, sizeof(mica));
    } else {
        // Windows 10: blur behind via the (undocumented but stable) composition attribute
        struct AccentPolicy { int state, flags; DWORD gradient; int anim; };
        struct CompositionData { int attrib; void* data; SIZE_T size; };
        using Fn = BOOL(WINAPI*)(HWND, CompositionData*);
        if (auto fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute")))) {
            AccentPolicy ap{3 /* ACCENT_ENABLE_BLURBEHIND */, 0, 0, 0};
            CompositionData cd{19 /* WCA_ACCENT_POLICY */, &ap, sizeof(ap)};
            fn(hwnd_, &cd);
        }
    }
}

void Panel::CreateRenderTarget() {
    ID3D11Texture2D* bb = nullptr;
    swap_->GetBuffer(0, IID_PPV_ARGS(&bb));
    if (bb) {
        dev_->CreateRenderTargetView(bb, nullptr, &rtv_);
        bb->Release();
    }
}

void Panel::Destroy() {
    if (legacyThread_.joinable()) legacyThread_.join();
    if (!hwnd_) return;
    KillTimer(hwnd_, kTimerFrame);
    ClearIcons();
    ImGui::SetCurrentContext(imgui_);
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext(imgui_);
    imgui_ = nullptr;
    if (rtv_) rtv_->Release();
    if (swap_) swap_->Release();
    if (ctx_) ctx_->Release();
    if (dev_) dev_->Release();
    rtv_ = nullptr;
    swap_ = nullptr;
    ctx_ = nullptr;
    dev_ = nullptr;
    DestroyWindow(hwnd_);
    hwnd_ = nullptr;
}

void Panel::Show() {
    if (!hwnd_) return;
    ShowWindow(hwnd_, IsIconic(hwnd_) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(hwnd_);
}

LRESULT CALLBACK Panel::WndProcThunk(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        reinterpret_cast<Panel*>(cs->lpCreateParams)->hwnd_ = hwnd;
    }
    auto* p = reinterpret_cast<Panel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (p && p->hwnd_ == hwnd) return p->HandleMessage(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT Panel::HitTest(POINT pt) {
    RECT wr;
    GetWindowRect(hwnd_, &wr);
    POINT cp = pt;
    ScreenToClient(hwnd_, &cp);
    const int x = pt.x - wr.left, y = pt.y - wr.top, w = wr.right - wr.left, h = wr.bottom - wr.top;
    if (!IsZoomed(hwnd_)) {
        const int b = int(7 * scale_);
        const bool l = x < b, r = x >= w - b, t = y < b, bo = y >= h - b;
        if (t && l) return HTTOPLEFT;
        if (t && r) return HTTOPRIGHT;
        if (bo && l) return HTBOTTOMLEFT;
        if (bo && r) return HTBOTTOMRIGHT;
        if (l) return HTLEFT;
        if (r) return HTRIGHT;
        if (t) return HTTOP;
        if (bo) return HTBOTTOM;
    }
    // title bar: draggable except over the traffic lights and the language button
    if (cp.y >= 0 && cp.y < int(vm_.captionHeight) && cp.x > int(vm_.trafficLightsRight) &&
        (vm_.languageButtonLeft <= 0 || cp.x < int(vm_.languageButtonLeft) - 2))
        return HTCAPTION;
    return HTCLIENT;
}

LRESULT Panel::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_NCCALCSIZE:
            if (wp) {
                // no system frame; when maximized keep the content inside the monitor work area
                if (IsZoomed(hwnd_)) {
                    auto* p = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp);
                    const int fx = GetSystemMetrics(SM_CXFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                    const int fy = GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                    p->rgrc[0].left += fx;
                    p->rgrc[0].right -= fx;
                    p->rgrc[0].top += fy;
                    p->rgrc[0].bottom -= fy;
                }
                return 0;
            }
            break;
        case WM_NCHITTEST: {
            const POINT pt{(short)LOWORD(lp), (short)HIWORD(lp)};
            return HitTest(pt);
        }
        case WM_GETMINMAXINFO: {
            auto* mm = reinterpret_cast<MINMAXINFO*>(lp);
            mm->ptMinTrackSize.x = LONG(380 * scale_);
            mm->ptMinTrackSize.y = LONG(720 * scale_);
            return 0;
        }
        case WM_NCACTIVATE:
            active_ = wp != FALSE;
            idleFrames_ = 0;
            return DefWindowProcW(hwnd_, msg, wp, -1);  // -1: don't let DWM repaint a classic caption
        case WM_DWMCOMPOSITIONCHANGED:
            ApplyBackdrop();
            return 0;
        case WM_ERASEBKGND:
            return 1;
    }
    if (imgui_) {
        ImGui::SetCurrentContext(imgui_);
        if (ImGui_ImplWin32_WndProcHandler(hwnd_, msg, wp, lp)) return 1;
        if ((msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || msg == WM_KEYDOWN || msg == WM_CHAR || msg == WM_MOUSELEAVE)
            idleFrames_ = 0;
    }
    switch (msg) {
        case WM_TIMER:
            if (wp == kTimerFrame) Frame();
            return 0;
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED) {
                resizeW_ = LOWORD(lp);
                resizeH_ = HIWORD(lp);
                idleFrames_ = 0;
                // draw right away while the user drags the border (the timer is starved in the sizing loop)
                if (!inFrame_) Frame();
            }
            return 0;
        case WM_CLOSE:
            PostMessageW(app_->MainHwnd(), WM_CLOSE, 0, 0);
            return 0;
        case WM_SYSCOMMAND:
            if ((wp & 0xfff0) == SC_KEYMENU) return 0;
            break;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

void Panel::Frame() {
    // The new version is downloaded: put it in place and start it. Not in the middle of a game.
    if (!inFrame_ && !app_->SessionRunning() && updater_.Get().state == UpdateState::Ready && updater_.Swap() && updater_.Relaunch()) {
        KillTimer(hwnd_, kTimerFrame);
        PostMessageW(app_->MainHwnd(), WM_CLOSE, 0, 0);
        return;
    }
    // a modal loop (window drag, message box) can deliver WM_TIMER while a frame is open
    if (inFrame_ || !hwnd_ || IsIconic(hwnd_) || !IsWindowVisible(hwnd_)) return;
    const bool running = app_->SessionRunning();
    ++idleFrames_;
    // stay light when nothing happens, so the panel does not take GPU time from the game
    if (idleFrames_ > 90 && (idleFrames_ % (active_ ? 2 : 6)) != 0) return;

    ImGui::SetCurrentContext(imgui_);
    if (resizeW_) {
        if (rtv_) {
            rtv_->Release();
            rtv_ = nullptr;
        }
        swap_->ResizeBuffers(0, resizeW_, resizeH_, DXGI_FORMAT_UNKNOWN, 0);
        CreateRenderTarget();
        resizeW_ = resizeH_ = 0;
    }
    if (GetTickCount64() - lastRefresh_ > 2000 && !running) RefreshWindows();
    if (running && GetTickCount64() - lastSample_ > 500) {
        lastSample_ = GetTickCount64();
        const StatsSnapshot s = app_->CurrentStats();
        vm_.fpsHistory.push_back(ImVec2(float(s.captureFps), float(app_->Bypassed() ? s.captureFps : s.outputFps)));
        if (vm_.fpsHistory.size() > 60) vm_.fpsHistory.erase(vm_.fpsHistory.begin());
    }
    if (!running) vm_.fpsHistory.clear();

    inFrame_ = true;
    BuildView();
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    ViewActions act;
    DrawPanel(vm_, act, fonts_, scale_);
    ImGui::Render();
    const float clear[4] = {0, 0, 0, 0};  // transparent: the system blur shows through
    ctx_->OMSetRenderTargets(1, &rtv_, nullptr);
    ctx_->ClearRenderTargetView(rtv_, clear);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    swap_->Present(0, 0);
    inFrame_ = false;
    ApplyActions(act);
}

// ---------------------------------------------------------------------------
void Panel::BuildView() {
    Settings& st = app_->Prefs();
    vm_.active = active_;
    vm_.maximized = IsZoomed(hwnd_) != FALSE;
    vm_.language = Language();
    vm_.running = app_->SessionRunning();
    vm_.bypass = app_->Bypassed();
    vm_.autoFallback = app_->UsingAutoFallback();
    vm_.testScene = app_->TestSceneRunning();
    vm_.mode = !st.generation ? kGenOff : IsFixedMultiplier(st.genMode) ? st.genMode : kGenAuto;
    vm_.picture = st.picture;
    vm_.smart = st.smartBypass;
    vm_.lowLatency = st.lowLatency;
    vm_.halfRate = st.halfRate;
    vm_.protectFps = st.gpuPriority == 0;
    vm_.showStats = st.showStats;
    vm_.vrr = st.vrr;
    vm_.samples = st.saveSamples;
    vm_.forceRun = st.forceRun;
    const UpdateInfo up = updater_.Get();
    vm_.version = FB_VERSION;
    vm_.newVersion = up.version;
    vm_.updatePercent = up.percent;
    switch (up.state) {
        case UpdateState::Checking: vm_.update = up.manual ? ViewModel::kChecking : ViewModel::kNone; break;
        case UpdateState::Current: vm_.update = up.manual ? ViewModel::kCurrent : ViewModel::kNone; break;
        case UpdateState::Available: vm_.update = ViewModel::kAvailable; break;
        case UpdateState::Downloading:
        case UpdateState::Ready: vm_.update = ViewModel::kLoading; break;
        case UpdateState::Failed: vm_.update = up.manual ? ViewModel::kFailed : ViewModel::kNone; break;  // offline at the start: say nothing
        default: vm_.update = ViewModel::kNone;
    }
    vm_.message = message_;
    vm_.messageError = messageError_;
    vm_.gpuBusy = false;
    if (vm_.running) {
        const StatsSnapshot s = app_->CurrentStats();
        vm_.gameFps = s.captureFps;
        vm_.gpuBusy = s.gpuStarved;
        vm_.outFps = s.outputFps;
        vm_.hz = s.refreshHz > 1 ? s.refreshHz : MonitorHz(app_->TargetHwnd());
        vm_.targetTitle = ToUtf8(app_->TargetTitle());
        vm_.targetExe.clear();
        for (const WindowEntry& e : windows_)
            if (e.hwnd == app_->TargetHwnd()) vm_.targetExe = ToUtf8(e.exe);
        vm_.targetIcon = (ImTextureID)(intptr_t)IconFor(app_->TargetHwnd());
        char d[300];
        snprintf(d, sizeof d, "GPU: %s  \xC2\xB7  FrameDuplicate %.1f ms  \xC2\xB7  GPU %s%.0f%%%s", s.gpuName.c_str(), s.gpuFrameMs,
                 s.gpuTotalPct < 0 ? "?" : "", s.gpuTotalPct < 0 ? 0.0 : s.gpuTotalPct, s.gameOnOtherGpu ? "  \xC2\xB7  game on another GPU" : "");
        vm_.diag = d;
    } else {
        vm_.hz = MonitorHz(selected_ ? selected_ : hwnd_);
    }
    vm_.windows.clear();
    vm_.selected = -1;
    for (size_t i = 0; i < windows_.size(); i++) {
        ViewWindow w;
        w.title = ToUtf8(windows_[i].title);
        w.exe = ToUtf8(windows_[i].exe);
        w.minimized = windows_[i].minimized;
        w.icon = (ImTextureID)(intptr_t)IconFor(windows_[i].hwnd);
        if (windows_[i].hwnd == selected_) vm_.selected = int(i);
        vm_.windows.push_back(std::move(w));
    }
    vm_.legacyNames.clear();
    if (legacyDone_) {
        std::lock_guard<std::mutex> lock(legacyMx_);
        for (auto& l : legacy_) vm_.legacyNames.push_back(ToUtf8(l.name));
        vm_.oldCount = int(oldCopies_.paths.size());
        vm_.oldMB = oldCopies_.megabytes;
    }
    vm_.legacyMsg = legacyMsg_;
}

void Panel::ApplyActions(const ViewActions& act) {
    Settings& st = app_->Prefs();
    if (act.select >= 0 && act.select < (int)windows_.size()) selected_ = windows_[act.select].hwnd;
    if (act.languageChanged) {
        SetLanguage(vm_.language);
        st.language = LanguageCode(vm_.language);
        app_->ApplyFromPanel();  // saves settings
        app_->UpdateTrayTip();
    }
    if (act.settingsChanged) {
        st.generation = vm_.mode != kGenOff;
        if (st.generation) st.genMode = vm_.mode;  // "Off" keeps the multiplier for the hotkey
        st.smartBypass = vm_.smart;
        st.lowLatency = vm_.lowLatency;
        st.halfRate = vm_.halfRate;
        st.showStats = vm_.showStats;
        st.vrr = vm_.vrr;
        st.saveSamples = vm_.samples;
        st.forceRun = vm_.forceRun;
        const int prio = vm_.protectFps ? 0 : 1;
        if (prio != st.gpuPriority) app_->SetGpuPriorityFromPanel(prio);
        app_->ApplyFromPanel();
    }
    if (act.pictureChanged || act.pictureDone) {
        st.picture = vm_.picture;
        app_->ApplyPicture(act.pictureDone);
    }
    if (act.cleanup) {
        std::vector<LegacyInstall> leg;
        {
            std::lock_guard<std::mutex> lock(legacyMx_);
            leg = legacy_;
            legacy_.clear();
        }
        int ok = 0, fail = 0;
        for (auto& l : leg) (RemoveLegacyInstall(l.dir) ? ok : fail)++;
        char t[400];
        if (fail == 0)
            snprintf(t, sizeof t, T(S_LEGACY_OK), ok);
        else
            snprintf(t, sizeof t, T(S_LEGACY_PARTIAL), ok, fail);
        legacyMsg_ = t;
    }
    if (act.dismissLegacy) legacyMsg_.clear();
    if (act.recycleOld) {
        OldCopies c;
        {
            std::lock_guard<std::mutex> lock(legacyMx_);
            c = oldCopies_;
            oldCopies_ = {};
        }
        char t[200];
        snprintf(t, sizeof t, T(S_OLD_DONE), RecycleOldCopies(c));
        message_ = t;
        messageError_ = false;
    }
    if (act.checkUpdate) updater_.Check(true);
    if (act.installUpdate) updater_.Download();
    if (act.openWebsite) ShellExecuteW(nullptr, L"open", Updater::kPage, nullptr, nullptr, SW_SHOWNORMAL);
    if (act.toggleTestScene) {
        if (app_->SessionRunning() && app_->TestSceneRunning()) app_->StopFromPanel();
        app_->ToggleTestScene();
        pendingSelectTest_ = app_->TestSceneRunning();
        lastRefresh_ = 0;
    }
    if (act.stop) {
        app_->StopFromPanel();
        message_.clear();
    }
    if (act.start && selected_) StartOn(selected_);
    if (act.minimize) ShowWindow(hwnd_, SW_MINIMIZE);
    if (act.maximize) ShowWindow(hwnd_, IsZoomed(hwnd_) ? SW_RESTORE : SW_MAXIMIZE);
    if (act.close) PostMessageW(app_->MainHwnd(), WM_CLOSE, 0, 0);
    if (act.select >= 0 || act.start || act.stop || act.settingsChanged || act.languageChanged || act.pictureChanged) idleFrames_ = 0;
}

// ---------------------------------------------------------------------------
// Open windows
// ---------------------------------------------------------------------------
void Panel::RefreshWindows() {
    lastRefresh_ = GetTickCount64();
    std::vector<WindowEntry> list;
    struct Ctx { std::vector<WindowEntry>* list; DWORD self; };
    Ctx c{&list, GetCurrentProcessId()};
    EnumWindows([](HWND h, LPARAM lp) -> BOOL {
        auto* c = reinterpret_cast<Ctx*>(lp);
        if (!IsWindowVisible(h) || GetWindow(h, GW_OWNER)) return TRUE;
        const LONG ex = GetWindowLongW(h, GWL_EXSTYLE);
        if (ex & WS_EX_TOOLWINDOW) return TRUE;
        BOOL cloaked = FALSE;
        DwmGetWindowAttribute(h, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
        if (cloaked) return TRUE;
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        wchar_t cls[128] = {};
        GetClassNameW(h, cls, 128);
        if (pid == c->self && wcscmp(cls, kTestSceneClass) != 0) return TRUE;  // our own windows, except the test scene
        if (!wcscmp(cls, L"Progman") || !wcscmp(cls, L"WorkerW") || !wcscmp(cls, L"Shell_TrayWnd") ||
            !wcscmp(cls, L"Windows.UI.Core.CoreWindow"))
            return TRUE;
        wchar_t title[256] = {};
        GetWindowTextW(h, title, 256);
        if (!title[0]) return TRUE;
        const bool minimized = IsIconic(h) != FALSE;
        if (!minimized) {
            RECT rc;
            GetClientRect(h, &rc);
            if (rc.right < 200 || rc.bottom < 150) return TRUE;
        }
        WindowEntry e;
        e.hwnd = h;
        e.title = title;
        e.minimized = minimized;
        if (HANDLE pr = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
            wchar_t path[MAX_PATH * 2] = {};
            DWORD sz = MAX_PATH * 2;
            if (QueryFullProcessImageNameW(pr, 0, path, &sz)) e.exe = std::filesystem::path(path).filename().wstring();
            CloseHandle(pr);
        }
        std::wstring le = e.exe;
        for (auto& ch : le) ch = (wchar_t)towlower(ch);
        if (le == L"applicationframehost.exe" || le == L"textinputhost.exe" || le == L"shellexperiencehost.exe" ||
            le == L"searchhost.exe" || le == L"startmenuexperiencehost.exe" || le == L"systemsettings.exe")
            return TRUE;
        c->list->push_back(e);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&c));

    // drop icons of windows that are gone
    for (auto it = icons_.begin(); it != icons_.end();) {
        const bool alive = std::any_of(list.begin(), list.end(), [&](const WindowEntry& e) { return e.hwnd == it->first; });
        if (!alive) {
            if (it->second) it->second->Release();
            it = icons_.erase(it);
        } else {
            ++it;
        }
    }
    windows_ = std::move(list);
    if (selected_ && !IsWindow(selected_)) selected_ = nullptr;
    if (pendingSelectTest_) {
        for (const WindowEntry& e : windows_) {
            wchar_t cls[128] = {};
            GetClassNameW(e.hwnd, cls, 128);
            if (!wcscmp(cls, kTestSceneClass)) {
                selected_ = e.hwnd;
                pendingSelectTest_ = false;
            }
        }
    }
}

void Panel::ClearIcons() {
    for (auto& [h, srv] : icons_)
        if (srv) srv->Release();
    icons_.clear();
}

ID3D11ShaderResourceView* Panel::IconFor(HWND hwnd) {
    auto it = icons_.find(hwnd);
    if (it != icons_.end()) return it->second;
    ID3D11ShaderResourceView* srv = nullptr;
    HICON icon = nullptr;
    DWORD_PTR res = 0;
    if (SendMessageTimeoutW(hwnd, WM_GETICON, ICON_BIG, 0, SMTO_ABORTIFHUNG, 50, &res) && res) icon = (HICON)res;
    if (!icon && SendMessageTimeoutW(hwnd, WM_GETICON, ICON_SMALL2, 0, SMTO_ABORTIFHUNG, 50, &res) && res) icon = (HICON)res;
    if (!icon) icon = (HICON)GetClassLongPtrW(hwnd, GCLP_HICON);
    if (!icon) icon = (HICON)GetClassLongPtrW(hwnd, GCLP_HICONSM);
    if (icon) {
        const int S = 32;
        BITMAPINFO bi{};
        bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
        bi.bmiHeader.biWidth = S;
        bi.bmiHeader.biHeight = -S;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        void* bits = nullptr;
        HDC dc = CreateCompatibleDC(nullptr);
        HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
        HGDIOBJ old = SelectObject(dc, bmp);
        std::memset(bits, 0, S * S * 4);
        DrawIconEx(dc, 0, 0, icon, S, S, 0, nullptr, DI_NORMAL);
        GdiFlush();
        // BGRA -> RGBA; icons without alpha get opaque pixels where drawn
        auto* px = static_cast<unsigned char*>(bits);
        bool anyAlpha = false;
        for (int i = 0; i < S * S; i++) anyAlpha |= px[i * 4 + 3] != 0;
        for (int i = 0; i < S * S; i++) {
            std::swap(px[i * 4 + 0], px[i * 4 + 2]);
            if (!anyAlpha) px[i * 4 + 3] = (px[i * 4] | px[i * 4 + 1] | px[i * 4 + 2]) ? 255 : 0;
        }
        D3D11_TEXTURE2D_DESC td{};
        td.Width = td.Height = S;
        td.MipLevels = td.ArraySize = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_IMMUTABLE;
        td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA init{bits, S * 4, 0};
        ID3D11Texture2D* tex = nullptr;
        if (SUCCEEDED(dev_->CreateTexture2D(&td, &init, &tex))) {
            dev_->CreateShaderResourceView(tex, nullptr, &srv);
            tex->Release();
        }
        SelectObject(dc, old);
        DeleteObject(bmp);
        DeleteDC(dc);
    }
    icons_[hwnd] = srv;
    return srv;
}

namespace {
// SetForegroundWindow is refused unless our thread shares input with the current foreground thread
void ForceForeground(HWND w) {
    const HWND fg = GetForegroundWindow();
    const DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0, me = GetCurrentThreadId();
    const bool attach = fgThread && fgThread != me && AttachThreadInput(me, fgThread, TRUE);
    SetForegroundWindow(w);
    BringWindowToTop(w);
    SetFocus(w);
    if (attach) AttachThreadInput(me, fgThread, FALSE);
}
// Pump our messages while waiting (the main thread owns the tray and the overlay timers)
void WaitPumping(DWORD ms) {
    const ULONGLONG end = GetTickCount64() + ms;
    while (GetTickCount64() < end) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        MsgWaitForMultipleObjects(0, nullptr, FALSE, 15, QS_ALLINPUT);
    }
}
}  // namespace

void Panel::StartOn(HWND target) {
    message_.clear();
    if (!IsWindow(target)) {
        message_ = T(S_MSG_CLOSED);
        messageError_ = true;
        return;
    }
    // FrameBoost 4.4: get out of the way first. A fullscreen game (e.g. Minecraft) minimizes itself when it
    // loses focus; bring it back and wait until it is really on screen before starting the capture.
    vm_.advancedOpen = false;
    ShowWindow(hwnd_, SW_MINIMIZE);
    if (IsIconic(target)) ShowWindow(target, SW_RESTORE);
    ForceForeground(target);
    for (int i = 0; i < 60; i++) {  // up to ~3 s
        if (IsWindowVisible(target) && !IsIconic(target) && GetForegroundWindow() == target) break;
        if (i % 10 == 9) {
            if (IsIconic(target)) ShowWindow(target, SW_RESTORE);
            ForceForeground(target);
        }
        WaitPumping(50);
    }
    WaitPumping(150);  // let the game redraw at its restored size
    std::wstring why;
    if (!app_->StartFromPanel(target, &why)) {
        char t[600];
        snprintf(t, sizeof t, T(S_MSG_FAILED), ToUtf8(why).c_str());
        message_ = std::string(t) + " " + T(S_FOOTER);
        messageError_ = true;
        ShowWindow(hwnd_, SW_RESTORE);
        ForceForeground(hwnd_);
        return;
    }
    message_ = T(S_MSG_RUNNING);
    messageError_ = false;
}
