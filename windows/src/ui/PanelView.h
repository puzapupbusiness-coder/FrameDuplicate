// FrameBoost control panel — drawing only (Dear ImGui, no Win32), "liquid glass" look.
// The host (Panel.cpp on Windows, tools/preview on Linux) fills ViewModel, calls DrawPanel,
// then applies the requested actions.
#pragma once
#include "render/PictureSettings.h"

#include <imgui.h>
#include <string>
#include <vector>

struct ViewWindow {
    std::string title, exe;
    ImTextureID icon = 0;
    bool minimized = false;
};

enum ViewMode : int { kViewOff = 1, kViewAuto = 4, kViewX2 = 2, kViewX3 = 3, kViewX4 = 5, kViewX6 = 6 };

struct ViewModel {
    // window picker
    std::vector<ViewWindow> windows;
    int selected = -1;
    // session
    bool running = false, bypass = false, autoFallback = false, gpuBusy = false;
    std::string targetTitle, targetExe;
    ImTextureID targetIcon = 0;
    double gameFps = 0, outFps = 0, hz = 60;
    std::vector<ImVec2> fpsHistory;
    std::string diag;  // GPU name, FrameBoost GPU time, GPU load (one line)  // x = window FPS, y = on-screen FPS, oldest first
    // settings (the view edits these; the host applies changes)
    int mode = kViewAuto;
    bool smart = true, lowLatency = false, halfRate = false, protectFps = false, showStats = false, vrr = false, samples = false, forceRun = false;
    bool testScene = false;
    bool advancedOpen = false;
    int page = 0;  // 0 frame generation, 1 picture
    PictureSettings picture;
    // FrameBoost 1.x leftovers
    std::vector<std::string> legacyNames;
    std::string legacyMsg;
    // older FrameBoost downloads
    int oldCount = 0;
    double oldMB = 0;
    // update from GitHub
    enum Update { kNone, kChecking, kCurrent, kAvailable, kLoading, kFailed } update = kNone;
    std::string version, newVersion;
    int updatePercent = 0;
    // status line
    std::string message;
    bool messageError = false;
    // window state
    bool maximized = false;
    bool active = true;
    int language = 0;              // index into the 10 UI languages (0 = English)
    float languageButtonLeft = 0;  // out: x where the language button starts (not draggable)
    float captionHeight = 0;    // out: height of the draggable title area (pixels)
    float trafficLightsRight = 0;  // out: x where the title buttons end
};

struct ViewActions {
    int select = -1;
    bool start = false, stop = false;
    bool close = false, minimize = false, maximize = false;
    bool cleanup = false, dismissLegacy = false, recycleOld = false;
    bool checkUpdate = false, installUpdate = false, openWebsite = false;
    bool toggleTestScene = false;
    bool settingsChanged = false;
    bool pictureChanged = false, pictureDone = false;  // done: a preset was picked or a slider let go
    bool languageChanged = false;
};

struct ViewFonts {
    ImFont* regular = nullptr;
    ImFont* medium = nullptr;
    ImFont* semibold = nullptr;
    ImFont* bold = nullptr;
};

// Background: tint drawn over the OS blur (acrylic). Call before DrawPanel's window.
void DrawPanel(ViewModel& vm, ViewActions& act, const ViewFonts& fonts, float scale);
void ApplyPanelStyle(float scale);
