#include "app/App.h"
#include "ui/Strings.h"
#include "app/LegacyCleanup.h"
void WarmUpShaders();

#include "common/Common.h"
#include "common/Log.h"
#include "render/GpuDevice.h"
#include "tools/FlowTest.h"

#include <algorithm>
#include <cwchar>
#include <format>
#include <string>
#include <vector>

namespace {

constexpr wchar_t kMainClass[] = L"ElmujaFGenMain";
bool minecraftTest = false;
int activeTicks = 0;
constexpr UINT kTrayMessage = WM_APP + 1;

// Идентификаторы хоткеев, таймеров и пунктов меню
enum : int { kHotkeyToggle = 1, kHotkeyStats = 2, kHotkeyGen = 3, kHotkeyMode = 4 };
enum : UINT_PTR { kTimerTrack = 1, kTimerSelfTestStart = 2, kTimerSelfTestEnd = 3 };
enum : UINT {
    kMenuStop = 100,
    kMenuDda,
    kMenuWgc,
    kMenuClickThrough,
    kMenuStats,
    kMenuCsv,
    kMenuGen,
    kMenuModeX2,
    kMenuModeX3,
    kMenuModeAuto,
    kMenuVrr,
    kMenuLowLatency,
    kMenuPrioRealtime,
    kMenuPrioHigh,
    kMenuPrioNormal,
    kMenuTestScene,
    kMenuOpenLogs,
    kMenuExit,
    kMenuPanel,
};

std::filesystem::path ExeDirectory() {
    std::wstring path(MAX_PATH, L'\0');
    for (;;) {
        const DWORD n = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
        if (n < path.size()) {
            path.resize(n);
            break;
        }
        path.resize(path.size() * 2);
    }
    return std::filesystem::path(path).parent_path();
}

}  // namespace

// ---------------------------------------------------------------------------
// Командная строка
// ---------------------------------------------------------------------------
CommandLine CommandLine::Parse() {
    CommandLine cl;
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (!argv) return cl;
    for (int i = 1; i < argc; ++i) {
        const std::wstring a = argv[i];
        const bool hasValue = i + 1 < argc;
        if (a == L"--selftest" && hasValue)
            cl.selfTestSeconds = std::max(3, _wtoi(argv[++i]));
        else if (a == L"--capture" && hasValue)
            cl.capture = std::wstring(argv[++i]) == L"wgc" ? CaptureMethod::WGC : CaptureMethod::DDA;
        else if (a == L"--click-through" && hasValue)
            cl.clickThrough = std::wstring(argv[++i]) != L"off";
        else if (a == L"--diag-no-exclude")
            cl.diagNoExclude = true;
        else if (a == L"--test-scene")
            cl.testScene = true;
        else if (a == L"--test-fps" && hasValue)
            cl.testFps = std::max(5.0, _wtof(argv[++i]));
        else if (a == L"--mode" && hasValue) {
            const int m = ParseGenMode(ToUtf8(argv[++i]).c_str());
            if (m) cl.genMode = m;
        } else if (a == L"--auto-depth" && hasValue)
            cl.autoDepth = std::clamp(_wtoi(argv[++i]), 0, 2);
        else if (a == L"--low-latency" && hasValue)
            cl.lowLatency = std::wstring(argv[++i]) != L"off";
        else if (a == L"--vrr" && hasValue)
            cl.vrr = std::wstring(argv[++i]) != L"off";
        else if (a == L"--interp" && hasValue)
            cl.useBlend = std::wstring(argv[++i]) == L"blend";
        else if (a == L"--diag-dump")
            cl.diagDump = true;
        else if (a == L"--diag-gpu")
            cl.diagGpu = true;
        else if (a == L"--gpu-priority" && hasValue)
        {
            const std::wstring v = argv[++i];
            cl.gpuPriority = v == L"off" || v == L"normal" ? 0 : v == L"high" ? 1 : 2;
        }
        else if (a == L"--minecraft-test") minecraftTest = true;
        else if (a == L"--after-update" && hasValue) cl.afterUpdate = DWORD(_wtoi(argv[++i]));
        else if (a == L"--test-4k") cl.test4k = true;
        else if (a == L"--scene-only")
            cl.sceneOnly = true;
        else if (a == L"--flow-test" || a == L"--flow-test-eco" || a == L"--flow-test-63") {
            cl.flowTest = true;
            cl.pan63 = a == L"--flow-test-63";
            cl.testEco = a == L"--flow-test-eco";
            int fw = 0, fh = 0;  // необязательный размер: --flow-test 2560x1440
            if (hasValue && swscanf_s(argv[i + 1], L"%dx%d", &fw, &fh) == 2 && fw >= 64 && fh >= 64) {
                cl.flowTestW = fw;
                cl.flowTestH = fh;
                ++i;
            }
        }
        else if (a == L"--test-gpu-load" && hasValue)
            cl.testGpuLoad = std::clamp(_wtoi(argv[++i]), 0, 2000);
    }
    LocalFree(argv);
    return cl;
}

int RunTestSceneProcess(const CommandLine& cmd) {
    const std::filesystem::path logDir = ExeDirectory() / L"logs";
    std::error_code ec;
    std::filesystem::create_directories(logDir, ec);
    Log::Init(logDir / L"testscene.log");  // свой файл: elmujafgen.log занят основным процессом
    TestScene scene;
    int code = 2;
    if (scene.Start(cmd.testFps, cmd.test4k ? 3840 : 960, cmd.test4k ? 2160 : 540, cmd.testGpuLoad)) {
        while (scene.IsRunning()) Sleep(50);  // сцена живёт, пока её окно не закроют (WM_CLOSE)
        code = 0;
    }
    scene.Stop();
    Log::Shutdown();
    return code;
}

