// The values of the panel's picture page.
#pragma once
#include <algorithm>
#include <cstdint>

// Percent, 0..100. All zero: the pass is skipped and the picture stays as it is.
struct PictureSettings {
    int sharpness = 0, vibrance = 0, contrast = 0, shadows = 0;

    bool On() const { return sharpness > 0 || vibrance > 0 || contrast > 0 || shadows > 0; }
    bool operator==(const PictureSettings&) const = default;

    // One number, so the render thread always reads four values that belong together
    uint32_t Pack() const {
        auto p = [](int v) { return uint32_t(std::clamp(v, 0, 100)); };
        return p(sharpness) | p(vibrance) << 8 | p(contrast) << 16 | p(shadows) << 24;
    }
    static PictureSettings Unpack(uint32_t v) {
        return {int(v & 255), int(v >> 8 & 255), int(v >> 16 & 255), int(v >> 24)};
    }
};
