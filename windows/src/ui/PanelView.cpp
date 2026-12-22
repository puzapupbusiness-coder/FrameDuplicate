// FrameBoost control panel — "liquid glass" drawing. See PanelView.h.
#include "ui/PanelView.h"
#include "ui/Strings.h"

#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace {

float S = 1.f;  // DPI scale
const ViewFonts* F = nullptr;

// ---------------------------------------------------------------- colours (Apple dark palette)
ImU32 Rgba(float r, float g, float b, float a) { return ImGui::ColorConvertFloat4ToU32(ImVec4(r, g, b, a)); }
ImU32 White(float a) { return Rgba(1, 1, 1, a); }
const ImVec4 kBlue(0.04f, 0.52f, 1.00f, 1);    // #0A84FF
const ImVec4 kIndigo(0.37f, 0.36f, 0.90f, 1);  // #5E5CE6
const ImVec4 kGreen(0.19f, 0.82f, 0.35f, 1);   // #30D158
const ImVec4 kRed(1.00f, 0.27f, 0.23f, 1);     // #FF453A
const ImVec4 kOrange(1.00f, 0.62f, 0.04f, 1);  // #FF9F0A
const ImVec4 kTeal(0.39f, 0.82f, 1.00f, 1);    // #64D2FF
ImU32 C(const ImVec4& c, float a = 1.f) { return Rgba(c.x, c.y, c.z, c.w * a); }
ImVec4 Lerp4(const ImVec4& a, const ImVec4& b, float t) {
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}

// ---------------------------------------------------------------- animation state
float Anim(ImGuiID id, float target, float speed = 14.f) {
    ImGuiStorage* st = ImGui::GetStateStorage();
    float v = st->GetFloat(id, target);
    v += (target - v) * std::min(1.f, ImGui::GetIO().DeltaTime * speed);
    if (std::fabs(target - v) < 0.001f) v = target;
    st->SetFloat(id, v);
    return v;
}

// ---------------------------------------------------------------- text
ImVec2 TextSize(ImFont* f, float size, const char* t) { return f->CalcTextSizeA(size * S, FLT_MAX, 0.f, t); }
void Text(ImDrawList* dl, ImFont* f, float size, ImVec2 p, ImU32 col, const char* t, const ImVec4* clip = nullptr) {
    dl->AddText(f, size * S, p, col, t, nullptr, 0.f, clip);
}
// Text cut with "…" to fit maxW
void TextFit(ImDrawList* dl, ImFont* f, float size, ImVec2 p, float maxW, ImU32 col, const std::string& t) {
    if (f->CalcTextSizeA(size * S, FLT_MAX, 0, t.c_str()).x <= maxW) {
        dl->AddText(f, size * S, p, col, t.c_str());
        return;
    }
    std::string s = t;
    while (!s.empty()) {
        // drop one UTF-8 character
        size_t n = s.size() - 1;
        while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80) n--;
        s.resize(n);
        while (!s.empty() && s.back() == ' ') s.pop_back();
        const std::string c = s + "\xE2\x80\xA6";
        if (f->CalcTextSizeA(size * S, FLT_MAX, 0, c.c_str()).x <= maxW) {
            dl->AddText(f, size * S, p, col, c.c_str());
            return;
        }
    }
}
float TextWrapped(ImDrawList* dl, ImFont* f, float size, ImVec2 p, float width, ImU32 col, const char* t) {
    dl->AddText(f, size * S, p, col, t, nullptr, width);
    return f->CalcTextSizeA(size * S, FLT_MAX, width, t).y;
}

// Recolour the vertices [start, end) with a vertical gradient (keeps anti-aliasing fringe alpha).
void ShadeY(ImDrawList* dl, int start, float y0, float y1, ImVec4 c0, ImVec4 c1) {
    for (int i = start; i < dl->VtxBuffer.Size; i++) {
        ImDrawVert& v = dl->VtxBuffer[i];
        const float t = std::clamp((v.pos.y - y0) / std::max(1.f, y1 - y0), 0.f, 1.f);
        ImVec4 c = Lerp4(c0, c1, t);
        c.w *= float((v.col >> IM_COL32_A_SHIFT) & 0xFF) / 255.f;
        v.col = ImGui::ColorConvertFloat4ToU32(c);
    }
}
void ShadeX(ImDrawList* dl, int start, float x0, float x1, ImVec4 c0, ImVec4 c1) {
    for (int i = start; i < dl->VtxBuffer.Size; i++) {
        ImDrawVert& v = dl->VtxBuffer[i];
        const float t = std::clamp((v.pos.x - x0) / std::max(1.f, x1 - x0), 0.f, 1.f);
        ImVec4 c = Lerp4(c0, c1, t);
        c.w *= float((v.col >> IM_COL32_A_SHIFT) & 0xFF) / 255.f;
        v.col = ImGui::ColorConvertFloat4ToU32(c);
    }
}

// ---------------------------------------------------------------- glass primitives
void SoftShadow(ImDrawList* dl, ImVec2 a, ImVec2 b, float r, float strength = 1.f) {
    for (int i = 4; i >= 1; i--) {
        const float g = i * 2.5f * S;
        dl->AddRectFilled(ImVec2(a.x - g * 0.6f, a.y - g * 0.2f + 3 * S), ImVec2(b.x + g * 0.6f, b.y + g + 3 * S), Rgba(0, 0, 0, 0.035f * strength),
                          r + g);
    }
}

// A pane of glass: translucent fill, a sheen on the upper part, and a rim that is bright at the top.
void Glass(ImDrawList* dl, ImVec2 a, ImVec2 b, float r, float fill = 0.07f, ImVec4 tint = ImVec4(1, 1, 1, 1),
           bool shadow = true) {
    if (shadow) SoftShadow(dl, a, b, r);
    int v0 = dl->VtxBuffer.Size;
    dl->AddRectFilled(a, b, IM_COL32_WHITE, r);
    ShadeY(dl, v0, a.y, b.y, ImVec4(tint.x, tint.y, tint.z, fill * 1.35f), ImVec4(tint.x, tint.y, tint.z, fill * 0.75f));
    // sheen: brighter band at the top that fades out by ~45% height
    v0 = dl->VtxBuffer.Size;
    dl->AddRectFilled(a, ImVec2(b.x, a.y + (b.y - a.y) * 0.5f), IM_COL32_WHITE, r, ImDrawFlags_RoundCornersTop);
    ShadeY(dl, v0, a.y, a.y + (b.y - a.y) * 0.5f, ImVec4(1, 1, 1, 0.055f), ImVec4(1, 1, 1, 0.0f));
    // rim
    v0 = dl->VtxBuffer.Size;
    dl->AddRect(a, b, IM_COL32_WHITE, r, 0, 1.0f * S);
    ShadeY(dl, v0, a.y, b.y, ImVec4(1, 1, 1, 0.34f), ImVec4(1, 1, 1, 0.06f));
}

