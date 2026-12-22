// Сессия = захват одного окна игры + оверлей поверх него.
//
// Вся работа с GPU идёт в отдельном рендер-потоке: он создаёт устройство, окно-оверлей,
// захват и крутит цикл вывода. Главный поток только запускает/останавливает сессию
// и сообщает, видна ли сейчас игра.
#pragma once

#include "app/Settings.h"
#include "app/TargetWindow.h"
#include "render/StatsOverlay.h"

#include <atomic>
#include <filesystem>
#include <future>
#include <mutex>
#include <string>
#include <thread>

struct SessionConfig {
    TargetInfo target;
    CaptureMethod capture = CaptureMethod::DDA;
    bool clickThrough = true;
    bool showStats = true;
    bool csvLog = true;
    std::filesystem::path logDir;
    bool selfTest = false;  // режим самопроверки: метка в углу + проверка «зеркала»
    bool diagNoExclude = false;  // диагностика: не скрывать оверлей от захвата (будет «зеркало»)
    bool performanceGuard = true;
    bool forceRun = false;
    bool diagGpu = false;        // диагностика: когда видеокарта выполняет нашу работу (CSV gpu_done_ms)
    int gpuPriority = 2;         // приоритет процесса на видеокарте: kGpuPriority* (GpuDevice.h)
    int genMode = 2;             // kGenOff / kGenX2 / kGenX3 / kGenAuto (см. Settings.h)
    bool vrr = false;            // VRR: x2/x3 выводятся в точное время (Present без ожидания vblank)
    bool halfRate = false;       // Auto: every second refresh
    PictureSettings picture;     // sharpening, colours (all zero: no extra pass)
    bool lowLatency = false;     // низкая задержка: кадр игры сразу, дальше экстраполяция (экспериментально)
    int autoDepth = 0;           // Auto: 0 — очередь кадров подбирается сама, 1/2 — задана (--auto-depth, диагностика)
    std::string modeHotkey;      // каким хоткеем переключаются режимы (для панели)
    int overlayAlpha = 255;
    bool wgcSplit = false;
    bool secondGpu = false;
    bool saveSamples = false;    // FrameBoost 4.19: up to 8 frame triples, one every 15 s while moving
    bool diagDump = false;       // диагностика: сохранить один промежуточный кадр и его соседей в PNG
    bool useBlend = false;       // промежуточный кадр — смешиванием, а не по оптическому потоку (--interp blend)
};

class Session {
public:
    Session() = default;
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;
    ~Session() { Stop(); }

    // Запускает рендер-поток и ждёт, пока он всё создаст. При ошибке — текст в error.
    bool Start(const SessionConfig& cfg, std::string* error);
    void Stop();

    bool IsRunning() const { return running_; }  // false — поток завершился (например, потеряно устройство)
    void SetVisible(bool v) { visible_ = v; }
    void SetBypass(bool v) { bypass_ = v; }
    void SetBaseline(double fps) {
        std::lock_guard<std::mutex> lock(statsMutex_);
        stats_.baselineFps = fps;
    }      // FrameBoost: game is fast enough, show it directly    // игра в фокусе и не свёрнута
    void SetShowStats(bool v) { showStats_ = v; }
    void SetGenMode(int mode) { genMode_ = mode; }  // переключение режима на лету
    void SetVrr(bool on) { vrr_ = on; }
    void SetLowLatency(bool on) { lowLatency_ = on; }
    void SetHalfRate(bool on) { halfRate_ = on; }
    void SetPicture(const PictureSettings& p) { picture_ = p.Pack(); }
    void SetGpuPriority(int level);
    void SetForceRun(bool v) { forceRun_ = v; }  // FrameBoost 4.29  // приоритет на видеокарте — на лету
    // Загрузка видеокарты, % (меряет главный поток по счётчикам Windows): всего, игрой и нами
    void SetGpuLoad(double total, double game, double ours, bool gameOnOtherGpu);
    LUID AdapterLuid() const { return adapterLuid_; }  // видеокарта сессии (известна после Start)
    StatsSnapshot GetStats() const;

    // Самопроверка: попал ли оверлей в собственный захват. -1 — не проверяли, 0 — нет, 1 — да
    int MirrorCheckResult() const { return mirror_; }

private:
    void RenderThread(std::promise<std::string> initResult);

    SessionConfig cfg_;
    std::thread thread_;
    std::atomic<bool> stop_{false};
    std::atomic<bool> forceRun_{false};
    std::atomic<bool> running_{false};
    std::atomic<bool> visible_{true};
    std::atomic<bool> bypass_{false};
    std::atomic<bool> showStats_{true};
    std::atomic<int> mirror_{-1};
    std::atomic<int> genMode_{2};
    std::atomic<bool> vrr_{false};
    std::atomic<bool> lowLatency_{false};
    std::atomic<bool> halfRate_{false};
    std::atomic<uint32_t> picture_{0};
    std::atomic<int> gpuPriority_{2};
    LUID adapterLuid_{};

    mutable std::mutex statsMutex_;
    StatsSnapshot stats_;
};