int RunFlowTestProcess(const CommandLine& cmd) {
    const std::filesystem::path logDir = ExeDirectory() / L"logs";
    std::error_code ec;
    std::filesystem::create_directories(logDir, ec);
    std::filesystem::remove(logDir / L"flowtest.log", ec);  // каждый прогон стенда — с чистого лога
    Log::Init(logDir / L"flowtest.log");
    Log::Info("==== ElmujaFGen {} flow test ====", FG_VERSION);
    const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);  // WIC — для PNG
    const int code = RunFlowTest(logDir, cmd.flowTestW, cmd.flowTestH, cmd.testEco, cmd.pan63);
    if (SUCCEEDED(coHr)) CoUninitialize();
    Log::Shutdown();
    return code;
}

// ---------------------------------------------------------------------------
// Запуск и цикл сообщений
// ---------------------------------------------------------------------------
int App::Run(const CommandLine& cmd) {
    cmd_ = cmd;
    selfTest_ = cmd.selfTestSeconds > 0;

    exeDir_ = ExeDirectory();
    logDir_ = exeDir_ / L"logs";
    settingsFile_ = exeDir_ / L"settings.json";
    std::error_code ec;
    std::filesystem::create_directories(logDir_, ec);
    Log::Init(logDir_ / L"elmujafgen.log");
    Log::Info("==== ElmujaFGen {} (stage 5) started ====", FG_VERSION);
    {   // FrameBoost 4.22: list the graphics adapters (for a future second-GPU mode)
        ComPtr<IDXGIFactory1> f;
        if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&f)))) {
            ComPtr<IDXGIAdapter1> a;
            for (UINT i = 0; f->EnumAdapters1(i, &a) != DXGI_ERROR_NOT_FOUND; ++i, a.Reset()) {
                DXGI_ADAPTER_DESC1 d{};
                a->GetDesc1(&d);
                Log::Info("Adapter {}: {} ({} MB VRAM){}", i, ToUtf8(d.Description), d.DedicatedVideoMemory >> 20,
                          (d.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) ? " software" : "");
            }
        }
    }

    // First start in this folder: take over the settings of the version used before
    if (!selfTest_ && !std::filesystem::exists(settingsFile_, ec)) {
        const std::wstring from = FindOldSettings(exeDir_.wstring());
        if (!from.empty() && std::filesystem::copy_file(from, settingsFile_, ec)) Log::Info("Settings taken over from {}", ToUtf8(from));
    }
    settings_.Load(settingsFile_);
    if (cmd.capture) settings_.capture = *cmd.capture;
    if (cmd.clickThrough) settings_.clickThrough = *cmd.clickThrough;
    if (cmd.genMode) {
        settings_.generation = *cmd.genMode != kGenOff;
        if (*cmd.genMode != kGenOff) settings_.genMode = *cmd.genMode;
    }
    if (cmd.vrr) settings_.vrr = *cmd.vrr;
    if (cmd.lowLatency) settings_.lowLatency = *cmd.lowLatency;
    if (std::wcsstr(GetCommandLineW(), L"--offload")) settings_.secondGpu = true;
    if (cmd.gpuPriority) settings_.gpuPriority = *cmd.gpuPriority;
    if (!gpuLoad_.Init()) Log::Info("GPU load counters are unavailable — the panel won't show GPU load");

    // Невидимое главное окно: нужно для трея, хоткеев и таймеров
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &App::WndProcThunk;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kMainClass;
    RegisterClassExW(&wc);
    hwnd_ = CreateWindowExW(0, kMainClass, L"ElmujaFGen", WS_OVERLAPPED, 0, 0, 0, 0, nullptr, nullptr,
                            GetModuleHandleW(nullptr), this);
    if (!hwnd_) {
        Log::Error("Failed to create the main window: {}", GetLastError());
        return 1;
    }
    taskbarCreatedMsg_ = RegisterWindowMessageW(L"TaskbarCreated");

    AddTrayIcon();

    const bool hkToggle = RegisterHotKey(hwnd_, kHotkeyToggle, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'F') != FALSE;
    const bool hkStats = RegisterHotKey(hwnd_, kHotkeyStats, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'O') != FALSE;
    // FrameBoost: the multiplier changes only from the panel (stop → choose → start), no mode hotkeys
    const bool hkGen = true, hkMode = true;
    if (!hkToggle || !hkStats || !hkGen || !hkMode) {
        Log::Warn("Hotkeys taken by another program: Ctrl+Alt+F {}, Ctrl+Alt+O {}, Ctrl+Alt+G {}, mode switch {}",
                  hkToggle ? "ok" : "taken", hkStats ? "ok" : "taken", hkGen ? "ok" : "taken",
                  hkMode ? "ok" : "taken");
        if (!selfTest_)
            Notify(L"FrameDuplicate", FromUtf8(T(S_N_HOTKEYS)));
    }

    SetTimer(hwnd_, kTimerTrack, 250, nullptr);

    if (minecraftTest) {
        settings_.forceCapture = cmd.capture && *cmd.capture == CaptureMethod::DDA ? "dda" : "wgc";
        // Test-only: request focus once for the named Forge game. Never draw
        // over another window, nor force input if Windows declines the request.
        HWND game = nullptr;
        EnumWindows([](HWND h, LPARAM data) -> BOOL {
            wchar_t title[256]{};
            if (!GetWindowTextW(h,title,256) || std::wstring(title).find(L"Minecraft* Forge 1.20.1") != 0) return TRUE;
            if (IsIconic(h)) {
                DWORD pid=0;
                GetWindowThreadProcessId(h,&pid);
                HANDLE process=OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION,FALSE,pid);
                wchar_t exe[1024]{}; DWORD len=1024;
                bool match=process && QueryFullProcessImageNameW(process,0,exe,&len) &&
                    std::wstring(exe).ends_with(L"\\javaw.exe");
                if (process) CloseHandle(process);
                if (!match) return TRUE;
                ShowWindowAsync(h,SW_RESTORE);
                *reinterpret_cast<HWND*>(data)=h;
                return FALSE;
            }
            TargetInfo candidate;
            if (!QueryTarget(h,candidate) || candidate.exeName.find(L"javaw.exe")==std::wstring::npos) return TRUE;
            *reinterpret_cast<HWND*>(data)=h;
            return FALSE;
        }, reinterpret_cast<LPARAM>(&game));
        if (game && GetForegroundWindow()!=game) {
            const bool activated = SetForegroundWindow(game) != FALSE;
            Log::Info("Forge test activation request: {}",activated);
        } else Log::Info("Forge valid window: {}",game!=nullptr);
        settings_.saveSamples = settings_.csvLog = false;
        // Keep the selected adapter for controlled comparisons.
        SetTimer(hwnd_, 4, 120000, nullptr);
        Log::Info("Waiting for foreground Minecraft Forge 1.20.1");
    } else if (selfTest_) {
        BeginSelfTest();
    } else {
        if (cmd.testScene) testScene_.Start(cmd.testFps, 1280, 720, cmd.testGpuLoad);
        WarmUpShaders();
        if (!panel_.Create(this))
            Notify(L"FrameDuplicate", L"Panel could not open. Use Ctrl+Alt+F in the game.");
    }

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    StopSession(nullptr);
    panel_.Destroy();
    testScene_.Stop();
    StopSceneProcess();
    UnregisterHotKey(hwnd_, kHotkeyToggle);
    UnregisterHotKey(hwnd_, kHotkeyStats);
    UnregisterHotKey(hwnd_, kHotkeyGen);
    UnregisterHotKey(hwnd_, kHotkeyMode);
    RemoveTrayIcon();
    Log::Info("==== ElmujaFGen exited (code {}) ====", exitCode_);
    Log::Shutdown();
    return exitCode_;
}

