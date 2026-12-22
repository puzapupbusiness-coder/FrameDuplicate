#include "render/GameProfile.h"

#include <algorithm>
#include <cwctype>

namespace {
std::wstring Lower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t c) { return wchar_t(std::towlower(c)); });
    return s;
}
bool Has(const std::wstring& s, const wchar_t* part) { return s.find(part) != std::wstring::npos; }
}  // namespace

GameProfile PickGameProfile(const std::wstring& exeName, const std::wstring& title) {
    // FrameBoost 4.20: the file name only — the panel passed a full path and Minecraft got the default profile
    std::wstring exe = Lower(exeName);
    if (const size_t slash = exe.find_last_of(L"\\/"); slash != std::wstring::npos) exe = exe.substr(slash + 1);
    const std::wstring t = Lower(title);
    GameProfile p;

    // Minecraft (Java: javaw.exe with "Minecraft" in the title; Bedrock: Minecraft.Windows.exe).
    // Solid hotbar and hearts, and a crosshair drawn by inverting what is behind it: its pixels change
    // with every camera move, so established pixels are held through large changes. Blocky textures
    // match well, first-person turns dominate.
    if (Has(exe, L"minecraft") || (exe == L"javaw.exe" && Has(t, L"minecraft"))) {
        p.name = "Minecraft";
        p.hudFrames = 4;
        p.hudEstablished = 24;
        p.hudHoldDiff = 0.35f;
        p.hudHoldDecay = 3;
        return p;
    }
    // Roblox: see-through buttons and chat over a third-person orbit camera
    if (Has(exe, L"roblox")) {
        p.name = "Roblox";
        p.hudFrames = 5;
        p.hudEstablished = 32;
        p.hudHoldDiff = 0.25f;
        return p;
    }
    // Fortnite: animated HUD (it changes often, so it has to be still for longer before it is pinned),
    // third-person, fast flicks while building, many particles: prefer one clean frame to a double image
    if (Has(exe, L"fortnite")) {
        p.name = "Fortnite";
        p.hudFrames = 6;
        p.hudEstablished = 48;
        p.hudHoldDiff = 0.15f;
        p.hudHoldDecay = 6;
        p.singleCost = 1.0f;
        return p;
    }
    // Dead by Daylight: dark scenes with film grain — without a wider tolerance the grain stops the HUD
    // from ever being seen as still
    if (Has(exe, L"deadbydaylight")) {
        p.name = "Dead by Daylight";
        p.hudTolerance = 3.f / 255.f;
        p.hudFrames = 6;
        p.hudEstablished = 40;
        p.hudHoldDiff = 0.15f;
        p.singleCost = 1.15f;
        return p;
    }
    // Valorant / CS2: fixed crosshair and HUD, fast first-person flicks
    if (Has(exe, L"valorant") || exe == L"cs2.exe") {
        p.name = "Tactical shooter";
        p.hudFrames = 4;
        p.hudEstablished = 24;
        p.hudHoldDiff = 0.20f;
        p.singleCost = 1.15f;
        return p;
    }
    return p;
}