// Capsule button with a glossy coloured fill. kind: 0 glass, 1 blue, 2 red
bool Capsule(const char* id, const char* label, ImVec2 a, ImVec2 size, int kind, bool enabled = true) {
    ImGui::SetCursorScreenPos(a);
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ImGui::InvisibleButton(id, size);
    const bool hov = ImGui::IsItemHovered(), held = ImGui::IsItemActive();
    ImGui::EndDisabled();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float h = Anim(ImGui::GetID((std::string(id) + "#h").c_str()), hov ? 1.f : 0.f);
    const float pr = Anim(ImGui::GetID((std::string(id) + "#p").c_str()), held ? 1.f : 0.f, 24.f);
    // pressed: shrink a little, like iOS
    const float sh = pr * 1.5f * S;
    const ImVec2 p0(a.x + sh, a.y + sh * 0.6f), p1(a.x + size.x - sh, a.y + size.y - sh * 0.6f);
    const float r = (p1.y - p0.y) * 0.5f;
    if (kind == 0 || !enabled) {
        Glass(dl, p0, p1, r, 0.08f + 0.05f * h, ImVec4(1, 1, 1, 1), false);
    } else {
        const ImVec4 c0 = kind == 1 ? kBlue : kRed;
        const ImVec4 c1 = kind == 1 ? kIndigo : ImVec4(0.85f, 0.15f, 0.30f, 1);
        // glow
        for (int i = 3; i >= 1; i--)
            dl->AddRectFilled(ImVec2(p0.x - i * 2 * S, p0.y - i * 1.5f * S + 4 * S), ImVec2(p1.x + i * 2 * S, p1.y + i * 2.5f * S + 4 * S),
                              C(c0, 0.07f + 0.04f * h), r + i * 2 * S);
        int v0 = dl->VtxBuffer.Size;
        dl->AddRectFilled(p0, p1, IM_COL32_WHITE, r);
        ShadeX(dl, v0, p0.x, p1.x, Lerp4(c0, ImVec4(1, 1, 1, 1), 0.08f * h), Lerp4(c1, ImVec4(1, 1, 1, 1), 0.08f * h));
        v0 = dl->VtxBuffer.Size;
        dl->AddRectFilled(ImVec2(p0.x + 1 * S, p0.y + 1 * S), ImVec2(p1.x - 1 * S, p0.y + (p1.y - p0.y) * 0.52f), IM_COL32_WHITE, r - 1 * S,
                          ImDrawFlags_RoundCornersTop);
        ShadeY(dl, v0, p0.y, p0.y + (p1.y - p0.y) * 0.52f, ImVec4(1, 1, 1, 0.30f), ImVec4(1, 1, 1, 0.04f));
        v0 = dl->VtxBuffer.Size;
        dl->AddRect(p0, p1, IM_COL32_WHITE, r, 0, 1.f * S);
        ShadeY(dl, v0, p0.y, p1.y, ImVec4(1, 1, 1, 0.45f), ImVec4(1, 1, 1, 0.08f));
    }
    const ImVec2 ts = TextSize(F->semibold, 15, label);
    Text(dl, F->semibold, 15, ImVec2((p0.x + p1.x - ts.x) * 0.5f, (p0.y + p1.y - ts.y) * 0.5f), enabled ? White(1) : White(0.4f), label);
    return pressed && enabled;
}

// iOS switch
bool Switch(const char* id, ImVec2 a, bool* v) {
    const ImVec2 size(46 * S, 28 * S);
    ImGui::SetCursorScreenPos(a);
    bool changed = false;
    if (ImGui::InvisibleButton(id, size)) {
        *v = !*v;
        changed = true;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float t = Anim(ImGui::GetID(id), *v ? 1.f : 0.f, 16.f);
    const ImVec2 b(a.x + size.x, a.y + size.y);
    const float r = size.y * 0.5f;
    dl->AddRectFilled(a, b, ImGui::ColorConvertFloat4ToU32(Lerp4(ImVec4(1, 1, 1, 0.16f), kGreen, t)), r);
    const float kr = r - 2.5f * S;
    const ImVec2 kc(a.x + r + t * (size.x - 2 * r), a.y + r);
    dl->AddCircleFilled(ImVec2(kc.x, kc.y + 1.5f * S), kr + 0.5f * S, Rgba(0, 0, 0, 0.18f), 32);
    dl->AddCircleFilled(kc, kr, IM_COL32_WHITE, 32);
    return changed;
}

void Chevron(ImDrawList* dl, ImVec2 c, float sz, float angle, ImU32 col) {
    // angle 0: pointing right, 1: pointing down
    const float a = angle * 1.5707963f;
    auto R = [&](float x, float y) {
        return ImVec2(c.x + x * std::cos(a) - y * std::sin(a), c.y + x * std::sin(a) + y * std::cos(a));
    };
    dl->AddPolyline(std::vector<ImVec2>{R(-sz * 0.35f, -sz * 0.7f), R(sz * 0.35f, 0), R(-sz * 0.35f, sz * 0.7f)}.data(), 3, col, 0,
                    1.8f * S);
}

void AppIcon(ImDrawList* dl, ImTextureID icon, const std::string& name, ImVec2 a, float sz) {
    const ImVec2 b(a.x + sz, a.y + sz);
    if (icon) {
        dl->AddImageRounded(ImTextureRef(icon), a, b, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, sz * 0.22f);
        return;
    }
    // placeholder squircle with the first letter
    unsigned h = 2166136261u;
    for (char ch : name) h = (h ^ (unsigned char)ch) * 16777619u;
    const ImVec4 pal[5] = {kBlue, kIndigo, kTeal, kOrange, kGreen};
    const ImVec4 c = pal[h % 5];
    int v0 = dl->VtxBuffer.Size;
    dl->AddRectFilled(a, b, IM_COL32_WHITE, sz * 0.26f);
    ShadeY(dl, v0, a.y, b.y, Lerp4(c, ImVec4(1, 1, 1, 1), 0.15f), Lerp4(c, ImVec4(0, 0, 0, 1), 0.25f));
    char letter[2] = {name.empty() ? '?' : (char)std::toupper((unsigned char)name[0]), 0};
    const ImVec2 ts = TextSize(F->bold, sz * 0.5f / S, letter);
    Text(dl, F->bold, sz * 0.5f / S, ImVec2(a.x + (sz - ts.x) * 0.5f, a.y + (sz - ts.y) * 0.5f), White(0.95f), letter);
}

void Chip(ImDrawList* dl, ImVec2 rightTop, const char* text, const ImVec4& col) {
    const ImVec2 ts = TextSize(F->semibold, 12, text);
    const float h = ts.y + 8 * S, w = ts.x + 26 * S;
    const ImVec2 a(rightTop.x - w, rightTop.y), b(rightTop.x, rightTop.y + h);
    dl->AddRectFilled(a, b, C(col, 0.16f), h * 0.5f);
    dl->AddRect(a, b, C(col, 0.30f), h * 0.5f, 0, 1.f * S);
    dl->AddCircleFilled(ImVec2(a.x + 11 * S, a.y + h * 0.5f), 3.5f * S, C(col), 16);
    Text(dl, F->semibold, 12, ImVec2(a.x + 19 * S, a.y + 4 * S), C(Lerp4(col, ImVec4(1, 1, 1, 1), 0.35f)), text);
}

void TrafficLights(ViewModel& vm, ViewActions& act, ImVec2 o) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float r = 6.5f * S, gap = 20 * S;
    const ImVec2 c0(o.x + 20 * S, o.y + 22 * S);
    const ImVec2 groupA(c0.x - r - 4 * S, c0.y - r - 4 * S), groupB(c0.x + 2 * gap + r + 4 * S, c0.y + r + 4 * S);
    const bool groupHover = ImGui::IsMouseHoveringRect(groupA, groupB);
    const ImU32 cols[3] = {Rgba(1.f, 0.37f, 0.34f, 1), Rgba(1.f, 0.74f, 0.18f, 1), Rgba(0.16f, 0.78f, 0.25f, 1)};
    const char* ids[3] = {"##tl_close", "##tl_min", "##tl_max"};
    for (int i = 0; i < 3; i++) {
        const ImVec2 c(c0.x + i * gap, c0.y);
        ImGui::SetCursorScreenPos(ImVec2(c.x - r - 3 * S, c.y - r - 3 * S));
        const bool pressed = ImGui::InvisibleButton(ids[i], ImVec2(2 * r + 6 * S, 2 * r + 6 * S));
        if (pressed) (i == 0 ? act.close : i == 1 ? act.minimize : act.maximize) = true;
        const ImU32 col = vm.active || groupHover ? cols[i] : White(0.18f);
        dl->AddCircleFilled(c, r, col, 24);
        dl->AddCircle(c, r - 0.25f * S, Rgba(0, 0, 0, 0.18f), 24, 1.f * S);
        if (groupHover) {
            const ImU32 g = Rgba(0.2f, 0.05f, 0.03f, 0.75f);
            const float k = 3.f * S;
            if (i == 0) {
                dl->AddLine(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k, c.y + k), g, 1.4f * S);
                dl->AddLine(ImVec2(c.x + k, c.y - k), ImVec2(c.x - k, c.y + k), g, 1.4f * S);
            } else if (i == 1) {
                dl->AddLine(ImVec2(c.x - k - 0.5f * S, c.y), ImVec2(c.x + k + 0.5f * S, c.y), g, 1.5f * S);
            } else {
                dl->AddTriangleFilled(ImVec2(c.x - k, c.y - k), ImVec2(c.x + k * 0.6f, c.y - k), ImVec2(c.x - k, c.y + k * 0.6f), g);
                dl->AddTriangleFilled(ImVec2(c.x + k, c.y + k), ImVec2(c.x - k * 0.6f, c.y + k), ImVec2(c.x + k, c.y - k * 0.6f), g);
            }
        }
    }
    vm.trafficLightsRight = groupB.x - o.x + 6 * S;
}