LRESULT CALLBACK App::WndProcThunk(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    }
    auto* app = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (app && app->hwnd_ == hwnd) return app->HandleMessage(msg, wp, lp);
    return DefWindowProcW(hwnd, msg, wp, lp);
}

LRESULT App::HandleMessage(UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_HOTKEY:
            if (wp == kHotkeyToggle) {
                ToggleOnForegroundWindow();
            } else if (wp == kHotkeyStats) {
                settings_.showStats = !settings_.showStats;
                SaveSettings();
                if (session_) session_->SetShowStats(settings_.showStats);
            } else if (false) {
            } else if (false) {
                // x2 → x3 → Auto → x2
                SetGenerationMode(settings_.genMode == kGenX2 ? kGenX3 : settings_.genMode == kGenX3 ? kGenX4 : settings_.genMode == kGenX4 ? kGenX6 : settings_.genMode == kGenX6 ? kGenAuto : kGenX2);
            }
            return 0;

        case WM_TIMER:
            if (wp == kTimerTrack) {
                if (minecraftTest && !session_) {
                    TargetInfo t;
                    HWND front = GetForegroundWindow();
                    static int attempts = 0;
                    if (++attempts % 20 == 1) {
                        DWORD pid=0;
                        GetWindowThreadProcessId(front,&pid);
                        std::wstring reason;
                        const bool valid=QueryTarget(front,t,&reason);
                        Log::Info("Forge check: foreground pid {}, valid {}, java {}, reason {}",pid,valid,
                            t.exeName.find(L"javaw.exe") != std::wstring::npos,ToUtf8(reason));
                    }
                    if (front && QueryTarget(front,t) && t.title.find(L"Minecraft* Forge 1.20.1") == 0 &&
                        t.exeName.find(L"javaw.exe") != std::wstring::npos) {
                        if (!StartSession(front)) {exitCode_=2; DestroyWindow(hwnd_); return 0;}
                    }
                }
                TrackTarget();
                if (minecraftTest && session_ && GetForegroundWindow()==target_.hwnd) {
                    if (++activeTicks % 4 == 0) {
                        const auto st = session_->GetStats();
                        Log::Info("Forge sample {} CAP {:.1f} OUT {:.1f} GEN {:.1f} GPU {:.0f}% cost {:.2f} ms latency {:.1f} ms ECO {} paused {}",
                          activeTicks/4, st.captureFps, st.outputFps, st.generatedFps, st.gpuTotalPct, st.gpuGenMs, st.addedLatencyMs, st.economy, st.gpuStarved);
                    }
                    if (activeTicks >= 144) {Log::Info("Forge test complete"); DestroyWindow(hwnd_);}
                }
            } else if (wp == 4 && minecraftTest) {
                Log::Info("Forge test timeout, foreground ticks {}", activeTicks);
                exitCode_ = 2;
                DestroyWindow(hwnd_);
            } else if (wp == kTimerSelfTestStart) {
                KillTimer(hwnd_, kTimerSelfTestStart);
                if (!StartSession(sceneHwnd_)) {
                    exitCode_ = 2;
                    DestroyWindow(hwnd_);
                    return 0;
                }
                SetTimer(hwnd_, kTimerSelfTestEnd, UINT(cmd_.selfTestSeconds) * 1000, nullptr);
            } else if (wp == kTimerSelfTestEnd) {
                KillTimer(hwnd_, kTimerSelfTestEnd);
                FinishSelfTest();
            }
            return 0;

        case kTrayMessage:
            if (LOWORD(lp) == WM_LBUTTONUP && panel_.Hwnd())
                panel_.Show();
            else if (LOWORD(lp) == WM_RBUTTONUP || LOWORD(lp) == WM_LBUTTONUP)
                ShowTrayMenu();
            return 0;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    if (msg == taskbarCreatedMsg_ && taskbarCreatedMsg_ != 0) {
        AddTrayIcon();  // проводник перезапустился — значок надо добавить заново
        return 0;
    }
    return DefWindowProcW(hwnd_, msg, wp, lp);
}

