// FrameBoost control panel window (Win32 + D3D11 host for PanelView).
// Borderless, resizable, with the system blur (acrylic on Windows 11, blur-behind on Windows 10) behind it.
#pragma once
#include <windows.h>
#include <d3d11.h>
#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "app/LegacyCleanup.h"
#include "app/Updater.h"
#include "ui/PanelView.h"

class App;

struct WindowEntry {
    HWND hwnd = nullptr;
    std::wstring title, exe;
    bool minimized = false;
};

class Panel {
public:
    bool Create(App* app);
    void Destroy();
    void Show();
    HWND Hwnd() const { return hwnd_; }

private:
    static LRESULT CALLBACK WndProcThunk(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
    LRESULT HandleMessage(UINT msg, WPARAM wp, LPARAM lp);
    void Frame();
    void BuildView();
    void ApplyActions(const ViewActions& act);
    void RefreshWindows();
    ID3D11ShaderResourceView* IconFor(HWND hwnd);
    void ClearIcons();
    void StartOn(HWND target);
    void ApplyBackdrop();
    void CreateRenderTarget();
    LRESULT HitTest(POINT screen);

    App* app_ = nullptr;
    HWND hwnd_ = nullptr;
    ID3D11Device* dev_ = nullptr;
    ID3D11DeviceContext* ctx_ = nullptr;
    IDXGISwapChain* swap_ = nullptr;
    ID3D11RenderTargetView* rtv_ = nullptr;
    struct ImGuiContext* imgui_ = nullptr;
    ViewFonts fonts_;
    float scale_ = 1.f;
    UINT resizeW_ = 0, resizeH_ = 0;
    bool active_ = true;

    ViewModel vm_;
    std::vector<WindowEntry> windows_;
    std::map<HWND, ID3D11ShaderResourceView*> icons_;
    HWND selected_ = nullptr;
    ULONGLONG lastRefresh_ = 0, lastSample_ = 0;
    int idleFrames_ = 0;
    bool inFrame_ = false;
    HWND pendingStart_ = nullptr;
    bool pendingClose_ = false, pendingMinimize_ = false, pendingMaximize_ = false;
    bool pendingSelectTest_ = false;
    Updater updater_;
    std::string message_;
    bool messageError_ = false;

    // FrameBoost 1.x leftovers (OptiScaler files in game folders)
    std::thread legacyThread_;
    std::mutex legacyMx_;
    std::vector<LegacyInstall> legacy_;
    std::atomic<bool> legacyDone_{false};
    std::string legacyMsg_;
    OldCopies oldCopies_;
};
