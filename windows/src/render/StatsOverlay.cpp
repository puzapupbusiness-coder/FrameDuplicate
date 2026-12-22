#include <cstring>
#include "render/StatsOverlay.h"

#include "app/Settings.h"
#include "common/Common.h"
#include "common/Log.h"

#include <imgui.h>
#include <imgui_impl_dx11.h>

#include <algorithm>
#include <filesystem>
#include "ui/Strings.h"

bool StatsOverlay::Init(ID3D11Device* device, ID3D11DeviceContext* context) {
    IMGUI_CHECKVERSION();
    imgui_ = ImGui::CreateContext();
    ImGui::SetCurrentContext(imgui_);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // не сохранять imgui.ini
    io.LogFilename = nullptr;

    // Моноширинный Consolas с кириллицей (цифры не «прыгают» при обновлении)
    wchar_t winDir[MAX_PATH] = {};
    GetWindowsDirectoryW(winDir, MAX_PATH);
    const std::filesystem::path font = std::filesystem::path(winDir) / L"Fonts" / L"consola.ttf";
    if (!std::filesystem::exists(font) || !io.Fonts->AddFontFromFileTTF(ToUtf8(font.wstring()).c_str(), 17.0f)) {
        Log::Warn("Consolas font not found — using the default ImGui font");
        io.Fonts->AddFontDefault();
    }

    ImGui::StyleColorsDark();
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 6.0f;
    style.WindowBorderSize = 0.0f;

    if (!ImGui_ImplDX11_Init(device, context)) {
        Log::Error("ImGui_ImplDX11_Init failed");
        ImGui::DestroyContext(imgui_);
        imgui_ = nullptr;
        return false;
    }
    initialized_ = true;
    context_ = context;
    lastFrameQpc_ = QpcNow();
    return true;
}

void StatsOverlay::Shutdown() {
    if (!initialized_) return;
    ImGui::SetCurrentContext(imgui_);
    ImGui_ImplDX11_Shutdown();
    ImGui::DestroyContext(imgui_);
    imgui_ = nullptr;
    initialized_ = false;
}

void StatsOverlay::Render(ID3D11RenderTargetView* rtv, unsigned width, unsigned height, const StatsSnapshot& s,
                          bool showPanel, bool drawMirrorMarker) {
    if (!initialized_) return;
    ImGui::SetCurrentContext(imgui_);

    const int64_t now = QpcNow();
    ImGuiIO& io = ImGui::GetIO();
    io.DisplaySize = ImVec2(float(width), float(height));
    io.DeltaTime = float(std::max(QpcToMs(now - lastFrameQpc_) / 1000.0, 1e-4));
    lastFrameQpc_ = now;

    ImGui_ImplDX11_NewFrame();
    ImGui::NewFrame();

    if (showPanel) {
        // FrameBoost: compact "original → generated FPS" readout in the corner of the game
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        ImFont* font = ImGui::GetFont();
        const float fs = ImGui::GetFontSize();
        char a[32], b[32];
        snprintf(a, sizeof a, "CAP %.0f", s.captureFps);
        snprintf(b, sizeof b, "OUT %.0f", s.outputFps);
        const ImVec2 sa = font->CalcTextSizeA(fs * 1.25f, FLT_MAX, 0, a), sb = font->CalcTextSizeA(fs * 1.25f, FLT_MAX, 0, b);
        const ImVec2 sl = font->CalcTextSizeA(fs * 0.8f, FLT_MAX, 0, "FPS");
        const float pad = 10, arrowW = 22;
        const ImVec2 p0(16, 16);
        char diag[200];
        if (s.baselineFps > 0)
            snprintf(diag, sizeof diag, "%s %.0f  |  FrameDuplicate %.1f ms  |  GPU %.0f%%%s", T(S_OV_BEFORE), s.baselineFps, s.gpuFrameMs,
                     std::max(0.0, s.gpuTotalPct), s.gameOnOtherGpu ? "  (2 GPUs)" : "");
        else
            snprintf(diag, sizeof diag, "FrameDuplicate %.1f ms  |  GPU %.0f%%%s", s.gpuFrameMs, std::max(0.0, s.gpuTotalPct),
                     s.gameOnOtherGpu ? "  (2 GPUs)" : "");
        if (s.economy) std::strncat(diag, "  ECO x2", sizeof(diag) - std::strlen(diag) - 1);
        const bool warn = s.baselineFps > 0 && s.captureFps > 0 && s.captureFps < 0.8 * s.baselineFps;
        const ImVec2 sd = font->CalcTextSizeA(fs * 0.72f, FLT_MAX, 0, diag);
        const float warnW = 380;
        const ImVec2 sw = warn ? font->CalcTextSizeA(fs * 0.72f, FLT_MAX, warnW, T(S_OV_WARN)) : ImVec2(0, 0);
        const float w = std::max({pad + sa.x + 8 + arrowW + 8 + sb.x + 6 + sl.x + pad, pad + sd.x + pad, warn ? pad + sw.x + pad : 0.f});
        const float h = sa.y + pad * 1.2f + sd.y + 2 + (warn ? sw.y + 4 : 0);
        dl->AddRectFilled(p0, ImVec2(p0.x + w, p0.y + h), IM_COL32(12, 14, 20, 170), 10);
        dl->AddRect(p0, ImVec2(p0.x + w, p0.y + h), IM_COL32(255, 255, 255, 40), 10);
        float x = p0.x + pad;
        const float ty = p0.y + pad * 0.6f;
        dl->AddText(font, fs * 1.25f, ImVec2(x, ty), IM_COL32(200, 205, 215, 255), a);
        x += sa.x + 8;
        const float ay = ty + sa.y * 0.5f;
        dl->AddLine(ImVec2(x, ay), ImVec2(x + arrowW - 6, ay), IM_COL32(170, 175, 190, 255), 2);
        dl->AddTriangleFilled(ImVec2(x + arrowW, ay), ImVec2(x + arrowW - 7, ay - 4.5f), ImVec2(x + arrowW - 7, ay + 4.5f),
                              IM_COL32(170, 175, 190, 255));
        x += arrowW + 8;
        dl->AddText(font, fs * 1.25f, ImVec2(x, ty), IM_COL32(100, 210, 255, 255), b);
        x += sb.x + 6;
        dl->AddText(font, fs * 0.8f, ImVec2(x, ty + sa.y - sl.y - 1), IM_COL32(170, 175, 190, 255), "FPS");
        dl->AddText(font, fs * 0.72f, ImVec2(p0.x + pad, ty + sa.y + 1), IM_COL32(140, 145, 160, 255), diag);
        if (warn)
            dl->AddText(font, fs * 0.72f, ImVec2(p0.x + pad, ty + sa.y + 3 + sd.y), IM_COL32(255, 150, 120, 255), T(S_OV_WARN), nullptr, warnW);
    }

    if (drawMirrorMarker)
        ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(0, 0), ImVec2(16, 16), IM_COL32(255, 0, 255, 255));

    ImGui::Render();
    // Render target ставим сами: бэкенд ImGui рисует в то, что сейчас привязано
    context_->OMSetRenderTargets(1, &rtv, nullptr);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
}