// Segmented control with a sliding glass thumb
bool Segmented(const char* id, ImVec2 a, float w, int* value, const char* const* labels, const int* values, int n, bool enabled) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float h = 36 * S;
    const ImVec2 b(a.x + w, a.y + h);
    dl->AddRectFilled(a, b, Rgba(0, 0, 0, 0.22f), h * 0.5f);
    dl->AddRect(a, b, White(0.07f), h * 0.5f, 0, 1.f * S);
    int sel = 0;
    for (int i = 0; i < n; i++)
        if (values[i] == *value) sel = i;
    const float cw = (w - 6 * S) / n;
    const float x = Anim(ImGui::GetID(id), float(sel), 18.f);
    const ImVec2 ta(a.x + 3 * S + x * cw, a.y + 3 * S), tb(ta.x + cw, b.y - 3 * S);
    SoftShadow(dl, ta, tb, (tb.y - ta.y) * 0.5f, 0.8f);
    Glass(dl, ta, tb, (tb.y - ta.y) * 0.5f, enabled ? 0.27f : 0.12f, ImVec4(1, 1, 1, 1), false);
    bool changed = false;
    for (int i = 0; i < n; i++) {
        const ImVec2 ca(a.x + 3 * S + i * cw, a.y);
        ImGui::SetCursorScreenPos(ca);
        ImGui::PushID(i);
        ImGui::BeginDisabled(!enabled);
        if (ImGui::InvisibleButton(id, ImVec2(cw, h)) && *value != values[i]) {
            *value = values[i];
            changed = true;
        }
        ImGui::EndDisabled();
        ImGui::PopID();
        float fs = 14;  // long words in some languages: smaller letters instead of running over the edge
        while (fs > 9 && TextSize(F->semibold, fs, labels[i]).x > cw - 8 * S) fs -= 0.5f;
        const ImVec2 ts = TextSize(F->semibold, fs, labels[i]);
        const float on = std::clamp(1.f - std::fabs(x - i), 0.f, 1.f);
        Text(dl, F->semibold, fs, ImVec2(ca.x + (cw - ts.x) * 0.5f, a.y + (h - ts.y) * 0.5f),
             White((enabled ? 0.55f : 0.3f) + (enabled ? 0.45f : 0.2f) * on), labels[i]);
    }
    return changed;
}

// Slider 0..100 with a gradient fill. Returns true while the value changes; *done when the knob is let go.
bool Slider(const char* id, ImVec2 a, float w, int* value, bool* done) {
    const float h = 24 * S, kr = 9 * S, cy = a.y + h * 0.5f;
    ImGui::SetCursorScreenPos(a);
    ImGui::InvisibleButton(id, ImVec2(w, h));
    bool changed = false;
    if (ImGui::IsItemActive()) {
        const float t = std::clamp((ImGui::GetIO().MousePos.x - a.x - kr) / (w - 2 * kr), 0.f, 1.f);
        const int v = int(std::lround(t * 100));
        changed = v != *value;
        *value = v;
    }
    if (ImGui::IsItemDeactivated()) *done = true;
    const float hov = Anim(ImGui::GetID(id), ImGui::IsItemHovered() || ImGui::IsItemActive() ? 1.f : 0.f, 18.f);
    const float x = a.x + kr + (w - 2 * kr) * *value / 100.f, th = 3 * S;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(ImVec2(a.x, cy - th), ImVec2(a.x + w, cy + th), White(0.13f), th);
    if (*value > 0) {
        const int v0 = dl->VtxBuffer.Size;
        dl->AddRectFilled(ImVec2(a.x, cy - th), ImVec2(x, cy + th), IM_COL32_WHITE, th);
        ShadeX(dl, v0, a.x, a.x + w, kIndigo, kTeal);
    }
    dl->AddCircleFilled(ImVec2(x, cy + 1.5f * S), kr + 0.5f * S, Rgba(0, 0, 0, 0.22f), 32);
    dl->AddCircleFilled(ImVec2(x, cy), kr + 1 * S * hov, IM_COL32_WHITE, 32);
    return changed;
}

// The picture page's styles
struct Preset { Str name; PictureSettings v; };
const Preset kPresets[] = {
    {S_OFF, {}},
    {S_PRE_SHARP, {60, 0, 0, 0}},
    {S_PRE_VIVID, {40, 45, 20, 0}},
    {S_PRE_DARK, {30, 0, 0, 60}},
};

// Small drawing for each style: an empty ring, an edged diamond, three colours, a moon
void PresetIcon(ImDrawList* dl, int i, ImVec2 c, float r) {
    if (i == 0) {
        dl->AddCircle(c, r * 0.8f, White(0.6f), 32, 1.8f * S);
        dl->AddLine(ImVec2(c.x - r * 0.56f, c.y + r * 0.56f), ImVec2(c.x + r * 0.56f, c.y - r * 0.56f), White(0.6f), 1.8f * S);
    } else if (i == 1) {
        const int v0 = dl->VtxBuffer.Size;
        dl->AddQuadFilled(ImVec2(c.x, c.y - r), ImVec2(c.x + r, c.y), ImVec2(c.x, c.y + r), ImVec2(c.x - r, c.y), IM_COL32_WHITE);
        ShadeY(dl, v0, c.y - r, c.y + r, ImVec4(0.75f, 0.92f, 1, 1), kBlue);
        dl->AddLine(ImVec2(c.x, c.y - r), ImVec2(c.x, c.y + r), White(0.8f), 1.2f * S);
    } else if (i == 2) {
        dl->AddCircleFilled(ImVec2(c.x, c.y - r * 0.38f), r * 0.6f, C(kRed, 0.85f), 32);
        dl->AddCircleFilled(ImVec2(c.x - r * 0.4f, c.y + r * 0.32f), r * 0.6f, C(kGreen, 0.75f), 32);
        dl->AddCircleFilled(ImVec2(c.x + r * 0.4f, c.y + r * 0.32f), r * 0.6f, C(kBlue, 0.75f), 32);
    } else {
        // crescent: the outer circle's arc there, a smaller circle's arc back
        ImVec2 p[40];
        const float R = r * 0.95f, a0 = 0.75f, d = 0.32f * R;
        const float ex = R * std::cos(a0), ey = R * std::sin(a0), ri = std::hypot(ex - d, ey), b0 = std::atan2(ey, ex - d);
        for (int k = 0; k < 20; k++) {
            const float t = k / 19.f, ti = (k + 1) / 21.f, oa = a0 + (6.2831853f - 2 * a0) * t, ia = 6.2831853f - b0 - (6.2831853f - 2 * b0) * ti;
            p[k] = ImVec2(c.x + R * std::cos(oa), c.y + R * std::sin(oa));
            p[20 + k] = ImVec2(c.x + d + ri * std::cos(ia), c.y + ri * std::sin(ia));
        }
        dl->AddConcavePolyFilled(p, 40, C(kOrange));
    }
}

