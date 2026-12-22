// Renders the FrameDuplicate panel (PanelView) on the CPU to a raw RGBA file, to check the design without Windows.
#include "ui/PanelView.h"
#include "ui/Strings.h"
#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

struct Tex { int w, h; std::vector<unsigned char> px; };
static std::map<ImTextureID, Tex> g_tex;
static ImTextureID g_next = 1;

static void HandleTextures(ImDrawData* dd) {
    if (!dd->Textures) return;
    for (ImTextureData* t : *dd->Textures) {
        if (t->Status == ImTextureStatus_WantCreate || t->Status == ImTextureStatus_WantUpdates) {
            ImTextureID id = t->Status == ImTextureStatus_WantCreate ? g_next++ : t->TexID;
            Tex& x = g_tex[id];
            x.w = t->Width; x.h = t->Height;
            x.px.assign((unsigned char*)t->GetPixels(), (unsigned char*)t->GetPixels() + t->Width * t->Height * t->BytesPerPixel);
            t->SetTexID(id);
            t->SetStatus(ImTextureStatus_OK);
        } else if (t->Status == ImTextureStatus_WantDestroy) {
            g_tex.erase(t->TexID);
            t->SetTexID(ImTextureID_Invalid);
            t->SetStatus(ImTextureStatus_Destroyed);
        }
    }
}

struct V { float x, y, u, v, r, g, b, a; };
static void Raster(float* fb, int W, int H, const ImDrawData* dd) {
    for (const ImDrawList* cl : dd->CmdLists) {
        for (const ImDrawCmd& cmd : cl->CmdBuffer) {
            if (cmd.UserCallback) continue;
            const Tex* tex = nullptr;
            auto it = g_tex.find(cmd.GetTexID());
            if (it != g_tex.end()) tex = &it->second;
            const int cx0 = std::max(0, (int)cmd.ClipRect.x), cy0 = std::max(0, (int)cmd.ClipRect.y);
            const int cx1 = std::min(W, (int)cmd.ClipRect.z), cy1 = std::min(H, (int)cmd.ClipRect.w);
            for (unsigned e = 0; e < cmd.ElemCount; e += 3) {
                V v[3];
                for (int k = 0; k < 3; k++) {
                    const ImDrawVert& d = cl->VtxBuffer[cl->IdxBuffer[cmd.IdxOffset + e + k] + cmd.VtxOffset];
                    ImVec4 c = ImGui::ColorConvertU32ToFloat4(d.col);
                    v[k] = {d.pos.x, d.pos.y, d.uv.x, d.uv.y, c.x, c.y, c.z, c.w};
                }
                float area = (v[1].x - v[0].x) * (v[2].y - v[0].y) - (v[2].x - v[0].x) * (v[1].y - v[0].y);
                if (std::fabs(area) < 1e-8f) continue;
                int x0 = std::max(cx0, (int)std::floor(std::min({v[0].x, v[1].x, v[2].x})));
                int x1 = std::min(cx1 - 1, (int)std::ceil(std::max({v[0].x, v[1].x, v[2].x})));
                int y0 = std::max(cy0, (int)std::floor(std::min({v[0].y, v[1].y, v[2].y})));
                int y1 = std::min(cy1 - 1, (int)std::ceil(std::max({v[0].y, v[1].y, v[2].y})));
                for (int y = y0; y <= y1; y++)
                    for (int x = x0; x <= x1; x++) {
                        float px = x + 0.5f, py = y + 0.5f;
                        float w0 = ((v[1].x - px) * (v[2].y - py) - (v[2].x - px) * (v[1].y - py)) / area;
                        float w1 = ((v[2].x - px) * (v[0].y - py) - (v[0].x - px) * (v[2].y - py)) / area;
                        float w2 = 1 - w0 - w1;
                        if (w0 < -1e-5f || w1 < -1e-5f || w2 < -1e-5f) continue;
                        float r = w0 * v[0].r + w1 * v[1].r + w2 * v[2].r, g = w0 * v[0].g + w1 * v[1].g + w2 * v[2].g;
                        float b = w0 * v[0].b + w1 * v[1].b + w2 * v[2].b, a = w0 * v[0].a + w1 * v[1].a + w2 * v[2].a;
                        if (tex && tex->w > 0) {
                            float u = w0 * v[0].u + w1 * v[1].u + w2 * v[2].u, vv = w0 * v[0].v + w1 * v[1].v + w2 * v[2].v;
                            float fx = u * tex->w - 0.5f, fy = vv * tex->h - 0.5f;
                            int ix = (int)std::floor(fx), iy = (int)std::floor(fy);
                            float ax = fx - ix, ay = fy - iy;
                            float s[4] = {0, 0, 0, 0};
                            for (int j = 0; j < 4; j++) {
                                int sx = std::clamp(ix + (j & 1), 0, tex->w - 1), sy = std::clamp(iy + (j >> 1), 0, tex->h - 1);
                                float wt = ((j & 1) ? ax : 1 - ax) * ((j >> 1) ? ay : 1 - ay);
                                const unsigned char* p = &tex->px[(sy * tex->w + sx) * 4];
                                for (int k = 0; k < 4; k++) s[k] += wt * p[k] / 255.f;
                            }
                            r *= s[0]; g *= s[1]; b *= s[2]; a *= s[3];
                        }
                        float* d = &fb[(y * W + x) * 4];
                        d[0] = r * a + d[0] * (1 - a);
                        d[1] = g * a + d[1] * (1 - a);
                        d[2] = b * a + d[2] * (1 - a);
                        d[3] = a + d[3] * (1 - a);
                    }
            }
        }
    }
}