// ---------------------------------------------------------------------------
// Сессия захвата
// ---------------------------------------------------------------------------
void App::ToggleOnForegroundWindow() {
    if (session_) {
        StopSession(nullptr);
        return;
    }
    StartSession(GetForegroundWindow());
}

bool App::StartSession(HWND hwnd) {
    TargetInfo t;
    std::wstring whyNot;
    if (!QueryTarget(hwnd, t, &whyNot)) {
        Log::Warn("Window cannot be captured: {}", ToUtf8(whyNot));
        Notify(FromUtf8(T(S_N_CANT)), whyNot);
        return false;
    }

    SessionConfig cfg;
    cfg.target = t;
    // FrameBoost: on Windows 11 capture only the chosen window (WGC, no yellow border there);
    // Windows 10 would draw a yellow border around it, so it uses Desktop Duplication
    {
        OSVERSIONINFOW vi{};
        vi.dwOSVersionInfoSize = sizeof(vi);
        using Fn = LONG(WINAPI*)(OSVERSIONINFOW*);
        if (auto fn = reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")))) fn(&vi);
        cfg.capture = vi.dwBuildNumber >= 22000 ? CaptureMethod::WGC : CaptureMethod::DDA;
        if (settings_.forceCapture == "dda") cfg.capture = CaptureMethod::DDA;
        if (settings_.forceCapture == "wgc") cfg.capture = CaptureMethod::WGC;
    }
    cfg.clickThrough = settings_.clickThrough;
    cfg.showStats = settings_.showStats;
    cfg.csvLog = settings_.csvLog;
    cfg.logDir = logDir_;
    cfg.selfTest = selfTest_;
    cfg.performanceGuard = settings_.performanceGuard;
    cfg.forceRun = settings_.forceRun;
    cfg.diagNoExclude = cmd_.diagNoExclude;
    cfg.gpuPriority = settings_.gpuPriority;
    if (settings_.forceRun) cfg.gpuPriority = settings_.forceHighOnly ? kGpuPriorityHigh : kGpuPriorityRealtime;  // FrameBoost 4.30 (high without admin)
    cfg.diagGpu = cmd_.diagGpu;
    cfg.genMode = settings_.EffectiveMode();
    cfg.vrr = settings_.vrr;
    cfg.lowLatency = settings_.lowLatency;
    cfg.halfRate = settings_.halfRate;
    cfg.picture = settings_.picture;
    cfg.autoDepth = cmd_.autoDepth;
    cfg.modeHotkey = modeHotkey_;
    cfg.diagDump = cmd_.diagDump;
    cfg.saveSamples = settings_.saveSamples;
    cfg.overlayAlpha = settings_.overlayAlpha;
    cfg.wgcSplit = settings_.wgcSplit;
    cfg.secondGpu = settings_.secondGpu;
    cfg.useBlend = cmd_.useBlend;

    Log::Info("Start: {} \"{}\", {}x{} at ({}, {}), capture {}", ToUtf8(t.exeName), ToUtf8(t.title), t.Width(),
              t.Height(), t.captureRect.left, t.captureRect.top, CaptureMethodName(cfg.capture));

    auto session = std::make_unique<Session>();
    std::string error;
    if (!session->Start(cfg, &error)) {
        Notify(FromUtf8(T(S_N_FAILED)), FromUtf8(error));
        return false;
    }
    session_ = std::move(session);
    target_ = t;
    bypassed_ = false;
    bypassVotes_ = 0;
    fallbackAuto_ = false;
    fallbackVotes_ = 0;
    engineModeSent_ = settings_.EffectiveMode();
    session_->SetBypass(!selfTest_);
    adaptiveHigh_ = false;
    forcePrioSet_ = settings_.forceRun;
    lightTicks_ = heavyTicks_ = 0;
    sessionStartQpc_ = QpcNow();
    baselineDone_ = selfTest_;
    UpdateTrayTip();
    return true;
}

void App::StopSession(const wchar_t* reason) {
    if (!session_) return;
    session_.reset();  // деструктор останавливает и дожидается рендер-потока
    if (reason) {
        Log::Info("Session stopped: {}", ToUtf8(reason));
        Notify(FromUtf8(T(S_N_STOPPED)), reason);
    }
    UpdateTrayTip();
}

void App::RestartSession() {
    if (!session_) return;
    const HWND hwnd = target_.hwnd;
    StopSession(nullptr);
    StartSession(hwnd);
}

// Вызывается 4 раза в секунду: жива ли игра, не сменился ли размер, в фокусе ли она
void App::TrackTarget() {
    if (!session_) return;
    if (!session_->IsRunning()) {
        StopSession(FromUtf8(T(S_N_ERROR)).c_str());
        return;
    }
    if (!IsWindow(target_.hwnd)) {
        StopSession(FromUtf8(T(S_N_WINCLOSED)).c_str());
        return;
    }

    const bool minimized = IsIconic(target_.hwnd) != FALSE;
    if (!minimized) {
        TargetInfo now;
        if (QueryTarget(target_.hwnd, now) && !now.SameGeometry(target_)) {
            Log::Info("Game window moved or resized — restarting capture");
            RestartSession();
            return;
        }
    }

    // Раз в секунду — загрузка видеокарты: всего, игрой и нами (по счётчикам Windows, без доступа к игре)
    if (++trackTicks_ % 4 == 0) {
        DWORD gamePid = 0;
        GetWindowThreadProcessId(target_.hwnd, &gamePid);
        GpuLoadMonitor::Sample load;
        if (gpuLoad_.Measure(gamePid, GetCurrentProcessId(), session_->AdapterLuid(), &load))
        {
            session_->SetGpuLoad(load.total, load.game, load.ours, load.gameOnOtherGpu);
            // FrameBoost 4.28 (back from 4.24): adaptive GPU priority when the user left it at "normal". In a light
            // game our short jobs waited behind the game's frame (Auto at 240 Hz missed refreshes while turning);
            // high priority lets them cut in. Heavy game: back to normal (high cost CS2 frames). Needs 3 s / 2 s
            // in a row, so a short idle moment of the game does not flip it.
            if (settings_.forceRun) {
                // FrameBoost 4.30: busy GPU mode — our short jobs must cut in front of the game's long ones:
                // realtime when FrameBoost runs as administrator, otherwise high (set in ApplyToSession)
            } else if (settings_.gpuPriority == 0 && !load.gameOnOtherGpu) {
                const bool light = load.game < 45.0 && load.total < 80.0;
                const bool heavy = load.game > 65.0 || load.total > 90.0;
                lightTicks_ = light ? lightTicks_ + 1 : 0;
                heavyTicks_ = heavy ? heavyTicks_ + 1 : 0;
                if (!adaptiveHigh_ && lightTicks_ >= 3) {
                    adaptiveHigh_ = true;
                    session_->SetGpuPriority(1);
                    Log::Info("GPU priority: high (game uses {:.0f}% of the GPU)", load.game);
                } else if (adaptiveHigh_ && heavyTicks_ >= 2) {
                    adaptiveHigh_ = false;
                    session_->SetGpuPriority(0);
                    Log::Info("GPU priority: normal (game uses {:.0f}% of the GPU)", load.game);
                }
            }
        }
    }

    UpdateBypass();

    // Оверлей показываем, только когда игра на переднем плане (иначе он закрыл бы другие окна)
    const HWND fg = GetForegroundWindow();
    const bool focused = fg && GetAncestor(fg, GA_ROOTOWNER) == GetAncestor(target_.hwnd, GA_ROOTOWNER);
    session_->SetVisible(!minimized && (focused || selfTest_));
}

// ---------------------------------------------------------------------------
// Трей
// ---------------------------------------------------------------------------
void App::AddTrayIcon() {
    nid_ = {};
    nid_.cbSize = sizeof(nid_);
    nid_.hWnd = hwnd_;
    nid_.uID = 1;
    nid_.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid_.uCallbackMessage = kTrayMessage;
    nid_.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
    wcscpy_s(nid_.szTip, L"FrameDuplicate");
    Shell_NotifyIconW(NIM_ADD, &nid_);
    UpdateTrayTip();
}

void App::RemoveTrayIcon() {
    Shell_NotifyIconW(NIM_DELETE, &nid_);
}

void App::UpdateTrayTip() {
    std::wstring tip = session_ ? L"FrameDuplicate: " + target_.exeName : L"FrameDuplicate";
    nid_.uFlags = NIF_TIP;
    wcsncpy_s(nid_.szTip, tip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid_);
}

void App::Notify(const std::wstring& title, const std::wstring& text) {
    if (selfTest_) return;  // в самопроверке всплывающие уведомления не нужны
    nid_.uFlags = NIF_INFO;
    wcsncpy_s(nid_.szInfoTitle, title.c_str(), _TRUNCATE);
    wcsncpy_s(nid_.szInfo, text.c_str(), _TRUNCATE);
    nid_.dwInfoFlags = NIIF_INFO;
    Shell_NotifyIconW(NIM_MODIFY, &nid_);
}

void App::ShowTrayMenu() {
    HMENU menu = CreatePopupMenu();
    const std::wstring status = session_ ? FromUtf8(T(S_TRAY_RUNNING)) + target_.exeName : FromUtf8(T(S_TRAY_IDLE));
    AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, status.c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuPanel, FromUtf8(T(S_TRAY_OPEN)).c_str());
    if (session_) AppendMenuW(menu, MF_STRING, kMenuStop, (FromUtf8(T(S_TRAY_STOP)) + L"\tCtrl+Alt+F").c_str());
    AppendMenuW(menu, MF_STRING, kMenuOpenLogs, FromUtf8(T(S_TRAY_LOGS)).c_str());
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kMenuExit, FromUtf8(T(S_TRAY_EXIT)).c_str());

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd_);  // без этого меню не закрывается кликом мимо
    const UINT id = UINT(TrackPopupMenu(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd_,
                                        nullptr));
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    DestroyMenu(menu);
    if (id) HandleMenuCommand(id);
}