void SectionLabel(ImDrawList* dl, ImVec2 p, const char* t, const char* right = nullptr, float rightEdge = 0) {
    Text(dl, F->semibold, 11.5f, p, White(0.45f), t);
    if (right) {
        const ImVec2 ts = TextSize(F->medium, 11.5f, right);
        Text(dl, F->medium, 11.5f, ImVec2(rightEdge - ts.x, p.y), White(0.35f), right);
    }
}

void Globe(ImDrawList* dl, ImVec2 c, float r, ImU32 col) {
    const float w = 1.3f * S;
    dl->AddCircle(c, r, col, 32, w);
    dl->AddEllipse(c, ImVec2(r * 0.45f, r), col, 0.f, 32, w);
    dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), col, w);
    dl->AddLine(ImVec2(c.x - r * 0.86f, c.y - r * 0.5f), ImVec2(c.x + r * 0.86f, c.y - r * 0.5f), col, w);
    dl->AddLine(ImVec2(c.x - r * 0.86f, c.y + r * 0.5f), ImVec2(c.x + r * 0.86f, c.y + r * 0.5f), col, w);
}

// Globe + language code at the right of the title bar; opens a list of the 10 languages.
void LanguageButton(ViewModel& vm, ViewActions& act, ImVec2 rightCenter) {
    ImDrawList* dl = ImGui::GetWindowDrawList();
    char code[8];
    snprintf(code, sizeof code, "%s", LanguageCode(vm.language));
    for (char* c = code; *c; c++) *c = (char)std::toupper((unsigned char)*c);
    const ImVec2 ts = TextSize(F->semibold, 11.5f, code);
    const float h = 24 * S, w = 14 * S + 8 * S + ts.x + 14 * S;
    const ImVec2 a(rightCenter.x - w, rightCenter.y - h * 0.5f), b(rightCenter.x, rightCenter.y + h * 0.5f);
    ImGui::SetCursorScreenPos(a);
    if (ImGui::InvisibleButton("##lang", ImVec2(w, h))) ImGui::OpenPopup("##langpop");
    const bool hov = ImGui::IsItemHovered();
    if (hov) ImGui::SetTooltip("%s", T(S_LANGUAGE));
    const float k = Anim(ImGui::GetID("##langhv"), hov ? 1.f : 0.f, 18.f);
    dl->AddRectFilled(a, b, White(0.07f + 0.07f * k), h * 0.5f);
    dl->AddRect(a, b, White(0.10f + 0.08f * k), h * 0.5f, 0, 1.f * S);
    Globe(dl, ImVec2(a.x + 14 * S, rightCenter.y), 6.2f * S, White(0.8f));
    Text(dl, F->semibold, 11.5f, ImVec2(a.x + 25 * S, rightCenter.y - ts.y * 0.5f), White(0.85f), code);
    vm.languageButtonLeft = a.x;

    ImGui::SetNextWindowPos(ImVec2(b.x, b.y + 6 * S), ImGuiCond_Appearing, ImVec2(1, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6 * S, 6 * S));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 14 * S);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImVec4(0.11f, 0.12f, 0.16f, 0.97f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(1, 1, 1, 0.14f));
    if (ImGui::BeginPopup("##langpop")) {
        ImDrawList* pdl = ImGui::GetWindowDrawList();
        const float rw = 176 * S, rh = 34 * S;
        for (int i = 0; i < kLanguageCount; i++) {
            ImGui::PushID(i);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            if (ImGui::InvisibleButton("l", ImVec2(rw, rh))) {
                vm.language = i;
                act.languageChanged = true;
                ImGui::CloseCurrentPopup();
            }
            const bool on = i == vm.language, hv = ImGui::IsItemHovered();
            if (on || hv) pdl->AddRectFilled(p, ImVec2(p.x + rw, p.y + rh), on ? C(kBlue, 0.55f) : White(0.07f), 9 * S);
            const ImVec2 t2 = TextSize(F->medium, 14, LanguageName(i));
            Text(pdl, F->medium, 14, ImVec2(p.x + 12 * S, p.y + (rh - t2.y) * 0.5f), White(0.95f), LanguageName(i));
            if (on) {  // check mark
                const ImVec2 c(p.x + rw - 18 * S, p.y + rh * 0.5f);
                pdl->AddLine(ImVec2(c.x - 5 * S, c.y), ImVec2(c.x - 1.5f * S, c.y + 3.5f * S), White(1), 2.f * S);
                pdl->AddLine(ImVec2(c.x - 1.5f * S, c.y + 3.5f * S), ImVec2(c.x + 5 * S, c.y - 4 * S), White(1), 2.f * S);
            }
            ImGui::PopID();
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}

}  // namespace

