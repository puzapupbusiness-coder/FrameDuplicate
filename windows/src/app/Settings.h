// Настройки программы, хранятся в settings.json рядом с exe.
// На этапе 6 сюда добавятся профили игр и хоткеи.
#pragma once

#include "render/PictureSettings.h"

#include <filesystem>
#include <string>

enum class CaptureMethod {
    DDA,  // DXGI Desktop Duplication: весь монитор, без жёлтой рамки (основной на Windows 10)
    WGC,  // Windows Graphics Capture: только окно игры (на Windows 10 с жёлтой рамкой)
};

const char* CaptureMethodName(CaptureMethod m);

// Режим вывода. «Генерация включена» — режим ≥ kGenX2.
enum GenModeValue : int {
    kGenOff = 1,   // вывод 1:1
    kGenX2 = 2,    // на каждый кадр игры — один промежуточный (T = 1/2)
    kGenX3 = 3,    // два промежуточных (T = 1/3, 2/3)
    kGenAuto = 4,  // кадр на каждое обновление монитора, положение между кадрами игры — дробное
    kGenX4 = 5,    // FrameBoost: three generated frames per real one
    kGenX6 = 6,    // FrameBoost: five generated frames per real one
};
// FrameBoost: output frames per game frame for a fixed multiplier (1 for off / Auto)
inline int GenFactor(int mode) { return mode == kGenX2 ? 2 : mode == kGenX3 ? 3 : mode == kGenX4 ? 4 : mode == kGenX6 ? 6 : 1; }
inline bool IsFixedMultiplier(int mode) { return GenFactor(mode) >= 2; }

const char* GenModeName(int mode);  // "off", "x2", "x3", "auto"
int ParseGenMode(const char* name);  // "x1"/"off" → kGenOff; неизвестное → 0

struct Settings {
    CaptureMethod capture = CaptureMethod::DDA;
    bool clickThrough = true;  // мышь проходит сквозь оверлей в игру
    bool showStats = true;     // статистика в углу экрана
    int overlayAlpha = 255;    // FrameBoost: test switch, not in the panel
    bool wgcSplit = false;
    bool secondGpu = false;    // FrameBoost 4.23: generate on the other GPU (settings.json "secondGpu")
    std::string forceCapture;  // FrameBoost 4.22 test switch: "dda" or "wgc" overrides the automatic choice      // FrameBoost 4.22: WGC copies on its own device (test switch)
    bool saveSamples = false;  // FrameBoost 4.19: save a few real/generated frame triples to logs (diagnosis)
    bool csvLog = false;       // писать CSV с временем каждого кадра
    bool generation = true;    // генерация кадров включена (Ctrl+Alt+G)
    int genMode = kGenX2;       // какой режим генерации включать: kGenX2 / kGenX3 / kGenAuto (Ctrl+Alt+M)
    bool vrr = false;          // VRR / G-Sync: выводить кадры в точное время, без ожидания vblank
    bool lowLatency = false;   // низкая задержка: кадр игры сразу, дальше экстраполяция (экспериментально)
    bool halfRate = false;     // Auto shows a picture on every second refresh: about half the GPU work
    PictureSettings picture;   // the picture page: sharpness, vibrance, contrast, shadows
    std::string language = "en";  // FrameBoost UI language code (ui/Strings.h)
    bool performanceGuard = true;
    bool forceRun = false;
    bool forceHighOnly = false;  // FrameBoost 4.31 test switch: busy-GPU mode uses high, not realtime  // FrameBoost 4.29: advanced switch — never pause/economy because the GPU is busy
    bool smartBypass = true;  // FrameBoost: step aside when the game is already fast enough
    int gpuPriority = 0;       // наш приоритет на видеокарте: 0 normal, 1 high, 2 realtime (GpuDevice.h)

    // Режим для сессии с учётом выключателя: kGenOff, если генерация выключена
    int EffectiveMode() const { return generation ? genMode : kGenOff; }

    bool Load(const std::filesystem::path& file);
    bool Save(const std::filesystem::path& file) const;
};