void App::HandleMenuCommand(UINT id) {
    switch (id) {
        case kMenuStop:
            StopSession(nullptr);
            break;
        case kMenuPanel:
            panel_.Show();
            break;
        case kMenuDda:
        case kMenuWgc:
            settings_.capture = id == kMenuWgc ? CaptureMethod::WGC : CaptureMethod::DDA;
            SaveSettings();
            RestartSession();
            break;
        case kMenuClickThrough:
            settings_.clickThrough = !settings_.clickThrough;
            SaveSettings();
            RestartSession();
            break;
        case kMenuStats:
            settings_.showStats = !settings_.showStats;
            SaveSettings();
            if (session_) session_->SetShowStats(settings_.showStats);
            break;
        case kMenuCsv:
            settings_.csvLog = !settings_.csvLog;
            SaveSettings();
            RestartSession();
            break;
        case kMenuGen:
            ToggleGeneration();
            break;
        case kMenuModeX2:
            SetGenerationMode(kGenX2);
            break;
        case kMenuModeX3:
            SetGenerationMode(kGenX3);
            break;
        case kMenuModeAuto:
            SetGenerationMode(kGenAuto);
            break;
        case kMenuPrioRealtime:
        case kMenuPrioHigh:
        case kMenuPrioNormal:
            settings_.gpuPriority = id == kMenuPrioNormal ? 0 : id == kMenuPrioHigh ? 1 : 2;
            SaveSettings();
            if (session_)
                session_->SetGpuPriority(settings_.gpuPriority);
            else
                Log::Info("GPU priority set to {} (applies when capture starts)", GpuPriorityName(settings_.gpuPriority));
            break;
        case kMenuLowLatency:
            settings_.lowLatency = !settings_.lowLatency;
            SaveSettings();
            if (session_) session_->SetLowLatency(settings_.lowLatency);
            Log::Info("Low latency (extrapolation): {}", settings_.lowLatency ? "on" : "off");
            break;
        case kMenuVrr:
            settings_.vrr = !settings_.vrr;
            SaveSettings();
            if (session_) session_->SetVrr(settings_.vrr);
            Log::Info("VRR: {}", settings_.vrr ? "on" : "off");
            break;
        case kMenuTestScene:
            if (testScene_.IsRunning())
                testScene_.Stop();
            else
                testScene_.Start(cmd_.testFps, 1280, 720, cmd_.testGpuLoad);
            break;
        case kMenuOpenLogs:
            ShellExecuteW(nullptr, L"open", logDir_.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        case kMenuExit:
            DestroyWindow(hwnd_);
            break;
    }
}

// Генерация вкл/выкл и смена режима — на лету, без перезапуска сессии
void App::ToggleGeneration() {
    settings_.generation = !settings_.generation;
    ApplyGeneration();
}

void App::SetGenerationMode(int mode) {
    settings_.genMode = mode;
    settings_.generation = true;
    ApplyGeneration();
}

void App::ApplyGeneration() {
    SaveSettings();
    if (session_) session_->SetGenMode(settings_.EffectiveMode());
    Log::Info("Frame generation: {}", settings_.generation ? GenModeName(settings_.genMode) : "off (1:1)");
}

bool App::StartFromPanel(HWND target, std::wstring* whyNot) {
    TargetInfo t;
    if (!QueryTarget(target, t, whyNot)) return false;
    if (session_) StopSession(nullptr);
    if (!StartSession(target)) {
        if (whyNot && whyNot->empty()) *whyNot = L"see logs/elmujafgen.log";
        return false;
    }
    return true;
}

// FrameBoost: if the game already runs near the monitor's refresh rate, generated frames can't help and
// the overlay only adds latency. Then hide the overlay (the game is seen directly) and keep measuring.
void App::UpdateBypass() {
    if (!session_) return;
    const StatsSnapshot s = session_->GetStats();
    const double hz = s.refreshHz > 1 ? s.refreshHz : 60.0;
    const int user = settings_.EffectiveMode();

    // FrameBoost 4.6: for the first ~2.3 s only capture (overlay hidden), to measure the game's own FPS.
    // The overlay later compares against it and warns when generation costs the game too much.
    if (!baselineDone_) {
        const double since = QpcToMs(QpcNow() - sessionStartQpc_);
        if (since >= (minecraftTest ? 6000.0 : 2300.0) && (s.captureFps >= 3 || since >= 6000.0)) {
            baselineDone_ = true;
            session_->SetBaseline(std::max(1.0, s.captureFps));
            Log::Info("Capture FPS before generation: {:.1f}", s.captureFps);
        } else {
            session_->SetBypass(true);
            return;
        }
    }

    // FrameBoost: x2 / x3 fit only when the game runs below ~refresh/(N−0.2). When they don't fit, the engine
    // would show frames 1:1 (or uneven), which looks worse than the game itself. Then use Auto pacing,
    // which puts a frame on every refresh at any game FPS.
    // FrameBoost 4.2: a multiplier the user picked by hand (2x / 3x) is always respected — no switch to Auto
    if (false) {
        const double fit = hz / (user == kGenX3 ? 2.8 : 1.8);
        const bool want = fallbackAuto_ ? s.captureFps > fit * 0.9 : s.captureFps > fit;
        if (want != fallbackAuto_) {
            if (++fallbackVotes_ >= 8) {
                fallbackAuto_ = want;
                fallbackVotes_ = 0;
                Log::Info("{}: {} (game {:.0f} FPS, monitor {:.0f} Hz)", GenModeName(user),
                          fallbackAuto_ ? "does not fit — using Auto pacing" : "fits again", s.captureFps, hz);
            }
        } else {
            fallbackVotes_ = 0;
        }
    } else if (!IsFixedMultiplier(user)) {
        fallbackAuto_ = false;
        fallbackVotes_ = 0;
    }
    const int mode = EngineMode();
    if (mode != engineModeSent_) {
        session_->SetGenMode(mode);
        engineModeSent_ = mode;
    }

    // If the game already runs near the refresh rate, generated frames can't help and the overlay only adds
    // latency: hide it (the game is seen directly) and keep measuring.
    bool want = bypassed_;
    const bool stay = !settings_.smartBypass || settings_.picture.On();  // the picture page needs the overlay
    if (stay || selfTest_ || user != kGenAuto) {  // smart mode: Auto only
        want = false;
    } else if (mode == kGenOff) {
        want = true;
    } else if (s.captureFps > 1) {
        const double hi = (mode == kGenAuto ? 0.85 : 0.62) * hz;
        const double lo = hi * 0.85;
        want = bypassed_ ? s.captureFps >= lo : s.captureFps > hi;
    }
    if (want == bypassed_) {
        bypassVotes_ = 0;
    } else if (++bypassVotes_ >= (mode == kGenOff || stay ? 1 : 8)) {  // ~2 s at 4 checks/s
        bypassed_ = want;
        bypassVotes_ = 0;
        Log::Info("Smart bypass {} (game {:.0f} FPS, monitor {:.0f} Hz)", bypassed_ ? "on" : "off", s.captureFps, hz);
    }
    session_->SetBypass(bypassed_);
}

int App::EngineMode() const {
    const int user = settings_.EffectiveMode();
    return fallbackAuto_ && IsFixedMultiplier(user) ? kGenAuto : user;
}

void App::ToggleTestScene() {
    if (testScene_.IsRunning())
        testScene_.Stop();
    else
        testScene_.Start(30.0, 1280, 720, 0);
}

void App::ApplyPicture(bool save) {
    if (save) SaveSettings();
    if (!session_) return;
    session_->SetPicture(settings_.picture);
    if (bypassed_ && settings_.picture.On()) UpdateBypass();  // show the change now, not at the next check
}

void App::ApplyFromPanel() {
    SaveSettings();
    if (!session_) return;
    session_->SetGenMode(EngineMode());
    engineModeSent_ = EngineMode();
    UpdateBypass();
    session_->SetLowLatency(settings_.lowLatency);
    session_->SetHalfRate(settings_.halfRate);
    session_->SetPicture(settings_.picture);
    session_->SetShowStats(settings_.showStats);
    session_->SetVrr(settings_.vrr);
    session_->SetForceRun(settings_.forceRun);
    if (settings_.forceRun && !forcePrioSet_) {
        session_->SetGpuPriority(settings_.forceHighOnly ? kGpuPriorityHigh : kGpuPriorityRealtime);  // falls back to high without administrator rights
        forcePrioSet_ = true;
    } else if (!settings_.forceRun && forcePrioSet_) {
        session_->SetGpuPriority(settings_.gpuPriority);
        forcePrioSet_ = false;
        adaptiveHigh_ = false;
    }
}

void App::SaveSettings() {
    if (selfTest_) return;  // самопроверка не трогает настройки пользователя
    if (!settings_.Save(settingsFile_)) Log::Warn("Failed to save settings.json");
}

// ---------------------------------------------------------------------------
// Самопроверка (--selftest N): тестовая сцена → захват → итог в лог
// ---------------------------------------------------------------------------
void App::BeginSelfTest() {
    Log::Info("Self-test: {} s, capture {}", cmd_.selfTestSeconds, CaptureMethodName(settings_.capture));
    // Захват работает, только когда экран включён: если монитор уснул, DWM ничего не рисует.
    // Просим систему включить экран и не гасить его, пока идёт проверка.
    SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
    if (!StartSceneProcess()) {
        exitCode_ = 2;
        DestroyWindow(hwnd_);
        return;
    }
    // Сцена «поверх всех»: иначе клик в любое другое окно перекроет её, и захват (он видит экран,
    // а не окно) получит чужую картинку. Оверлей всё равно окажется выше — он тоже TOPMOST
    // и создаётся позже.
    SetWindowPos(sceneHwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetTimer(hwnd_, kTimerSelfTestStart, 2000, nullptr);  // даём экрану проснуться, а сцене — показать кадры
}

void App::FinishSelfTest() {
    const StatsSnapshot s = session_ ? session_->GetStats() : StatsSnapshot{};
    const int mirror = session_ ? session_->MirrorCheckResult() : -1;
    const double expectedFps = cmd_.testFps;

    Log::Info("SELF-TEST RESULT: capture {} | captured {:.1f} FPS (scene {:.1f}) | output {:.1f} FPS (monitor {:.2f} Hz)",
              s.capture, s.captureFps, expectedFps, s.outputFps, s.refreshHz);
    Log::Info("SELF-TEST RESULT: added latency {:.1f} ms = capture {:.1f} + wait {:.1f} + to screen {:.1f} ({})",
              s.addedLatencyMs, s.latCaptureMs, s.latWaitMs, s.latDisplayMs,
              s.displayMeasured ? "measured via DXGI" : "estimated");
    Log::Info("SELF-TEST RESULT: click-through: {} | overlay in own capture (mirror): {} | empty updates: {}",
              s.clickThrough ? "yes" : "no", mirror == 1 ? "YES — ERROR" : mirror == 0 ? "no" : "not checked",
              s.skippedUpdates);
    const bool autoMode = s.genMode == kGenAuto;
    const std::string genName = (s.genMode < kGenX2 ? std::string("off")
                                 : autoMode         ? "auto (" + s.method + ")"
                                                    : std::format("x{} ({})", s.genFactor, s.method)) +
                                (s.genMode >= kGenX2 && s.lowLatency ? ", low latency" : "");
    Log::Info("SELF-TEST RESULT: generation {} | generated {:.1f}/s | duplicates dropped {:.1f}/s | "
              "GPU per generated frame {:.3f} ms, all frames {:.3f} ms, panel {:.3f} ms | scene cuts {}{}",
              genName, s.generatedFps, s.duplicatesPerSec, s.gpuGenMs, s.gpuFrameMs, s.gpuUiMs, s.sceneCuts,
              s.genNote.empty() ? "" : " | " + s.genNote);
    Log::Info("SELF-TEST RESULT: pacing {:.2f} ms off the game's motion ({} pairs of shown frames){}{}", s.pacingErrMs,
              s.pacingSamples,
              autoMode ? std::format(" | auto: shown {:.1f} ms behind the newest frame, waited for the game {:.1f}/s",
                                     s.autoDelayMs, s.autoHoldsPerSec)
                       : std::string(),
              !s.vrrRequested ? ""
              : !s.vrrOn      ? " | VRR: tearing not allowed by the driver"
              : autoMode      ? " | VRR: not used in Auto"
              : s.vrrState == 1 ? " | VRR: active"
              : s.vrrState == 0 ? " | VRR: not active (fixed refresh)"
                                : " | VRR: could not tell");

    if (s.gpuTotalPct >= 0)
        Log::Info("SELF-TEST RESULT: GPU load {:.0f}% (test scene {:.0f}%, ElmujaFGen {:.0f}%)", s.gpuTotalPct,
                  s.gpuGamePct, s.gpuOursPct);

    // Критерии: захват успевает за сценой; вывод — сколько ждём в этом режиме; добавленная задержка
    // не больше ожидаемой для режима + ~1 период монитора (меньше схема с захватом экрана не даёт;
    // 2 периода — признак того, что кадры снова простаивают до следующего vblank); нет «зеркала»
    const double periodMs = s.refreshHz > 0 ? 1000.0 / s.refreshHz : 16.7;
    // С нагрузкой на GPU сцена сама может не успевать за заданным FPS — тогда этот пункт не проверяем
    const bool captureOk = cmd_.testGpuLoad > 0 ? s.captureFps > 5.0 : s.captureFps > expectedFps * 0.8;
    const double intervalMs = s.captureFps > 0 ? 1000.0 / s.captureFps : 0.0;
    // x2/x3: сколько кадров на кадр игры помещается (как в Session: N − 0.2 периода, с запасом 5%)
    int factor = GenFactor(s.genMode);
    while (factor >= 2 && intervalMs < (factor - 0.2) * periodMs * 1.05) --factor;
    bool outputOk = false;
    double latencyLimit = periodMs * 1.5;
    bool pacingOk = true;
    if (autoMode) {
        // Auto: кадр на каждое обновление монитора, задержка — около интервала игры, ход ровный
        outputOk = s.outputFps > s.refreshHz * 0.9 && s.generatedFps > s.captureFps * 0.5;
        // С кадром в очереди (видеокарта занята) — на период больше
        latencyLimit = periodMs * (s.autoDepth > 1 ? 3.5 : 2.5) + intervalMs * (s.lowLatency ? 0.5 : 1.0) + 3.0;
        pacingOk = s.pacingSamples < 20 || s.pacingErrMs < 2.0;
    } else if (factor >= 2) {
        // x2/x3: на каждый кадр игры — N − 1 промежуточных; кадр игры придержан на (N − 1)/N интервала
        outputOk = s.outputFps > s.captureFps * factor * 0.9 && s.generatedFps > s.captureFps * (factor - 1) * 0.8;
        // С низкой задержкой кадр игры не придерживается — как в режиме 1:1
        if (!s.lowLatency) latencyLimit += intervalMs * (factor - 1) / factor;
    } else {
        outputOk = s.outputFps > s.captureFps * 0.9;
    }
    const bool ok = captureOk && outputOk && pacingOk && s.addedLatencyMs < latencyLimit && mirror != 1;
    exitCode_ = ok ? 0 : 1;
    Log::Info("SELF-TEST RESULT: {}", ok ? "OK" : "PROBLEMS FOUND");

    StopSession(nullptr);
    StopSceneProcess();
    SetThreadExecutionState(ES_CONTINUOUS);  // экран снова может гаснуть по таймауту
    DestroyWindow(hwnd_);
}

// Запустить тестовую сцену отдельным процессом (тот же exe с --scene-only) и дождаться её окна
bool App::StartSceneProcess() {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    std::wstring cmdLine =
        std::format(L"\"{}\" --scene-only --test-fps {} --test-gpu-load {}", exe, cmd_.testFps, cmd_.testGpuLoad);
    if (cmd_.test4k) cmdLine += L" --test-4k";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe, cmdLine.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) {
        Log::Error("Self-test: failed to start the test scene process: {}", GetLastError());
        return false;
    }
    CloseHandle(pi.hThread);
    sceneProcess_ = pi.hProcess;

    // Ищем окно сцены именно этого процесса (до 5 секунд)
    for (int i = 0; i < 100 && !sceneHwnd_; ++i) {
        for (HWND w = FindWindowW(kTestSceneClass, nullptr); w; w = FindWindowExW(nullptr, w, kTestSceneClass, nullptr)) {
            DWORD pid = 0;
            GetWindowThreadProcessId(w, &pid);
            if (pid == pi.dwProcessId) {
                sceneHwnd_ = w;
                break;
            }
        }
        if (!sceneHwnd_) Sleep(50);
    }
    if (!sceneHwnd_) {
        Log::Error("Self-test: the test scene window did not appear");
        StopSceneProcess();
        return false;
    }
    Log::Info("Self-test: test scene runs as a separate process (pid {}), {:.1f} FPS, GPU load {}",
              pi.dwProcessId, cmd_.testFps, cmd_.testGpuLoad);
    return true;
}

void App::StopSceneProcess() {
    if (!sceneProcess_) return;
    if (sceneHwnd_ && IsWindow(sceneHwnd_)) PostMessageW(sceneHwnd_, WM_CLOSE, 0, 0);
    if (WaitForSingleObject(sceneProcess_, 3000) != WAIT_OBJECT_0) TerminateProcess(sceneProcess_, 1);
    CloseHandle(sceneProcess_);
    sceneProcess_ = nullptr;
    sceneHwnd_ = nullptr;
}