// ============================================================================
void ApplyPanelStyle(float scale) {
    ImGuiStyle& st = ImGui::GetStyle();
    st = ImGuiStyle();
    st.WindowPadding = ImVec2(0, 0);
    st.WindowBorderSize = 0;
    st.WindowRounding = 0;
    st.ChildBorderSize = 0;
    st.PopupRounding = 12;
    st.PopupBorderSize = 1;
    st.FrameRounding = 8;
    st.ItemSpacing = ImVec2(0, 0);
    st.ScrollbarSize = 6;
    st.ScrollbarRounding = 6;
    st.ScaleAllSizes(scale);
    ImVec4* c = st.Colors;
    c[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = ImVec4(0.12f, 0.12f, 0.15f, 0.96f);
    c[ImGuiCol_Border] = ImVec4(1, 1, 1, 0.12f);
    c[ImGuiCol_Text] = ImVec4(1, 1, 1, 0.95f);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = ImVec4(1, 1, 1, 0.18f);
    c[ImGuiCol_ScrollbarGrabHovered] = ImVec4(1, 1, 1, 0.28f);
    c[ImGuiCol_ScrollbarGrabActive] = ImVec4(1, 1, 1, 0.35f);
    c[ImGuiCol_NavCursor] = ImVec4(0, 0, 0, 0);
}

void DrawPanel(ViewModel& vm, ViewActions& act, const ViewFonts& fonts, float scale) {
    S = scale;
    F = &fonts;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);
    ImGui::Begin("##panel", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 o = vp->Pos, size = vp->Size;
    const float W = size.x, H = size.y, M = 18 * S;

    // ---- background: a dark tint over the OS blur, with soft colour glows ("liquid" light)
    {
        int v0 = bg->VtxBuffer.Size;
        bg->AddRectFilled(o, ImVec2(o.x + W, o.y + H), IM_COL32_WHITE);
        ShadeY(bg, v0, o.y, o.y + H, ImVec4(0.10f, 0.11f, 0.16f, vm.active ? 0.40f : 0.70f), ImVec4(0.05f, 0.06f, 0.09f, vm.active ? 0.58f : 0.80f));
        const float t = (float)ImGui::GetTime();
        auto glow = [&](ImVec2 c, float r, ImVec4 col) {
            for (int i = 0; i < 10; i++) {
                const float k = 1.f - i / 10.f;
                bg->AddCircleFilled(c, r * k, C(col, 0.018f), 48);
            }
        };
        glow(ImVec2(o.x + W * (0.15f + 0.03f * std::sin(t * 0.3f)), o.y + H * 0.08f), W * 0.75f, kIndigo);
        glow(ImVec2(o.x + W * (0.95f + 0.03f * std::cos(t * 0.25f)), o.y + H * 0.62f), W * 0.65f, kBlue);
        bg->AddRect(o, ImVec2(o.x + W, o.y + H), White(0.10f), 0, 0, 1.f * S);
    }

    // ---- title bar
    TrafficLights(vm, act, o);
    {
        const char* title = "FrameDuplicate";
        const ImVec2 ts = TextSize(F->semibold, 13.5f, title);
        Text(dl, F->semibold, 13.5f, ImVec2(o.x + (W - ts.x) * 0.5f, o.y + 22 * S - ts.y * 0.5f), White(vm.active ? 0.85f : 0.5f), title);
    }
    vm.captionHeight = 44 * S;
    LanguageButton(vm, act, ImVec2(o.x + W - 14 * S, o.y + 22 * S));

    float y = o.y + 52 * S;
    const float x0 = o.x + M, x1 = o.x + W - M, cw = x1 - x0;

    // ---- the two pages (the advanced settings need the room)
    const bool advancedPage = vm.advancedOpen && vm.page == 0;
    if (!advancedPage) {
        const char* const tabs[] = {T(S_TAB_GEN), T(S_TAB_PIC)};
        static const int pages[] = {0, 1};
        Segmented("##page", ImVec2(x0, y), cw, &vm.page, tabs, pages, 2, true);
        y += 36 * S + 14 * S;
    }

    // ---- hero
    const bool picturePage = vm.page == 1;
    Text(dl, F->bold, 26, ImVec2(x0, y), White(1), T(picturePage ? S_PIC_TITLE : S_TITLE));
    {
        const char* st = vm.running ? (vm.bypass ? T(S_STANDBY) : T(S_RUNNING)) : T(S_READY);
        const ImVec4 col = vm.running ? (vm.bypass ? kOrange : kGreen) : ImVec4(0.75f, 0.78f, 0.85f, 1);
        Chip(dl, ImVec2(x1, y + 6 * S), st, col);
    }
    y += 36 * S;
    if (advancedPage) y += 6 * S;
    else y += TextWrapped(dl, F->regular, 13.5f, ImVec2(x0, y), cw, White(0.55f),
                     T(picturePage ? S_PIC_SUBTITLE : S_SUBTITLE)) + 18 * S;

    // primary action, on both pages
    auto StartStop = [&] {
        if (vm.running) {
            if (Capsule("##stop", T(S_STOP), ImVec2(x0, y), ImVec2(cw, 48 * S), 2)) act.stop = true;
        } else {
            const bool can = vm.selected >= 0;
            if (Capsule("##start", can ? T(S_START) : T(S_PICK_FIRST), ImVec2(x0, y), ImVec2(cw, 48 * S), 1, can)) act.start = true;
        }
        y += 48 * S + 12 * S;
        if (!vm.message.empty()) {
            y += TextWrapped(dl, F->regular, 12.5f, ImVec2(x0 + 4 * S, y), cw - 8 * S,
                             vm.messageError ? C(kRed, 0.95f) : White(0.5f), vm.message.c_str()) + 10 * S;
        }
    };

    // ---- newer version on GitHub (not while a game is running)
    const bool updateCard = !picturePage && !vm.running && (vm.update == ViewModel::kAvailable || vm.update == ViewModel::kLoading || vm.update == ViewModel::kFailed);
    if (updateCard) {
        const float top = y, pad = 14 * S;
        const bool failed = vm.update == ViewModel::kFailed, loading = vm.update == ViewModel::kLoading;
        char title[200], label[100];
        snprintf(title, sizeof title, T(S_UPD_TITLE), vm.newVersion.c_str());
        snprintf(label, sizeof label, T(S_UPD_LOADING), vm.updatePercent);
        const char* body = T(failed ? S_UPD_FAILED : S_UPD_BODY);
        const float head = failed ? 0.f : 22 * S;
        const float textH = F->regular->CalcTextSizeA(13 * S, FLT_MAX, cw - 2 * pad, body).y;
        const float hgt = pad + head + textH + 14 * S + 36 * S + pad;
        Glass(dl, ImVec2(x0, top), ImVec2(x1, top + hgt), 18 * S, 0.10f, failed ? kOrange : kBlue);
        if (!failed) Text(dl, F->semibold, 14.5f, ImVec2(x0 + pad, top + pad), White(1), title);
        TextWrapped(dl, F->regular, 13, ImVec2(x0 + pad, top + pad + head), cw - 2 * pad, White(0.7f), body);
        if (Capsule("##update", loading ? label : T(failed ? S_UPD_PAGE : S_UPD_BUTTON), ImVec2(x0 + pad, top + hgt - pad - 36 * S),
                    ImVec2(cw - 2 * pad, 36 * S), failed ? 0 : 1, !loading))
            (failed ? act.openWebsite : act.installUpdate) = true;
        y = top + hgt + 16 * S;
    }

    // ---- FrameBoost 1.x leftovers
    if (!picturePage && (!vm.legacyNames.empty() || !vm.legacyMsg.empty())) {
        const float top = y;
        const float pad = 14 * S;
        std::string body;
        if (!vm.legacyNames.empty()) {
            std::string names;
            for (size_t i = 0; i < vm.legacyNames.size(); i++) names += (i ? ", " : "") + vm.legacyNames[i];
            char tb[600];
            snprintf(tb, sizeof tb, T(S_LEGACY_BODY), names.c_str());
            body = tb;
        } else {
            body = vm.legacyMsg;
        }
        const float textH = F->regular->CalcTextSizeA(13 * S, FLT_MAX, cw - 2 * pad, body.c_str()).y;
        const float hgt = pad + 20 * S + textH + (vm.legacyNames.empty() ? pad : 14 * S + 36 * S + pad);
        Glass(dl, ImVec2(x0, top), ImVec2(x1, top + hgt), 18 * S, 0.10f, vm.legacyNames.empty() ? kGreen : kOrange);
        Text(dl, F->semibold, 14.5f, ImVec2(x0 + pad, top + pad), White(1),
             vm.legacyNames.empty() ? T(S_CLEANED) : T(S_LEGACY_TITLE));
        TextWrapped(dl, F->regular, 13, ImVec2(x0 + pad, top + pad + 22 * S), cw - 2 * pad, White(0.7f), body.c_str());
        if (!vm.legacyNames.empty()) {
            if (Capsule("##clean", T(S_CLEAN), ImVec2(x0 + pad, top + hgt - pad - 36 * S), ImVec2(cw - 2 * pad, 36 * S), 1)) act.cleanup = true;
        } else {
            ImGui::SetCursorScreenPos(ImVec2(x0, top));
            if (ImGui::InvisibleButton("##legacyok", ImVec2(cw, hgt))) act.dismissLegacy = true;
        }
        y = top + hgt + 16 * S;
    }

    // ---- older FrameBoost downloads
    if (!picturePage && vm.oldCount > 0 && !updateCard) {
        const float top = y, pad = 14 * S;
        char body[300];
        snprintf(body, sizeof body, T(S_OLD_BODY), vm.oldCount, vm.oldMB);
        const float textH = F->regular->CalcTextSizeA(13 * S, FLT_MAX, cw - 2 * pad, body).y;
        const float hgt = pad + 22 * S + textH + 14 * S + 36 * S + pad;
        Glass(dl, ImVec2(x0, top), ImVec2(x1, top + hgt), 18 * S, 0.10f, kTeal);
        Text(dl, F->semibold, 14.5f, ImVec2(x0 + pad, top + pad), White(1), T(S_OLD_TITLE));
        TextWrapped(dl, F->regular, 13, ImVec2(x0 + pad, top + pad + 22 * S), cw - 2 * pad, White(0.7f), body);
        if (Capsule("##recycle", T(S_OLD_DELETE), ImVec2(x0 + pad, top + hgt - pad - 36 * S), ImVec2(cw - 2 * pad, 36 * S), 0))
            act.recycleOld = true;
        y = top + hgt + 16 * S;
    }

    if (vm.page == 1) {
        // ================= picture page
        int current = -1;
        for (int i = 0; i < 4; i++)
            if (vm.picture == kPresets[i].v) current = i;
        SectionLabel(dl, ImVec2(x0 + 4 * S, y), T(S_PIC_STYLE), T(current < 0 ? S_PRE_CUSTOM : kPresets[current].name), x1 - 4 * S);
        y += 20 * S;
        const float gap = 10 * S, pw = (cw - gap) * 0.5f, ph = (H < 770 * S ? 70 : 84) * S;
        for (int i = 0; i < 4; i++) {
            const ImVec2 a(x0 + (i % 2) * (pw + gap), y + (i / 2) * (ph + gap)), b(a.x + pw, a.y + ph);
            ImGui::PushID(i);
            ImGui::SetCursorScreenPos(a);
            if (ImGui::InvisibleButton("##preset", ImVec2(pw, ph))) {
                vm.picture = kPresets[i].v;
                act.pictureChanged = act.pictureDone = true;
            }
            const float hv = Anim(ImGui::GetID("hv"), ImGui::IsItemHovered() ? 1.f : 0.f, 18.f);
            const float on = Anim(ImGui::GetID("on"), i == current ? 1.f : 0.f, 16.f);
            ImGui::PopID();
            Glass(dl, a, b, 18 * S, 0.07f + 0.04f * hv);
            if (on > 0.01f) {
                int v0 = dl->VtxBuffer.Size;
                dl->AddRectFilled(a, b, IM_COL32_WHITE, 18 * S);
                ShadeX(dl, v0, a.x, b.x, ImVec4(kBlue.x, kBlue.y, kBlue.z, 0.42f * on), ImVec4(kIndigo.x, kIndigo.y, kIndigo.z, 0.30f * on));
                dl->AddRect(a, b, White(0.55f * on), 18 * S, 0, 1.6f * S);
            }
            PresetIcon(dl, i, ImVec2(a.x + 27 * S, a.y + 27 * S), 12 * S);
            TextFit(dl, F->semibold, 15, ImVec2(a.x + 15 * S, b.y - 29 * S), pw - 26 * S, White(0.75f + 0.25f * on), T(kPresets[i].name));
        }
        y += 2 * ph + gap + 20 * S;

        SectionLabel(dl, ImVec2(x0 + 4 * S, y), T(S_PIC_ADJUST));
        y += 20 * S;
        struct { Str name; int* v; } sliders[] = {{S_SL_SHARP, &vm.picture.sharpness},
                                                  {S_SL_VIB, &vm.picture.vibrance},
                                                  {S_SL_CON, &vm.picture.contrast},
                                                  {S_SL_DARK, &vm.picture.shadows}};
        const float pad = 16 * S, rh = 53 * S;
        Glass(dl, ImVec2(x0, y), ImVec2(x1, y + 4 * rh + 14 * S), 20 * S, 0.07f);
        y += 11 * S;
        for (int i = 0; i < 4; i++) {
            char num[8], id[16];
            snprintf(num, sizeof num, "%d", *sliders[i].v);
            snprintf(id, sizeof id, "##pic%d", i);
            const float nw = TextSize(F->semibold, 14, num).x;
            TextFit(dl, F->medium, 14, ImVec2(x0 + pad, y), cw - 2 * pad - 40 * S, White(0.92f), T(sliders[i].name));
            Text(dl, F->semibold, 14, ImVec2(x1 - pad - nw, y), White(*sliders[i].v > 0 ? 0.9f : 0.4f), num);
            if (Slider(id, ImVec2(x0 + pad, y + 20 * S), cw - 2 * pad, sliders[i].v, &act.pictureDone)) act.pictureChanged = true;
            y += rh;
        }
        y += 3 * S + 10 * S;
        if (vm.message.empty())  // a message takes the hint's room
            y += TextWrapped(dl, F->regular, 12.5f, ImVec2(x0 + 4 * S, y), cw - 8 * S, White(0.45f), T(S_PIC_HINT)) + 16 * S;
        // in a tall window the button stays at the bottom, as on the other page
        const float msgH = vm.message.empty() ? 0.f : F->regular->CalcTextSizeA(12.5f * S, FLT_MAX, cw - 8 * S, vm.message.c_str()).y + 10 * S;
        y = std::max(y, o.y + H - M - msgH - 48 * S);
        StartStop();
    } else {
    // ---- bottom block height (measured last frame) so the list fills the rest
    ImGuiStorage* st = ImGui::GetStateStorage();
    const ImGuiID bottomId = ImGui::GetID("##bottomH");
    const float bottomH = st->GetFloat(bottomId, 260 * S);

    if (vm.advancedOpen) {
        // ---- settings page (replaces the list / running card, like an iOS settings screen)
        ImGui::SetCursorScreenPos(ImVec2(x0, y - 4 * S));
        if (ImGui::InvisibleButton("##back", ImVec2(cw * 0.6f, 24 * S))) vm.advancedOpen = false;
        const bool bh = ImGui::IsItemHovered();
        Chevron(dl, ImVec2(x0 + 8 * S, y + 7 * S), 5 * S, 2.f, C(kBlue, bh ? 1.f : 0.85f));
        Text(dl, F->semibold, 11.5f, ImVec2(x0 + 18 * S, y), C(kBlue, bh ? 1.f : 0.85f), T(S_ADVANCED));
        y += 22 * S;
        struct RowDef { const char* label; const char* sub; bool* v; };
        RowDef rows[] = {
            {T(S_SMART), T(S_SMART_SUB), &vm.smart},
            {T(S_LOWLAT), T(S_LOWLAT_SUB), &vm.lowLatency},
            {T(S_HALF), T(S_HALF_SUB), &vm.halfRate},
            {T(S_PROTECT), T(S_PROTECT_SUB), &vm.protectFps},
            {T(S_STATS), nullptr, &vm.showStats},
            {T(S_VRR), T(S_VRR_SUB), &vm.vrr},
            {T(S_SAMPLES), T(S_SAMPLES_SUB), &vm.samples},
            {T(S_FORCE), T(S_FORCE_SUB), &vm.forceRun},
        };
        const int n = 8;
        const float rh = 47 * S, pad = 14 * S;
        const float top = y, hgt = n * rh + 8 * S + 48 * S;
        Glass(dl, ImVec2(x0, top), ImVec2(x1, top + hgt), 20 * S, 0.07f);
        float ry = top + 4 * S;
        for (int i = 0; i < n; i++) {
            const float ty = ry + (rows[i].sub ? 6 * S : 14 * S);
            TextFit(dl, F->medium, 14, ImVec2(x0 + pad, ty), cw - 2 * pad - 56 * S, White(0.92f), rows[i].label);
            if (rows[i].sub) TextFit(dl, F->regular, 11.5f, ImVec2(x0 + pad, ty + 19 * S), cw - 2 * pad - 56 * S, White(0.42f), rows[i].sub);
            char id[16];
            snprintf(id, sizeof id, "##sw%d", i);
            if (Switch(id, ImVec2(x1 - pad - 46 * S, ry + (rh - 28 * S) * 0.5f), rows[i].v)) act.settingsChanged = true;
            if (i + 1 < n) dl->AddLine(ImVec2(x0 + pad, ry + rh), ImVec2(x1 - pad, ry + rh), White(0.07f), 1.f * S);
            ry += rh;
        }
        if (Capsule("##scene", vm.testScene ? T(S_SCENE_CLOSE) : T(S_SCENE_OPEN), ImVec2(x0 + pad, ry + 6 * S),
                    ImVec2(cw - 2 * pad, 36 * S), 0))
            act.toggleTestScene = true;
        y = std::max(top + hgt, o.y + H - bottomH - 18 * S) + 18 * S;
    } else if (vm.running) {
        // ---- running card
        const float top = y, pad = 16 * S;
        const float hgt = std::max(168 * S, o.y + H - bottomH - 18 * S - top);
        Glass(dl, ImVec2(x0, top), ImVec2(x1, top + hgt), 22 * S, 0.085f);
        AppIcon(dl, vm.targetIcon, vm.targetTitle, ImVec2(x0 + pad, top + pad), 40 * S);
        const ImVec4 clip(x0 + pad + 52 * S, top, x1 - pad, top + hgt);
        (void)clip;
        TextFit(dl, F->semibold, 15.5f, ImVec2(x0 + pad + 52 * S, top + pad + 1 * S), x1 - pad - (x0 + pad + 52 * S), White(1), vm.targetTitle);
        TextFit(dl, F->regular, 12.5f, ImVec2(x0 + pad + 52 * S, top + pad + 22 * S), x1 - pad - (x0 + pad + 52 * S), White(0.5f), vm.targetExe);
        const float ny = top + pad + 58 * S;
        if (vm.gpuBusy && !vm.bypass) {
            TextWrapped(dl, F->regular, 13.5f, ImVec2(x0 + pad, ny), cw - 2 * pad, White(0.72f), T(S_GPU_BUSY));
        } else if (vm.bypass) {
            char t[600];
            snprintf(t, sizeof t, T(S_BYPASS), vm.gameFps, vm.hz);
            TextWrapped(dl, F->regular, 13.5f, ImVec2(x0 + pad, ny), cw - 2 * pad, White(0.72f), t);
        } else {
            char a[16], b[16];
            snprintf(a, sizeof a, "%.0f", vm.gameFps);
            snprintf(b, sizeof b, "%.0f", vm.outFps);
            const float big = 40;
            const ImVec2 sa = TextSize(F->bold, big, a);
            Text(dl, F->bold, big, ImVec2(x0 + pad, ny), White(0.6f), a);
            // arrow
            const float ax = x0 + pad + sa.x + 14 * S, ay = ny + sa.y * 0.52f;
            dl->AddLine(ImVec2(ax, ay), ImVec2(ax + 22 * S, ay), White(0.45f), 2.f * S);
            dl->AddTriangleFilled(ImVec2(ax + 26 * S, ay), ImVec2(ax + 19 * S, ay - 5 * S), ImVec2(ax + 19 * S, ay + 5 * S), White(0.45f));
            const float bx = ax + 40 * S;
            int v0 = dl->VtxBuffer.Size;
            Text(dl, F->bold, big, ImVec2(bx, ny), IM_COL32_WHITE, b);
            const ImVec2 sb = TextSize(F->bold, big, b);
            ShadeX(dl, v0, bx, bx + sb.x, kTeal, ImVec4(0.55f, 0.55f, 1.f, 1));
            Text(dl, F->semibold, 14, ImVec2(bx + sb.x + 8 * S, ny + sa.y - 22 * S), White(0.5f), "FPS");
            Text(dl, F->regular, 12, ImVec2(x0 + pad, ny + sa.y + 2 * S), White(0.4f), T(S_LBL_WINDOW));
            Text(dl, F->regular, 12, ImVec2(bx, ny + sa.y + 2 * S), White(0.4f), T(S_LBL_SCREEN));
            float chartBottom = top + hgt - pad;
            if (!vm.diag.empty()) {
                TextFit(dl, F->regular, 11, ImVec2(x0 + pad, top + hgt - pad - 12 * S), cw - 2 * pad, White(0.38f), vm.diag);
                chartBottom -= 20 * S;
            }
            if (vm.autoFallback) {
                Text(dl, F->regular, 12, ImVec2(x0 + pad, top + hgt - pad - 14 * S), White(0.45f), T(S_FALLBACK));
                chartBottom -= 22 * S;
            }
            // live chart: window FPS (grey) and on-screen FPS (gradient), last ~30 s
            const float chartTop = ny + sa.y + 26 * S;
            if (chartBottom - chartTop > 50 * S && vm.fpsHistory.size() >= 2) {
                const ImVec2 ca(x0 + pad, chartTop), cb(x1 - pad, chartBottom);
                float top_ = 30;
                for (auto& h : vm.fpsHistory) top_ = std::max(top_, std::max(h.x, h.y));
                top_ = std::ceil(top_ * 1.15f / 30.f) * 30.f;
                for (int g = 1; g <= 3; g++) {
                    const float gy = cb.y - (cb.y - ca.y) * g / 3.f;
                    dl->AddLine(ImVec2(ca.x, gy), ImVec2(cb.x, gy), White(0.05f), 1.f * S);
                    char gl[16];
                    snprintf(gl, sizeof gl, "%.0f", top_ * g / 3.f);
                    Text(dl, F->regular, 10, ImVec2(ca.x, gy + 2 * S), White(0.25f), gl);
                }
                const int n = (int)vm.fpsHistory.size();
                auto pt = [&](int i, float v) {
                    return ImVec2(ca.x + (cb.x - ca.x) * i / float(std::max(1, n - 1)), cb.y - (cb.y - ca.y) * std::min(v, top_) / top_);
                };
                // area under the on-screen line
                for (int i = 0; i + 1 < n; i++) {
                    const ImVec2 p0 = pt(i, vm.fpsHistory[i].y), p1 = pt(i + 1, vm.fpsHistory[i + 1].y);
                    const int v0 = dl->VtxBuffer.Size;
                    dl->AddQuadFilled(p0, p1, ImVec2(p1.x, cb.y), ImVec2(p0.x, cb.y), IM_COL32_WHITE);
                    ShadeY(dl, v0, ca.y, cb.y, ImVec4(kTeal.x, kTeal.y, kTeal.z, 0.22f), ImVec4(kIndigo.x, kIndigo.y, kIndigo.z, 0.0f));
                }
                std::vector<ImVec2> lg, lo;
                for (int i = 0; i < n; i++) {
                    lg.push_back(pt(i, vm.fpsHistory[i].x));
                    lo.push_back(pt(i, vm.fpsHistory[i].y));
                }
                dl->AddPolyline(lg.data(), n, White(0.35f), 0, 1.6f * S);
                const int v0 = dl->VtxBuffer.Size;
                dl->AddPolyline(lo.data(), n, IM_COL32_WHITE, 0, 2.2f * S);
                ShadeX(dl, v0, ca.x, cb.x, kIndigo, kTeal);
                dl->AddCircleFilled(lo.back(), 3.5f * S, C(kTeal), 16);
            }
        }
        y = top + hgt + 18 * S;
    } else {
        // ---- window list
        char cnt[32];
        snprintf(cnt, sizeof cnt, T(S_OPEN_COUNT), (int)vm.windows.size());
        SectionLabel(dl, ImVec2(x0 + 4 * S, y), T(S_PICK), cnt, x1 - 4 * S);
        y += 20 * S;
        const float listBottom = std::max(y + 150 * S, o.y + H - bottomH - 18 * S);
        const float listH = listBottom - y;
        Glass(dl, ImVec2(x0, y), ImVec2(x1, y + listH), 20 * S, 0.06f);
        ImGui::SetCursorScreenPos(ImVec2(x0 + 4 * S, y + 4 * S));
        ImGui::BeginChild("##list", ImVec2(cw - 8 * S, listH - 8 * S), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
        ImDrawList* ldl = ImGui::GetWindowDrawList();
        if (vm.windows.empty()) {
            const char* t = T(S_NO_WINDOWS);
            TextWrapped(ldl, F->regular, 13.5f, ImVec2(ImGui::GetCursorScreenPos().x + 12 * S, ImGui::GetCursorScreenPos().y + 14 * S),
                        cw - 40 * S, White(0.5f), t);
        }
        const float rowH = 54 * S;
        for (int i = 0; i < (int)vm.windows.size(); i++) {
            const ViewWindow& w = vm.windows[i];
            ImGui::PushID(i);
            const ImVec2 p = ImGui::GetCursorScreenPos();
            const float rw = ImGui::GetContentRegionAvail().x;
            if (ImGui::InvisibleButton("row", ImVec2(rw, rowH))) act.select = i;
            if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(0)) {
                act.select = i;
                act.start = true;
            }
            const bool hov = ImGui::IsItemHovered();
            const bool sel = i == vm.selected;
            const float hs = Anim(ImGui::GetID("hv"), hov ? 1.f : 0.f, 18.f);
            const float ss = Anim(ImGui::GetID("sl"), sel ? 1.f : 0.f, 16.f);
            const ImVec2 a(p.x + 2 * S, p.y + 2 * S), b(p.x + rw - 2 * S, p.y + rowH - 2 * S);
            if (ss > 0.01f) {
                int v0 = ldl->VtxBuffer.Size;
                ldl->AddRectFilled(a, b, IM_COL32_WHITE, 14 * S);
                ShadeX(ldl, v0, a.x, b.x, ImVec4(kBlue.x, kBlue.y, kBlue.z, 0.42f * ss), ImVec4(kIndigo.x, kIndigo.y, kIndigo.z, 0.30f * ss));
                v0 = ldl->VtxBuffer.Size;
                ldl->AddRect(a, b, IM_COL32_WHITE, 14 * S, 0, 1.f * S);
                ShadeY(ldl, v0, a.y, b.y, ImVec4(1, 1, 1, 0.35f * ss), ImVec4(1, 1, 1, 0.08f * ss));
            } else if (hs > 0.01f) {
                ldl->AddRectFilled(a, b, White(0.06f * hs), 14 * S);
            }
            AppIcon(ldl, w.icon, w.title, ImVec2(a.x + 10 * S, p.y + (rowH - 32 * S) * 0.5f), 32 * S);
            const float tx = a.x + 54 * S;
            const ImVec4 clip(tx, p.y, b.x - 12 * S, p.y + rowH);
            (void)clip;
            TextFit(ldl, F->medium, 14.5f, ImVec2(tx, p.y + 9 * S), b.x - 12 * S - tx, White(0.95f), w.title);
            std::string sub = w.exe + (w.minimized ? std::string("  \xC2\xB7  ") + T(S_MINIMIZED) : std::string());
            TextFit(ldl, F->regular, 12, ImVec2(tx, p.y + 29 * S), b.x - 12 * S - tx, White(0.45f), sub);
            if (i + 1 < (int)vm.windows.size() && !sel && i + 1 != vm.selected)
                ldl->AddLine(ImVec2(tx, p.y + rowH), ImVec2(b.x - 8 * S, p.y + rowH), White(0.06f), 1.f * S);
            ImGui::PopID();
        }
        ImGui::EndChild();
        y = listBottom + 18 * S;
    }

    // ================= bottom block
    const float bottomStart = y;
    {
        SectionLabel(dl, ImVec2(x0 + 4 * S, y), T(S_MULT));
        y += 20 * S;
        const char* const labels[] = {T(S_OFF), "2x", "3x", "4x", "6x", T(S_AUTO)};
        static const int values[] = {kViewOff, kViewX2, kViewX3, kViewX4, kViewX6, kViewAuto};
        if (Segmented("##mode", ImVec2(x0, y), cw, &vm.mode, labels, values, 6, !vm.running)) act.settingsChanged = true;
        y += 36 * S + 10 * S;
        char hint[600];
        if (vm.running)
            snprintf(hint, sizeof hint, "%s", T(S_HINT_RUNNING));
        else if (vm.mode == kViewOff)
            snprintf(hint, sizeof hint, "%s", T(S_HINT_OFF));
        else if (vm.mode == kViewAuto)
            snprintf(hint, sizeof hint, T(S_HINT_AUTO), vm.hz);
        else if (vm.mode == kViewX2)
            snprintf(hint, sizeof hint, T(S_HINT_X2), vm.hz / 2);
        else if (vm.mode == kViewX3)
            snprintf(hint, sizeof hint, T(S_HINT_X3), vm.hz / 3);
        else {
            const int n = vm.mode == kViewX6 ? 6 : 4;
            snprintf(hint, sizeof hint, T(S_HINT_XN), n - 1, vm.hz / n);
        }
        y += TextWrapped(dl, F->regular, 12.5f, ImVec2(x0 + 4 * S, y), cw - 8 * S, White(0.45f), hint) + 18 * S;

        StartStop();

        // advanced
        bool open = vm.advancedOpen;
        ImGui::SetCursorScreenPos(ImVec2(x0, y));
        if (ImGui::InvisibleButton("##adv", ImVec2(cw, 30 * S))) {
            open = !open;
            vm.advancedOpen = open;
        }
        const bool advHov = ImGui::IsItemHovered();
        const float rot = Anim(ImGui::GetID("##advrot"), open ? 1.f : 0.f, 16.f);
        Chevron(dl, ImVec2(x0 + 10 * S, y + 15 * S), 5 * S, rot, White(advHov ? 0.8f : 0.5f));
        Text(dl, F->medium, 13.5f, ImVec2(x0 + 22 * S, y + 6 * S), White(advHov ? 0.9f : 0.6f), T(S_ADVANCED));
        y += 34 * S;
        y += TextWrapped(dl, F->regular, 11.5f, ImVec2(x0 + 4 * S, y), cw - 8 * S, White(0.32f),
                         T(S_FOOTER)) + 6 * S;
        // version and update check
        const std::string ver = "FrameDuplicate " + vm.version + "  \xC2\xB7  ";
        const char* what = T(vm.update == ViewModel::kChecking ? S_UPD_CHECKING : vm.update == ViewModel::kCurrent ? S_UPD_CURRENT : S_UPD_CHECK);
        const float vw = TextSize(F->regular, 11.5f, ver.c_str()).x;
        const ImVec2 ws = TextSize(F->medium, 11.5f, what);
        Text(dl, F->regular, 11.5f, ImVec2(x0 + 4 * S, y), White(0.32f), ver.c_str());
        ImGui::SetCursorScreenPos(ImVec2(x0 + 4 * S + vw, y - 4 * S));
        const bool link = vm.update != ViewModel::kChecking && vm.update != ViewModel::kLoading;
        if (ImGui::InvisibleButton("##updcheck", ImVec2(ws.x, ws.y + 8 * S)) && link) act.checkUpdate = true;
        Text(dl, F->medium, 11.5f, ImVec2(x0 + 4 * S + vw, y), link ? C(kBlue, ImGui::IsItemHovered() ? 1.f : 0.85f) : White(0.32f), what);
        y += ws.y + M;
    }
    st->SetFloat(bottomId, y - bottomStart);
    }

    // let the content scroll if the window is too short
    ImGui::SetCursorScreenPos(ImVec2(o.x, y));
    ImGui::Dummy(ImVec2(1, 1));
    ImGui::End();
}