int main(int argc, char** argv) {
    // preview <out.raw> <W> <H> <scale> <state> <lang>
    const char* out = argv[1];
    int W = atoi(argv[2]), H = atoi(argv[3]);
    float scale = atof(argv[4]);
    std::string state = argv[5];
    SetLanguage(atoi(argv[6]));
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
    io.DisplaySize = ImVec2((float)W, (float)H);
    io.DeltaTime = 1.f / 60.f;
    io.ConfigInputTrickleEventQueue = false;
    ApplyPanelStyle(scale);
    ViewFonts f;
    f.regular = io.Fonts->AddFontFromFileTTF("res/fonts/Inter-Regular.ttf", 15 * scale);
    f.medium = io.Fonts->AddFontFromFileTTF("res/fonts/Inter-Medium.ttf", 15 * scale);
    f.semibold = io.Fonts->AddFontFromFileTTF("res/fonts/Inter-SemiBold.ttf", 15 * scale);
    f.bold = io.Fonts->AddFontFromFileTTF("res/fonts/Inter-Bold.ttf", 15 * scale);

    ViewModel vm;
    vm.language = Language();
    vm.windows = {{"Block World", "blockworld.exe"}, {"Night Drive", "nightdrive.exe"},
                  {"Sky Runner", "skyrunner.exe"}, {"Video player", "player.exe"}, {"Web browser", "browser.exe"},
                  {"Music", "music.exe", 0, true}};
    vm.selected = 1;
    vm.hz = 144;
    vm.version = "4.36";
    vm.newVersion = "4.37";
    if (state == "update") vm.update = ViewModel::kAvailable;
    if (state == "loading") { vm.update = ViewModel::kLoading; vm.updatePercent = 45; }
    if (state == "updfail") vm.update = ViewModel::kFailed;
    if (state == "current") vm.update = ViewModel::kCurrent;
    bool advOpen = false;
    if (state == "running") { vm.running = true; vm.targetTitle = "Night Drive"; vm.targetExe = "nightdrive.exe"; vm.gameFps = 48; vm.outFps = 144; for (int i = 0; i < 60; i++) { float g = 46 + 4 * std::sin(i * 0.35f) + (i > 40 ? -6 : 0); vm.fpsHistory.push_back(ImVec2(g, i < 3 ? g : 144 - (i % 17 == 0 ? 6 : 0))); } }
    if (state == "bypass") { vm.running = true; vm.bypass = true; vm.targetTitle = "Block World"; vm.targetExe = "blockworld.exe"; vm.gameFps = 212; }
    if (state == "legacy") vm.legacyNames = {"Night Drive", "Sky Runner"};
    if (state.starts_with("pic")) { vm.page = 1; vm.picture = {40, 45, 20, 0}; }
    if (state == "piccustom") vm.picture = {75, 10, 0, 35};
    if (state == "picmsg") { vm.message = T(S_MSG_FAILED); vm.messageError = true; vm.picture = {30, 0, 0, 60}; }
    if (state == "picrun") { vm.running = true; vm.picture = {30, 0, 0, 60}; }
    if (state == "off") vm.mode = kViewOff;
    if (state == "old") { vm.oldCount = 3; vm.oldMB = 28; }
    if (state == "adv") vm.advancedOpen = true;
    if (state == "lang") { /* opens the language popup below */ }
    std::vector<float> fb;
    for (int frame = 0; frame < 90; frame++) {
        // click the advanced toggle / language button once
        if (frame < 30 || frame > 33) io.AddMousePosEvent(-100, -100);
        if (frame == 30 && state == "lang") {
            float mx, my;
            if (advOpen) { mx = 60 * scale; my = (H - 60 * scale); }
            else { mx = W - 30 * scale; my = 22 * scale; }
            io.AddMousePosEvent(mx, my);
            io.AddMouseButtonEvent(0, true);
        }
        if (frame == 32) io.AddMouseButtonEvent(0, false);
        ImGui::NewFrame();
        ViewActions act;
        DrawPanel(vm, act, f, scale);
        if (advOpen && frame == 29) {
            ImGui::GetStateStorage();  // nothing
        }
        ImGui::Render();
        HandleTextures(ImGui::GetDrawData());
        if (frame == 89) {
            fb.assign((size_t)W * H * 4, 0.f);
            Raster(fb.data(), W, H, ImGui::GetDrawData());
        }
    }
    FILE* fo = fopen(out, "wb");
    fwrite(fb.data(), 4, fb.size(), fo);
    fclose(fo);
    return 0;
}
