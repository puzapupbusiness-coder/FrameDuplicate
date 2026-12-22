#pragma once
// One sample per second. Capture FPS is measured even with the overlay hidden.
struct PerformanceGuard {
    bool economy = false;
    int busy = 0, healthy = 0, loss = 0, calm = 0, cooldown = 4;
    double reference = 0;
    static unsigned Scale(unsigned height, bool secondary, bool eco) {
        if (secondary || eco) return height > 1600 ? 4 : height > 800 ? 2 : 1;
        return height > 1600 ? 2 : 1;
    }
    int Update(double fps, double output, double gpu, double ours, double frameMs,
               bool visible) {
        if (fps < 3) { busy = healthy = loss = 0; return 0; }
        if (!visible) {
            reference = fps; // remeasure after a change of scene
            busy = healthy = loss = 0;
            if (fps <= 45 || gpu >= 90) economy = true;
            return 0;
        }
        const double cost = frameMs * output; // approximate ms of GPU work per second
        const bool fell = reference > 0 && fps < reference * .80;
        // FrameBoost 4.28: our own load is not a sign of stress — Auto at 240 Hz in 4K normally uses ~35%
        const bool stressed = fps <= 45 || gpu >= 92 || fell;
        if (!economy) {
            busy = stressed ? busy + 1 : 0;
            if (busy >= 2 || gpu >= 97 || fps <= 32) {
                economy = true;
                busy = healthy = loss = 0;
            }
            return 0;
        }
        healthy = fps >= 55 && gpu < 85 && !fell ? healthy + 1 : 0;
        if (healthy >= 10) { economy = false; healthy = loss = 0; return 0; }
        const bool ineffective = output < fps * 1.10 || (fell && (gpu >= 88 || cost >= 130 || ours >= 14));
        loss = ineffective ? loss + 1 : 0;
        calm = ineffective ? 0 : calm + 1;
        if (calm >= 30) cooldown = 4;
        if (loss < 3) return 0;
        loss = 0;
        const int seconds = cooldown;
        if (cooldown < 32) cooldown *= 2;
        return seconds;
    }
};
