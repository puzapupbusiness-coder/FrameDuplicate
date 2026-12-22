#include "app/Settings.h"

#include "common/Log.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>
#include <fstream>

const char* CaptureMethodName(CaptureMethod m) {
    return m == CaptureMethod::WGC ? "WGC" : "DDA";
}

const char* GenModeName(int mode) {
    switch (mode) {
        case kGenX2: return "x2";
        case kGenX3: return "x3";
        case kGenX4: return "x4";
        case kGenX6: return "x6";
        case kGenAuto: return "auto";
        default: return "off";
    }
}

int ParseGenMode(const char* name) {
    if (!strcmp(name, "x1") || !strcmp(name, "off")) return kGenOff;
    if (!strcmp(name, "x2")) return kGenX2;
    if (!strcmp(name, "x3")) return kGenX3;
    if (!strcmp(name, "x4")) return kGenX4;
    if (!strcmp(name, "x6")) return kGenX6;
    if (!strcmp(name, "auto")) return kGenAuto;
    return 0;
}

bool Settings::Load(const std::filesystem::path& file) {
    std::ifstream in(file);
    if (!in) return false;  // файла ещё нет — остаёмся на значениях по умолчанию
    try {
        const nlohmann::json j = nlohmann::json::parse(in);
        // FrameBoost 3: older files carry other defaults (x2, stats on, realtime GPU priority) — start fresh
        const int version = j.value("frameboostSettings", 0);
        if (version < 3) return false;
        capture = j.value("capture", std::string("dda")) == "wgc" ? CaptureMethod::WGC : CaptureMethod::DDA;
        clickThrough = j.value("clickThrough", clickThrough);
        showStats = j.value("showStats", showStats);
        csvLog = j.value("csvLog", csvLog);
        saveSamples = j.value("saveSamples", saveSamples);
        overlayAlpha = j.value("overlayAlpha", overlayAlpha);
        wgcSplit = j.value("wgcSplit", wgcSplit);
        secondGpu = j.value("secondGpu", secondGpu);
        forceCapture = j.value("forceCapture", std::string());
        // До 0.5.0 было только "genMode": "x1" | "x2" — "x1" означает «генерация выключена»
        const int mode = ParseGenMode(j.value("genMode", std::string("x2")).c_str());
        generation = j.value("generation", mode != kGenOff);
        genMode = mode >= kGenX2 ? mode : kGenX2;
        vrr = j.value("vrr", vrr);
        lowLatency = j.value("lowLatency", lowLatency);
        halfRate = j.value("halfRate", halfRate);
        auto percent = [&](const char* key) { return std::clamp(j.value(key, 0), 0, 100); };
        picture = {percent("sharpness"), percent("vibrance"), percent("contrast"), percent("shadows")};
        performanceGuard = j.value("performanceGuard", performanceGuard);
        forceRun = j.value("forceRun", forceRun);
        forceHighOnly = j.value("forceHighOnly", forceHighOnly);
        smartBypass = j.value("smartBypass", smartBypass);
        language = j.value("language", language);
        if (version < 4) showStats = true;  // FrameBoost 4.3: the FPS readout is on by default
        const std::string prio = j.value("gpuPriority", std::string("normal"));
        gpuPriority = prio == "normal" ? 0 : prio == "high" ? 1 : prio == "above" ? 3 : 2;
        if (version < 5) genMode = kGenX2;
        // FrameBoost 4.9: our few ms of GPU work go ahead of the game's frame. At normal priority they waited
        // behind a whole 60-80 ms game frame when the GPU was full, so generated frames came too late to help.
        if (version < 6) gpuPriority = 1;
        // FrameBoost 4.19: back to normal. With "high" our many small GPU jobs kept interrupting the game — CS2 at
        // 4K fell from 176 to 40 FPS while FrameBoost itself used under 20% of the GPU (the interruptions, not our
        // work, ate the game's time). "Protect game FPS" in advanced settings is on again by default.
        if (version < 7) gpuPriority = 0;
        return true;
    } catch (const std::exception& e) {
        Log::Warn("Failed to read settings.json: {}", e.what());
        return false;
    }
}

bool Settings::Save(const std::filesystem::path& file) const {
    nlohmann::json j;
    j["capture"] = capture == CaptureMethod::WGC ? "wgc" : "dda";
    j["clickThrough"] = clickThrough;
    j["showStats"] = showStats;
    j["csvLog"] = csvLog;
    j["saveSamples"] = saveSamples;
    if (overlayAlpha != 255) j["overlayAlpha"] = overlayAlpha;
    if (wgcSplit) j["wgcSplit"] = true;
    if (secondGpu) j["secondGpu"] = true;
    if (!forceCapture.empty()) j["forceCapture"] = forceCapture;
    j["generation"] = generation;
    j["genMode"] = GenModeName(genMode);
    j["vrr"] = vrr;
    j["lowLatency"] = lowLatency;
    j["halfRate"] = halfRate;
    j["sharpness"] = picture.sharpness;
    j["vibrance"] = picture.vibrance;
    j["contrast"] = picture.contrast;
    j["shadows"] = picture.shadows;
    j["performanceGuard"] = performanceGuard;
    j["forceRun"] = forceRun;
    if (forceHighOnly) j["forceHighOnly"] = true;
    j["smartBypass"] = smartBypass;
    j["language"] = language;
    j["frameboostSettings"] = 7;
    j["gpuPriority"] = gpuPriority == 0 ? "normal" : gpuPriority == 1 ? "high" : gpuPriority == 3 ? "above" : "realtime";

    std::ofstream out(file);
    if (!out) return false;
    out << j.dump(2) << '\n';
    return bool(out);
}
