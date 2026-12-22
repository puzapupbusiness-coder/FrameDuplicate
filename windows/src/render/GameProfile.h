// FrameBoost: tuning per game, picked from the game's exe name when generation starts.
// Every game uses the same pipeline; a profile only moves a few thresholds.
#pragma once
#include <string>

struct GameProfile {
    const char* name = "Default";
    // Static elements (HUD, crosshair, hotbar, minimap)
    float hudTolerance = 1.5f / 255.f;  // a pixel counts as "unchanged" below this colour step
    unsigned hudFrames = 6;             // unchanged pairs in a row before a pixel is treated as static
    unsigned hudEstablished = 40;       // score after which a static pixel is "established"
    float hudHoldDiff = 0.20f;          // an established pixel stays static through changes up to this size
                                        // (a see-through HUD over a turning camera), slowly losing its score
    unsigned hudHoldDecay = 4;          // score lost per held change: ~(cap - frames) / decay pairs of hold
    unsigned hudCap = 96;               // highest score: bounds how long a changed element can stay pinned
    // Edges that stay in place while the camera moves (crosshair, panel outlines)
    float edgeRate = 0.15f;             // how fast the edge history follows
    float pinEdge = 0.6f;               // history from which the pixel and its neighbourhood are pinned
    // Interpolation
    float singleCost = 1.3f;            // no good match above this: show one frame instead of a double image
};

// exeName: lower or mixed case, e.g. L"javaw.exe"; title helps tell Minecraft from other Java apps
GameProfile PickGameProfile(const std::wstring& exeName, const std::wstring& title);
