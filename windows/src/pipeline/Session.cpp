#include "pipeline/Session.h"

#include "capture/DdaCapture.h"
#include "capture/DuplicateFilter.h"
#include "capture/FrameRing.h"
#include "capture/WgcCapture.h"
#include "common/CsvLog.h"
#include "render/GameProfile.h"
#include "pipeline/PerformanceGuard.h"
#include "common/Log.h"
#include "render/FrameDump.h"
#include "render/GpuDevice.h"
#include "render/GpuProfiler.h"
#include "render/Enhancer.h"
#include "render/Interpolator.h"
#include "render/OpticalFlow.h"
#include "render/Overlay.h"

#include <dwmapi.h>
#include <objbase.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <format>
#include <memory>
#include <utility>
#include <vector>

namespace {

// Если игра не присылает новых кадров (пауза, статичное меню), всё равно обновляем оверлей
// раз в столько мс — чтобы жила панель статистики и вовремя прятался оверлей
constexpr double kIdleRepeatMs = 100.0;

// x2/x3 включаются, только если между кадрами игры помещаются все промежуточные: интервал игры не короче
// (N − kGenRoomMargin) периодов монитора. Игра 50 FPS на 75 Гц при x2 дала бы 100 кадров/с — больше,
// чем монитор покажет. Если x3 не помещается, а x2 — да, выводим x2. Режим Auto ограничения не имеет.
constexpr double kGenRoomMargin = 0.2;
// Интервал между кадрами игры длиннее этого — пауза, загрузка или подвисание игры:
// интерполировать между такими кадрами бессмысленно, шкала времени кадров начинается заново
constexpr double kGenMaxIntervalMs = 150.0;  // FrameBoost: low-FPS games with hitches still get generation
// Запас вывода: сколько периодов монитора приходится на один выводимый кадр. Меньше этого (1.1, а не 1.25:
// при игре ровно 30 FPS x2 даёт 1.25 периода на кадр — запас есть, а граница резала кадры через раз) —
// вывод почти на каждом vblank, и лишний кадр в очереди сам уже не рассосётся (см. queueBusy).
constexpr double kMinSlackPeriods = 1.1;
// Пропускать кадр ради очереди — не чаще, чем раз в столько мс. Настоящий затор рассасывается одним
// пропуском; а если Windows просто постоянно показывает кадры на vblank позже (фоновая нагрузка),
// очередь выглядит занятой всегда, и без ограничения пропадало до 38 кадров в секунду.
constexpr double kMinSkipIntervalMs = 500.0;
// В обычной (не самопроверочной) сессии — строка со сводкой в лог раз в столько секунд
constexpr int kLogSummaryEverySec = 10;

// Auto: показываем момент игры «сейчас − задержка». Задержка = интервал игры + насколько кадр игры
// приходит к нам позже своей метки + этот запас: тогда к каждому обновлению экрана оба соседних кадра
// игры уже у нас, и интерполяция идёт без остановок.
constexpr double kAutoMarginMs = 2.0;
// Auto: Present — за autoLeadMs до следующего обновления монитора, а не сразу после прошлого: кадр
// успевает на это обновление, а задержка на ~полпериода меньше. Опоздал кадр (видно по статистике DXGI) —
// запас сразу +1.5 мс, и ниже «опоздавшего» значения + 0.5 мс он больше не опускается (этот порог
// забывается на 0.25 мс за 10 с без опозданий); секунда без опозданий — запас −0.5 мс до порога.
// Так опоздания не повторяются каждые несколько секунд, а запас подстраивается под нагрузку игры.
constexpr double kAutoStartLeadMs = 6.0;
constexpr double kAutoMinLeadMs = 4.0;
// Auto: если кадры опаздывают даже при Present сразу после обновления (игра держит видеокарту на 100%,
// наша работа ждёт её — Cyberpunk 2077 с трассировкой лучей: половина кадров показывалась на обновление
// позже, Auto выдавал ~50 кадров вместо 75), в очереди разрешается один кадр: срок на наш кадр —
// период + autoLeadMs вместо autoLeadMs, задержка на период больше. Запас и тут подстраивается сам.
// Через kAutoDepthRetryMs без опозданий пробуем снова без очереди; если опоздания вернулись сразу,
// следующая попытка — вдвое позже.
constexpr double kAutoDepthRetryMs = 20000.0;
// Низкая задержка (экспериментально). Интерполяция «между двумя кадрами» всегда придерживает кадр игры:
// x2 — на полинтервала (игра 30 FPS — +16.7 мс). Вместо этого кадр игры показывается сразу, а следующие —
// экстраполяцией вперёд по движению последней пары (T > 1); Auto показывает момент на полинтервала позже.
// Цена — артефакты: ошибки потока при экстраполяции растут вместе с T (стенд: 17 дБ при T = 1.5 против
// 28 дБ интерполяции), а на остановке камеры кадр «проскакивает» вперёд. Дальше kMaxExtrapolation
// интервала вперёд не заглядываем.
constexpr float kMaxExtrapolation = 0.67f;
// Auto: T ближе к 0 или 1, чем это, — показываем сам кадр игры (интерполяция ничего не добавит)
constexpr float kAutoSnapT = 0.02f;
// Сколько кадров игры держит рендер-поток. Auto в момент прихода нового кадра ещё показывает
// промежуток между двумя предыдущими — нужны три. x2/x3 обходятся двумя последними.
constexpr size_t kHeldFrames = 3;

// Шкала времени кадров игры: период — по последним kClockHistory кадрам, фаза — с поправкой kClockPhaseGain
constexpr size_t kClockHistory = 24;
constexpr double kClockPhaseGain = 0.1;
constexpr double kClockMaxError = 0.6;  // ошибка больше этой доли периода (и больше периода монитора) — выброс

// VRR: работает ли он, видно по самому монитору — обновления экрана (vblank по статистике DXGI) идут
// не строго через период, а когда приходят наши кадры. Обновление длиннее периода больше чем на эту
// долю — «переменное»; таких больше kVrrActiveShare — VRR работает.
constexpr double kVrrVariableFraction = 0.1;
constexpr double kVrrActiveShare = 0.3;

enum class PresentKind { Real, Generated, Repeat };

const char* KindName(PresentKind k) {
    switch (k) {
        case PresentKind::Real: return "real";
        case PresentKind::Generated: return "gen";
        default: return "repeat";
    }
}

// FrameBoost 4.19: refresh period of THIS monitor. DWM's composition timing is one clock for the whole desktop —
// with a 60 Hz second screen it reported 60 Hz for a 480 Hz monitor (dual mode), and output was locked to ~49 FPS.
// Order: the monitor's display path (exact rational rate), its current display mode, DWM last.
double QueryRefreshPeriodMs(HMONITOR monitor) {
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    const bool haveMi = GetMonitorInfoW(monitor, &mi) != FALSE;
    if (haveMi) {
        UINT32 numPaths = 0, numModes = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &numPaths, &numModes) == ERROR_SUCCESS) {
            std::vector<DISPLAYCONFIG_PATH_INFO> paths(numPaths);
            std::vector<DISPLAYCONFIG_MODE_INFO> modes(numModes);
            if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &numPaths, paths.data(), &numModes, modes.data(), nullptr) ==
                ERROR_SUCCESS) {
                for (UINT32 i = 0; i < numPaths; ++i) {
                    DISPLAYCONFIG_SOURCE_DEVICE_NAME src{};
                    src.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
                    src.header.size = sizeof(src);
                    src.header.adapterId = paths[i].sourceInfo.adapterId;
                    src.header.id = paths[i].sourceInfo.id;
                    if (DisplayConfigGetDeviceInfo(&src.header) != ERROR_SUCCESS || wcscmp(src.viewGdiDeviceName, mi.szDevice) != 0)
                        continue;
                    const DISPLAYCONFIG_RATIONAL r = paths[i].targetInfo.refreshRate;
                    if (r.Numerator > 0 && r.Denominator > 0) {
                        const double hz = double(r.Numerator) / double(r.Denominator);
                        if (hz > 20.0 && hz < 1000.0) return 1000.0 / hz;
                    }
                }
            }
        }
        DEVMODEW dm{};
        dm.dmSize = sizeof(dm);
        if (EnumDisplaySettingsW(mi.szDevice, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1)
            return 1000.0 / dm.dmDisplayFrequency;
    }
    DWM_TIMING_INFO ti{};
    ti.cbSize = sizeof(ti);
    if (SUCCEEDED(DwmGetCompositionTimingInfo(nullptr, &ti)) && ti.qpcRefreshPeriod > 0)
        return QpcToMs(int64_t(ti.qpcRefreshPeriod));
    return 1000.0 / 60.0;
}

// Как монитор подключён к видеокарте (HDMI, DisplayPort…) — по пути отображения Windows
DISPLAYCONFIG_VIDEO_OUTPUT_TECHNOLOGY MonitorConnection(HMONITOR monitor) {
    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (!GetMonitorInfoW(monitor, &mi)) return DISPLAYCONFIG_OUTPUT_TECHNOLOGY_OTHER;
    UINT32 numPaths = 0, numModes = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &numPaths, &numModes) != ERROR_SUCCESS)
        return DISPLAYCONFIG_OUTPUT_TECHNOLOGY_OTHER;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(numPaths);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(numModes);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &numPaths, paths.data(), &numModes, modes.data(), nullptr) !=
        ERROR_SUCCESS)
        return DISPLAYCONFIG_OUTPUT_TECHNOLOGY_OTHER;
    for (UINT32 i = 0; i < numPaths; ++i) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME src{};
        src.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        src.header.size = sizeof(src);
        src.header.adapterId = paths[i].sourceInfo.adapterId;
        src.header.id = paths[i].sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&src.header) == ERROR_SUCCESS && wcscmp(src.viewGdiDeviceName, mi.szDevice) == 0)
            return paths[i].targetInfo.outputTechnology;
    }
    return DISPLAYCONFIG_OUTPUT_TECHNOLOGY_OTHER;
}

// Почему VRR не может заработать в принципе (пусто — причин не видно)
std::string VrrHint(HMONITOR monitor, UINT gpuVendorId) {
    const auto conn = MonitorConnection(monitor);
    constexpr UINT kNvidia = 0x10DE;
    if (conn == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_HD15) return "The monitor is on VGA: no VRR over VGA.";
    // FreeSync по HDMI — технология AMD; видеокарты NVIDIA умеют VRR по HDMI только в стандарте HDMI 2.1
    if (conn == DISPLAYCONFIG_OUTPUT_TECHNOLOGY_HDMI && gpuVendorId == kNvidia)
        return "Monitor on HDMI + NVIDIA GPU: FreeSync over HDMI is not supported (only HDMI 2.1 VRR or DisplayPort).";
    if (gpuVendorId == kNvidia)
        return "Check NVIDIA Control Panel: Set up G-SYNC - enable for windowed and full screen mode.";
    return "Check that FreeSync / VRR is enabled for this monitor in the GPU driver.";
}

// Ровная шкала времени кадров игры.
// Метка DWM (captureQpc) привязана к vblank: у игры 28 FPS на 75 Гц интервалы скачут 26.7 / 40 мс вместо
// ровных 35.7. Показывать кадры «по меткам» — значит повторить эти рывки. Поэтому время кадра оцениваем,
// как фазовая автоподстройка частоты: период — по размаху последних kClockHistory кадров, время кадра —
// прошлое время + период с небольшой поправкой к метке.
// Потерянный кадр (DWM показывает не больше кадра игры за обновление экрана) учитывается как два шага
// шкалы, но только когда интервал явно длиннее среднего: метки, привязанные к vblank, «подходят» и под
// период, равный периоду монитора, с потерями через раз — так 37.5 FPS на 75 Гц выглядели как 75 FPS.
// Средний интервал между полученными кадрами на период монитора не «защёлкивается».
// Пауза игры начинает шкалу заново; подвисание или смена темпа — тоже, но с прежним периодом, пока
// новый не уточнится (иначе Auto на несколько кадров останавливал бы интерполяцию).
class FrameClock {
public:
    explicit FrameClock(double refreshQpc) : refresh_(refreshQpc) {}

    // Время кадра на ровной шкале (QPC)
    int64_t OnFrame(int64_t captureQpc, int64_t maxGapQpc) {
        const double q = double(captureQpc);
        const double dt = q - lastRaw_;
        lastRaw_ = q;
        if (started_ && (dt <= 0.0 || dt > double(maxGapQpc))) return Restart(q, false);  // пауза
        if (!started_) return Restart(q, false);
        raw_.push_back(dt);
        if (raw_.size() > kClockHistory) raw_.pop_front();

        const double p = Period();
        if (p <= 0.0) {  // второй кадр после старта
            ++k_;
            s_ = q;
            Push(q);
            return captureQpc;
        }
        // Потерянные кадры. При игре быстрее 2/3 частоты монитора интервалы и так скачут на целый период
        // монитора (13.3 / 26.7 мс при 50 FPS на 75 Гц) — там потери не угадываем.
        double steps = 1.0;
        const double rx = MeanInterval();
        if (raw_.size() >= 6 && rx > 1.5 * refresh_) {
            if (dt > 2.6 * rx)
                steps = 3.0;
            else if (dt > 1.75 * rx)
                steps = 2.0;
        }
        const double pred = s_ + steps * p;
        const double err = q - pred;
        // Метки привязаны к vblank, поэтому ошибка до периода монитора — нормальна (60 FPS на 75 Гц)
        if (std::abs(err) > std::max(kClockMaxError * p, refresh_)) {
            // Единичный выброс (сбой метки) — держим ровный ход;
            // второй подряд — подвисание или новый темп игры, начинаем шкалу заново.
            // В период выброс входит: без длинных интервалов период занижался (60 FPS на 75 Гц — это
            // 13.3 мс ×3 и 26.7 мс ×1; без 26.7 выходило 13.3, то есть «75 FPS»)
            if (++outliers_ >= 2) return Restart(q, true);
            k_ += int64_t(steps);
            s_ = pred;
            Push(q);
            return int64_t(std::llround(s_));
        }
        outliers_ = 0;
        k_ += int64_t(steps);
        if (steps > 1.0) skips_ += int(steps) - 1;
        s_ = pred + err * kClockPhaseGain;
        Push(q);
        return int64_t(std::llround(s_));
    }

    // Период кадров игры, мс (0 — ещё неизвестен)
    double PeriodMs() const {
        const double p = Period();
        return p > 0.0 && (points_.size() >= 3 || prior_ > 0.0) ? QpcToMs(int64_t(p)) : 0.0;
    }
    // Для диагностики: сколько раз шкала начиналась заново и сколько потерянных кадров учтено
    int TakeRestarts() { return std::exchange(restarts_, 0); }
    int TakeSkips() { return std::exchange(skips_, 0); }

private:
    double Period() const {
        if (points_.size() < 4 && prior_ > 0.0) return prior_;
        if (points_.size() < 2) return 0.0;
        const Point& a = points_.front();
        const Point& b = points_.back();
        return b.k > a.k ? (b.q - a.q) / double(b.k - a.k) : 0.0;
    }
    double MeanInterval() const {
        double sum = 0.0;
        for (double v : raw_) sum += v;
        return raw_.empty() ? 0.0 : sum / double(raw_.size());
    }
    int64_t Restart(double q, bool keepPeriod) {
        // Прежний период — только если он сам успел уточниться (иначе при новом темпе игры шкала
        // начиналась бы заново раз за разом со старым периодом)
        prior_ = keepPeriod && points_.size() >= 4 ? Period() : 0.0;
        points_.clear();
        raw_.clear();
        started_ = true;
        outliers_ = 0;
        k_ = 0;
        s_ = q;
        ++restarts_;
        Push(q);
        return int64_t(q);
    }
    void Push(double q) {
        points_.push_back({k_, q});
        if (points_.size() > kClockHistory) points_.pop_front();
    }

    struct Point {
        int64_t k;  // номер кадра на шкале (с учётом потерянных)
        double q;   // метка DWM
    };
    double refresh_;  // период монитора, тики QPC
    std::deque<Point> points_;
    std::deque<double> raw_;  // настоящие интервалы между метками
    double prior_ = 0.0;      // прежний период после перезапуска шкалы
    bool started_ = false;
    int outliers_ = 0;
    int restarts_ = 0, skips_ = 0;
    int64_t k_ = 0;
    double s_ = 0, lastRaw_ = 0;
};

// Кадр игры, который рендер-поток держит у себя (слот кольца закреплён до Release)
struct HeldFrame {
    int slot = -1;
    FrameMeta meta;
    int64_t time = 0;  // время кадра на ровной шкале (FrameClock), QPC
};

// Что вывести в этот раз
struct OutputPlan {
    PresentKind kind = PresentKind::Repeat;
    size_t a = 0, b = 0;     // индексы в истории кадров: промежуточный — между a и b; кадр игры — b
    float t = 1.0f;          // положение промежуточного кадра между a и b
    int64_t contentQpc = 0;  // какой момент игры показывает кадр (на ровной шкале)
    int step = 0;            // x2/x3: номер кадра в паре (1 — первый промежуточный, N — сам кадр игры)
    bool idle = false;       // повтор без новых кадров игры (пауза) — не учитывается в задержке и плавности
};

// Один вызов Present, для которого ждём, когда он реально появится на экране
struct PendingPresent {
    UINT presentId = 0;      // номер Present (GetLastPresentCount)
    int64_t presentQpc = 0;  // когда вызвали Present
    PresentKind kind = PresentKind::Real;
    float t = 1.0f;          // для промежуточного кадра — положение между кадрами игры
    FrameMeta frame;         // новейший кадр игры, участвовавший в выводе
    bool newFrame = false;   // кадр игры показан впервые
    bool idle = false;       // повтор во время паузы игры
    bool tear = false;       // Present без ожидания vblank (VRR)
    int64_t contentQpc = 0;  // какой момент игры на этом кадре
    int64_t displayQpc = 0;  // когда появился на экране (из статистики DXGI), 0 — пока неизвестно
    int64_t gpuDoneQpc = 0;  // когда видеокарта закончила нашу работу над кадром (только с --diag-gpu)
};

// Накопитель за одну секунду — из него раз в секунду получаются цифры для оверлея
struct StatsWindow {
    int64_t start = 0;
    uint64_t publishedAtStart = 0;
    uint64_t duplicatesAtStart = 0;
    int presents = 0;
    int confirmed = 0, confirmedGenerated = 0, repeats = 0;
    int generated = 0;   // промежуточных кадров
    int superseded = 0;  // кадров пары (x2/x3), которые не успели показать: пришёл следующий кадр игры
    int skippedGen = 0;  // промежуточных, пропущенных, чтобы не копилась очередь вывода
    int dropped = 0;     // кадров игры, не выведенных по той же причине (режим 1:1, игра ≥ 60 FPS)
    int autoHolds = 0;   // Auto: обновлений экрана, когда следующий кадр игры ещё не пришёл
    int autoSkipped = 0;  // Auto: обновлений экрана без нашего кадра (swap chain был занят)
    // Задержка: опоздание кадров игры к нам (по ровной шкале) и, по выведенным кадрам,
    // момент игры → Present → экран
    double sumLag = 0;
    int lagSamples = 0;
    double sumUntilPresent = 0, sumDisplay = 0;
    int latSamples = 0;
    int measuredSamples = 0;
    // Плавность: соседние показанные кадры
    double sumPacing = 0;
    int pacingSamples = 0;
    // VRR: обновления монитора — сколько всего и сколько «переменных» (длиннее периода)
    int refreshSamples = 0, refreshVariable = 0;
    double sumGpuFrame = 0, sumGpuUi = 0;  // GPU-таймстемпы: наша работа над кадром и панель статистики
    int gpuProfSamples = 0;
    double sumGpuGen = 0;  // то же только для промежуточных кадров (пирамида + поток + интерполяция)
    int gpuGenSamples = 0;
    // Диагностика: где рендер-поток теряет время
    int waitTimeouts = 0;
    double maxWaitMs = 0, maxPresentMs = 0;
    double sumGpu = 0;  // --diag-gpu: Present → видеокарта закончила нашу работу
    int gpuSamples = 0;
};

// Самопроверка: попал ли пурпурный маркер оверлея (угол 16x16) в захваченный кадр
int CheckMirror(GpuDevice& gpu, ID3D11Texture2D* frame) {
    D3D11_TEXTURE2D_DESC d{};
    d.Width = 1;
    d.Height = 1;
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    d.SampleDesc.Count = 1;
    d.Usage = D3D11_USAGE_STAGING;
    d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(gpu.device->CreateTexture2D(&d, nullptr, &staging))) return -1;

    const D3D11_BOX box{8, 8, 0, 9, 9, 1};
    gpu.context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, frame, 0, &box);
    gpu.context->Flush();
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(gpu.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return -1;
    const auto* bgra = static_cast<const uint8_t*>(mapped.pData);
    const bool magenta = bgra[0] > 200 && bgra[1] < 60 && bgra[2] > 200;
    gpu.context->Unmap(staging.Get(), 0);
    return magenta ? 1 : 0;
}

std::string TimestampForFile() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    return std::format("{:04}{:02}{:02}_{:02}{:02}{:02}", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
                       st.wSecond);
}

}  // namespace

bool Session::Start(const SessionConfig& cfg, std::string* error) {
    Stop();
    cfg_ = cfg;
    bypass_ = !cfg.selfTest;
    stop_ = false;
    visible_ = true;
    showStats_ = cfg.showStats;
    genMode_ = cfg.genMode;
    vrr_ = cfg.vrr;
    lowLatency_ = cfg.lowLatency;
    halfRate_ = cfg.halfRate;
    picture_ = cfg.picture.Pack();
    mirror_ = -1;

    std::promise<std::string> promise;
    std::future<std::string> result = promise.get_future();
    thread_ = std::thread(&Session::RenderThread, this, std::move(promise));

    const std::string err = result.get();  // ждём, пока рендер-поток всё создаст
    if (!err.empty()) {
        thread_.join();
        if (error) *error = err;
        return false;
    }
    return true;
}

void Session::Stop() {
    stop_ = true;
    if (thread_.joinable()) thread_.join();
}

void Session::SetGpuPriority(int level) {
    gpuPriority_ = SetProcessGpuPriority(level);
}

void Session::SetGpuLoad(double total, double game, double ours, bool gameOnOtherGpu) {
    std::lock_guard lock(statsMutex_);
    stats_.gpuTotalPct = total;
    stats_.gpuGamePct = game;
    stats_.gpuOursPct = ours;
    stats_.gameOnOtherGpu = gameOnOtherGpu;
}

StatsSnapshot Session::GetStats() const {
    std::lock_guard lock(statsMutex_);
    return stats_;
}

void Session::RenderThread(std::promise<std::string> initResult) {
    SetThreadDescription(GetCurrentThread(), L"ElmujaFGen: render");
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    const HRESULT coHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);  // нужно для WinRT (WGC) и WIC

    const SessionConfig& cfg = cfg_;
    // Порядок объявления важен: уничтожаются в обратном порядке, захват — первым
    GpuDevice gpu;         // устройство рендера: только этот поток
    GpuDevice captureGpu;  // устройство захвата: только поток захвата (см. GpuDevice.h)
    FrameRing ring;
    DuplicateFilter dedup;  // на устройстве захвата
    Overlay overlay;
    StatsOverlay statsUi;
    Interpolator interp;
    Enhancer enhancer;
    OpticalFlow flow;
    bool flowOk = false;
    MEMORYSTATUSEX memory{sizeof(MEMORYSTATUSEX)};
    const bool tightMemory = GlobalMemoryStatusEx(&memory) && (memory.ullAvailPhys < (4096ull<<20) || memory.ullAvailPageFile < (4096ull<<20));
    forceRun_ = cfg.forceRun;
    const bool lean = !cfg.forceRun && cfg.performanceGuard && cfg.capture == CaptureMethod::WGC &&
        !cfg.wgcSplit && !cfg.selfTest && cfg.target.Height() >= 1440 &&
        !(cfg.target.Width() % 2) && !(cfg.target.Height() % 2) &&
        tightMemory && std::wcsstr(GetCommandLineW(), L"--lean");  // FrameBoost 4.33: never by itself — it lowered the game's resolution (heavy Java games left < 4 GB free RAM)  // FrameBoost 4.28: only when memory is short (1080p capture blurred every 4K game)
    const UINT divisor = lean ? 2 : 1;
    GpuProfiler profiler;
    CsvLog csv, gpuCsv;
    std::unique_ptr<ICapture> capture;

    // ---------------- Инициализация ----------------
    const std::string initError = [&]() -> std::string {
        // FrameBoost 4.7: with WGC, capture and render share one device. With two devices every frame crossed
        // between GPU contexts (keyed mutex), and under heavy game load that wait cost frames and caused drops.
        // FrameBoost 4.22: back to a separate capture device for WGC, but a frame is handed over only once its
        // copy has finished on the GPU (see WgcCapture). The copy of a game frame can wait for the game's own GPU
        // work; on one shared device that wait blocked ALL our work (40-180 ms per frame in a heavy game).
        const bool oneDevice = cfg.capture == CaptureMethod::WGC && !cfg.wgcSplit;
        if (cfg.capture == CaptureMethod::WGC) Log::Info("WGC: {} device", oneDevice ? "shared" : "separate capture");
        // Second GPU works only with WGC (Desktop Duplication must run on the monitor's GPU)
        const bool second = cfg.secondGpu && cfg.capture == CaptureMethod::WGC;
        if (!gpu.CreateForMonitor(cfg.target.monitor, oneDevice || second, second)) return "Failed to create the D3D11 device.";
        if (oneDevice)
            captureGpu.ShareFrom(gpu);
        else if (!captureGpu.CreateOnSameAdapter(gpu, true))  // DDA: own capture thread and device
            return "Failed to create the D3D11 capture device.";
        {
            std::lock_guard<std::mutex> lock(statsMutex_);
            stats_.gpuName = ToUtf8(gpu.adapterName);
        }
        gpuPriority_ = SetProcessGpuPriority(cfg.gpuPriority);  // см. GpuDevice.h
        if (cfg.forceRun) {
            auto boost = [](GpuDevice& d, int level) {
                ComPtr<IDXGIDevice> dx;
                if (SUCCEEDED(d.device.As(&dx))) {
                    const HRESULT result = dx->SetGPUThreadPriority(level);
                    Log::Info("Device scheduling priority {} applied: {}", level, SUCCEEDED(result));
                }
            };
            boost(gpu, 5);
            if (!oneDevice) boost(captureGpu, 6);
        }
        const UINT w = UINT(cfg.target.Width())/divisor, h = UINT(cfg.target.Height())/divisor;
        if (!ring.Init(gpu.device.Get(), captureGpu.device.Get(), w, h, DXGI_FORMAT_B8G8R8A8_UNORM))
            return "Failed to create frame textures.";
        ring.SetAsyncCapture(cfg.capture == CaptureMethod::WGC && cfg.wgcSplit);
        if (!dedup.Init(captureGpu.device.Get(), captureGpu.context.Get(), w, h))
            return "Failed to create the duplicate-frame filter.";
        if (!interp.Init(gpu.device.Get())) return "Failed to create the frame generation shaders.";
        enhancer.Init(gpu.device.Get());  // on failure: the picture without the picture-page changes
        // Оптический поток не обязателен: если не создался — промежуточный кадр будет смешиванием
        // FrameBoost 4.14: above 1600 lines (4K) the analysis runs at half size; only the final warp is full size
        // FrameBoost 4.23: on a second (integrated) GPU the analysis runs smaller: 1/4 at 4K, 1/2 at 1440p/1080p
        // FrameBoost 4.30: "run even when the GPU is busy" also means the light analysis (1/4 at 4K): shorter jobs
        // slip into the gaps the game leaves on the GPU
        const UINT internalScale = PerformanceGuard::Scale(h, gpu.onSecondGpu, lean || cfg.forceRun);
        flowOk = !cfg.useBlend && flow.Init(gpu.device.Get(), w, h, internalScale, lean || cfg.forceRun);
        if (flowOk) interp.SetScale(internalScale, flow.InternalWidth(), flow.InternalHeight());
        {   // FrameBoost: tuning for the selected game
            const GameProfile prof = PickGameProfile(cfg.target.exeName, cfg.target.title);
            interp.SetProfile(prof);
            if (flowOk) {
                flow.SetProfile(gpu.context.Get(), prof);
                flow.ResetHudMask(gpu.context.Get());
            }
            Log::Info("Game profile: {}", prof.name);
        }
        if (!cfg.useBlend && !flowOk) Log::Warn("Optical flow unavailable — falling back to blending");
        profiler.Init(gpu.device.Get(), gpu.context.Get());  // без профайлера тоже работаем

        OverlayOptions oo;
        oo.divisor = divisor;
        oo.screenRect = cfg.target.captureRect;
        oo.clickThrough = cfg.clickThrough;
        oo.excludeFromCapture = !cfg.diagNoExclude && cfg.capture != CaptureMethod::WGC;
        oo.alpha = cfg.overlayAlpha;  // FrameBoost: always (DDA fallback needs it, WGC ignores it)  // WGC и так не видит оверлей
        if (!overlay.Create(gpu, oo)) return "Failed to create the overlay window.";

        if (!statsUi.Init(gpu.device.Get(), gpu.context.Get())) Log::Warn("On-screen stats are unavailable");

        if (cfg.capture == CaptureMethod::WGC)
            capture = std::make_unique<WgcCapture>();
        else
            capture = std::make_unique<DdaCapture>();
        if (!capture->Start(captureGpu, cfg.target, ring, dedup)) {
            // FrameBoost: WGC can be unavailable (old Windows, protected window) — fall back to DDA
            if (cfg.capture != CaptureMethod::WGC) return std::format("Failed to start {} capture.", capture->Name());
            if (lean) return "WGC unavailable. Restart with --native-output for Desktop Duplication.";
            Log::Warn("WGC failed — falling back to Desktop Duplication");
            capture = std::make_unique<DdaCapture>();
            if (!cfg.diagNoExclude && !overlay.ExcludeFromCapture()) return "Failed to hide the overlay from capture.";
            if (oneDevice) {  // DDA runs the duplicate filter on its own thread: give it its own device again
                if (!captureGpu.CreateOnSameAdapter(gpu, true)) return "Failed to create the D3D11 capture device.";
                if (!ring.Init(gpu.device.Get(), captureGpu.device.Get(), w, h, DXGI_FORMAT_B8G8R8A8_UNORM))
                    return "Failed to create frame textures.";
                if (!dedup.Init(captureGpu.device.Get(), captureGpu.context.Get(), w, h))
                    return "Failed to create the duplicate-frame filter.";
            }
            if (!capture->Start(captureGpu, cfg.target, ring, dedup)) return "Failed to start capture.";
        }

        if (cfg.csvLog) {
            const std::string stamp = TimestampForFile();
            const auto file = cfg.logDir / std::format("capture_{}.csv", stamp);
            if (csv.Open(file, "present_id,present_ms,kind,t,frame_id,new_frame,capture_ms,arrival_ms,display_ms,"
                               "added_latency_ms,gpu_done_ms,content_ms"))
                Log::Info("CSV log: {}", ToUtf8(file.wstring()));
            else
                Log::Warn("Failed to open CSV log {}", ToUtf8(file.wstring()));
            // Бенчмарк: время GPU по стадиям для каждого выведенного кадра
            gpuCsv.Open(cfg.logDir / std::format("gpu_{}.csv", stamp), "present_id,kind,pyramid_ms,flow_ms,frame_ms,ui_ms,total_ms");
        }
        return {};
    }();

    if (!initError.empty()) {
        capture.reset();
        if (SUCCEEDED(coHr)) CoUninitialize();
        initResult.set_value(initError + " See logs/elmujafgen.log for details.");
        return;
    }

    const double periodMs = QueryRefreshPeriodMs(cfg.target.monitor);
    const int64_t periodQpc = MsToQpc(periodMs);
    const int64_t sessionStart = QpcNow();

    {
        std::lock_guard lock(statsMutex_);
        stats_ = {};
        stats_.target = ToUtf8(cfg.target.exeName);
        stats_.capture = capture->Name();
        stats_.width = overlay.Width();
        stats_.height = overlay.Height();
        stats_.refreshHz = 1000.0 / periodMs;
        stats_.clickThrough = overlay.ClickThroughActive();
        stats_.method = flowOk ? "optical flow" : "blend";
        stats_.modeHotkey = cfg.modeHotkey.empty() ? "Ctrl+Alt+M" : cfg.modeHotkey;
    }
    {
        DXGI_ADAPTER_DESC1 ad{};
        gpu.adapter->GetDesc1(&ad);
        adapterLuid_ = ad.AdapterLuid;  // для замера загрузки видеокарты (главный поток читает после Start)
        const std::string hint = VrrHint(cfg.target.monitor, ad.VendorId);
        std::lock_guard lock(statsMutex_);
        stats_.vrrHint = hint;
    }
    Log::Info("Session started: monitor {:.2f} Hz ({:.3f} ms), generation {}, generated frame: {}, VRR: {}",
              1000.0 / periodMs, periodMs, GenModeName(cfg.genMode), flowOk ? "optical flow" : "blend",
              !cfg.vrr ? "off" : gpu.tearingSupported ? "on" : "requested, but the driver does not allow tearing");
    if (cfg.vrr) Log::Info("VRR hint: {}", GetStats().vrrHint);
    running_ = true;
    initResult.set_value({});  // успех — главный поток может продолжать

    // ---------------- Цикл вывода ----------------
    std::deque<HeldFrame> hist;  // последние кадры игры (до kHeldFrames), новейший — в конце
    FrameClock clock{double(periodQpc)};
    uint64_t lastShownId = 0;    // последний кадр игры, показанный как есть (для newFrame)
    std::string genNote;         // почему генерация сейчас не работает (для панели)
    int genFactor = 1;           // x2/x3: сколько кадров на кадр игры выводим сейчас
    // x2/x3: расписание кадров текущей пары. Кадр k (1..stepN) показывается в stepBase + (k − 1) · I / N
    int stepN = 1, stepNext = 0;  // stepNext = 0 — ничего не запланировано
    int64_t stepBase = 0;
    double stepIntervalMs = 0;
    // Auto
    double autoDelayMs = 0;      // момент игры на экране = момент обновления − autoDelayMs
    uint64_t hudFrame = ~0ull;
    double lagMaxMs = 0;         // насколько кадр игры приходит позже своего момента на шкале (максимум за ~1 с)
    std::deque<double> recentLags;
    int64_t autoSinceQpc = 0;    // когда включился Auto (первые секунды — прогрев, опоздания не в счёт)
    // FrameBoost 4.18: Auto's timing margins scale with the refresh period. The fixed 2–6 ms margins were made
    // for 60–240 Hz; at 480 Hz (2.1 ms, e.g. a dual-mode monitor at 1080p) they left a negative lead, every frame
    // was late and the output collapsed (~49 FPS)
    const double autoLeadCap = periodMs - std::min(2.0, 0.3 * periodMs);       // latest useful lead
    const double autoMinLead = std::min(kAutoMinLeadMs, 0.4 * periodMs);       // smallest lead
    const double autoLeadStep = std::min(0.5, 0.1 * periodMs);
    double autoLeadMs = std::min(std::min(kAutoStartLeadMs, 0.6 * periodMs), autoLeadCap);  // за сколько до обновления делаем Present
    double autoLeadFloorMs = autoMinLead;  // ниже этого запас не опускается (было опоздание)
    int64_t autoFloorDecayQpc = 0;  // когда последний раз снижали порог запаса
    int64_t autoLastMissQpc = 0;    // когда кадр Auto последний раз опоздал
    int autoDepth = cfg.autoDepth == 2 ? 2 : 1;  // сколько обновлений вперёд выводим (2 — один кадр в очереди)
    int64_t autoDepthSinceQpc = 0;
    double autoDepthRetryMs = kAutoDepthRetryMs;
    int lastMode = 0;
    bool lastLowLat = lowLatency_.load();
    bool skipRefresh = false;
    std::deque<PendingPresent> pending;
    StatsWindow win;
    win.start = sessionStart;
    bool shown = false;
    bool useTimeline = false;
    uint64_t receivedBefore = 0;
    double fixedBudget = 0.0;   // x2..x6 on the timeline: refreshes owed a frame
    // FrameBoost 4.21: GPU starvation guard (see publishStatsIfDue)
    PerformanceGuard guard;
    guard.economy = lean;
    uint64_t priorCuts = 0;
    int starveSecs = 0;
    // FrameBoost 4.28: the chosen mode is always used (4.27 forced x2 in economy, so 4x/6x/Auto did not do
    // what was picked). Economy now only lowers the analysis resolution.
    bool pressureX2 = false;
    int recovery = 0;
    auto effectiveMode = [&]() {
        const int requested = genMode_.load();
        return requested;  // FrameBoost 4.34: the chosen mode is always used (Auto keeps aiming at the refresh rate)
    };
    int64_t starvedUntilQpc = 0;
    int64_t staleUntilQpc = 0;
    int stalledWindows = 0, stableWindows = 0;
    bool recovering = false;
    double starvePauseMs = 4000.0;
    bool nonBlocking = true;
    bool warnedTimestamps = false;
    bool warnedFrameStats = false;
    bool warnedVBlank = false;
    int samplesSaved = 0;
    AsyncFrameSaver saver;  // FrameBoost 4.23
    int64_t lastSampleQpc = 0;
    bool dumped = false;
    // Пирамиды яркости (их две у OpticalFlow): номер кадра игры в каждой; ~0 — пусто
    uint64_t pyrFrame[2] = {~0ull, ~0ull};
    // Для какой пары кадров (A, B) сейчас посчитан поток — его хватает на все промежуточные кадры пары
    uint64_t flowPair[2] = {~0ull, ~0ull};
    UINT displayedCount = 0;    // номер последнего Present, который уже на экране (по статистике DXGI)
    bool displayedKnown = false;
    int64_t lastSkipQpc = 0;   // когда последний раз пропускали кадр ради очереди
    int64_t lastPresentQpc = 0;
    int vrrState = -1;
    UINT lastSyncCount = 0;  // прошлый vblank из статистики DXGI (для проверки VRR)
    int64_t lastSyncQpc = 0;
    // Плавность: прошлый показанный кадр с известным временем показа
    struct {
        bool valid = false;
        UINT presentId = 0;
        int64_t displayQpc = 0, contentQpc = 0;
    } lastShown;

    // Высокоточный таймер: показать кадр пары в нужный момент (обычный таймаут
    // ожидания в Windows шагает по 15.6 мс — слишком грубо)
    HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer) timer = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);

    // Диагностика --diag-gpu: GPU-фенс после нашей работы над кадром показывает, когда видеокарта
    // её реально выполнила. Если долго — наша работа стоит в очереди GPU за кадром игры.
    ComPtr<ID3D11Fence> gpuFence;
    ComPtr<ID3D11DeviceContext4> ctx4;
    HANDLE gpuFenceEvent = nullptr;
    UINT64 gpuFenceValue = 0;
    if (cfg.diagGpu) {
        ComPtr<ID3D11Device5> dev5;
        if (SUCCEEDED(gpu.device.As(&dev5)) && SUCCEEDED(gpu.context.As(&ctx4)) &&
            SUCCEEDED(dev5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&gpuFence))))
            gpuFenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        Log::Info("GPU diagnostics: {}", gpuFenceEvent ? "on" : "unavailable (no ID3D11Fence)");
    }

    // Завершить учёт одного Present: задержка и плавность в статистику, строка в CSV
    auto finishPresent = [&](const PendingPresent& pp) {
        const bool measured = pp.displayQpc != 0;
        if (measured && !pp.idle && (pp.newFrame || pp.kind == PresentKind::Generated)) {
            ++win.confirmed;
            if (pp.kind == PresentKind::Generated) ++win.confirmedGenerated;
        }
        // Если DXGI не сказал, когда кадр показан, считаем, что на следующем vblank
        const int64_t displayQpc = measured ? pp.displayQpc : pp.presentQpc + periodQpc;

        if (pp.gpuDoneQpc) {
            win.sumGpu += QpcToMs(pp.gpuDoneQpc - pp.presentQpc);
            ++win.gpuSamples;
        }
        // Задержка: на сколько позже момент игры появился на экране, чем появился бы без ElmujaFGen.
        // Считаем по каждому выведенному кадру — и настоящему, и промежуточному (у него момент игры
        // между двумя кадрами). При x2 сюда входит половина интервала, на которую придерживается кадр игры.
        if (pp.contentQpc && !pp.idle && pp.kind != PresentKind::Repeat) {
            const double untilPresent = QpcToMs(pp.presentQpc - pp.contentQpc);
            // У WGC метка может быть чуть в будущем (момент vblank, на котором DWM покажет кадр) —
            // это нормально; бессмысленными считаем только совсем дикие значения
            if (untilPresent < -100.0 || untilPresent > 1000.0) {
                if (!warnedTimestamps)
                    Log::Warn("Odd frame timestamp (game moment → Present {:.1f} ms) — not counted in latency",
                              untilPresent);
                warnedTimestamps = true;
            } else {
                win.sumUntilPresent += untilPresent;
                win.sumDisplay += QpcToMs(displayQpc - pp.presentQpc);
                ++win.latSamples;
                if (measured) ++win.measuredSamples;
            }
        }
        // Плавность: насколько шаг времени показа отличается от шага времени игры между соседними кадрами
        if (measured && !pp.idle && pp.contentQpc) {
            if (lastShown.valid && pp.presentId == lastShown.presentId + 1) {
                const double dd = QpcToMs(pp.displayQpc - lastShown.displayQpc);
                const double dc = QpcToMs(pp.contentQpc - lastShown.contentQpc);
                if (dd > 0.0 && dd < 200.0) {
                    win.sumPacing += std::abs(dd - dc);
                    ++win.pacingSamples;
                }
            }
            lastShown = {true, pp.presentId, pp.displayQpc, pp.contentQpc};
        } else {
            lastShown.valid = false;
        }

        if (csv.IsOpen()) {
            auto rel = [&](int64_t qpc) { return QpcToMs(qpc - sessionStart); };
            csv.WriteLine(std::format(
                "{},{:.3f},{},{:.3f},{},{},{:.3f},{:.3f},{},{},{},{}", pp.presentId, rel(pp.presentQpc),
                KindName(pp.kind), pp.t, pp.frame.frameId, pp.newFrame ? 1 : 0,
                pp.frame.captureQpc ? rel(pp.frame.captureQpc) : 0.0,
                pp.frame.arrivalQpc ? rel(pp.frame.arrivalQpc) : 0.0,
                measured ? std::format("{:.3f}", rel(pp.displayQpc)) : std::string(),
                pp.contentQpc && !pp.idle ? std::format("{:.3f}", QpcToMs(displayQpc - pp.contentQpc)) : std::string(),
                pp.gpuDoneQpc ? std::format("{:.3f}", rel(pp.gpuDoneQpc)) : std::string(),
                pp.contentQpc ? std::format("{:.3f}", rel(pp.contentQpc)) : std::string()));
        }
    };

    // Готовые GPU-таймстемпы (приходят на несколько кадров позже) — в CSV и в статистику
    auto pollProfiler = [&] {
        GpuProfiler::Result r;
        while (profiler.Poll(&r)) {
            const auto kind = PresentKind(r.tag & 3);
            const uint64_t presentId = r.tag >> 2;
            // Стадии: 0 — маска HUD и пирамида нового кадра, 1 — поток, 2 — сам кадр
            // (интерполяция, смешивание или копия), 3 — панель
            const float ours = r.ms[0] + r.ms[1] + r.ms[2];
            win.sumGpuFrame += ours;
            win.sumGpuUi += r.ms[3];
            ++win.gpuProfSamples;
            if (kind == PresentKind::Generated) {
                win.sumGpuGen += ours;
                ++win.gpuGenSamples;
            }
            if (gpuCsv.IsOpen())
                gpuCsv.WriteLine(std::format("{},{},{:.4f},{:.4f},{:.4f},{:.4f},{:.4f}", presentId, KindName(kind),
                                             r.ms[0], r.ms[1], r.ms[2], r.ms[3], r.totalMs));
        }
    };

    // Счётчики с начала сессии (для сводки в логе)
    struct {
        int skippedGen = 0, dropped = 0, autoHolds = 0, autoSkipped = 0;
    } totals;
    int publishCount = 0;

    // Раз в секунду: усреднить накопленное и обновить цифры на экране
    int64_t transitionQpc = 0;
    auto publishStatsIfDue = [&] {
        const int64_t now = QpcNow();
        const double elapsedMs = QpcToMs(now - win.start);
        if (elapsedMs < 1000.0) return;

        const uint64_t published = ring.PublishedCount();
        const uint64_t duplicates = dedup.Duplicates();
        const int mode = effectiveMode();
        StatsSnapshot s = GetStats();
        s.captureFps = double(published - win.publishedAtStart) * 1000.0 / elapsedMs;
        s.outputFps = (win.presents - win.repeats) * 1000.0 / elapsedMs;
        if (shown) Log::Info("Display samples: {:.2f}/s confirmed, {:.2f}/s generated confirmed, {} repeats excluded, {:.0f} ms window",
            win.confirmed*1000.0/elapsedMs, win.confirmedGenerated*1000.0/elapsedMs, win.repeats,elapsedMs);
        s.generatedFps = win.generated * 1000.0 / elapsedMs;
        s.duplicatesPerSec = double(duplicates - win.duplicatesAtStart) * 1000.0 / elapsedMs;
        s.dedupOn = dedup.Enabled();
        s.genMode = mode;
        s.genFactor = mode == kGenAuto ? 0 : genFactor;
        s.lowLatency = lowLatency_.load();
        s.gpuPriority = GpuPriorityName(gpuPriority_.load());  // загрузка видеокарты уже в s: её присылает главный поток (SetGpuLoad)
        s.genNote = genNote;
        // FrameBoost 4.17: the 4.15 adaptive Auto rate was removed — its miss detection fired at 14% GPU load and
        // cut Roblox to 11 FPS. Auto again puts a frame on every refresh.
        s.latCaptureMs = s.latWaitMs = s.latDisplayMs = s.addedLatencyMs = 0;
        if (win.lagSamples > 0) s.latCaptureMs = win.sumLag / win.lagSamples;
        if (win.latSamples > 0) {
            // «Ожидание» — от прихода кадра к нам до Present (включая придержку кадра ради промежуточных)
            s.latWaitMs = std::max(0.0, win.sumUntilPresent / win.latSamples - s.latCaptureMs);
            s.latDisplayMs = win.sumDisplay / win.latSamples;
            s.addedLatencyMs = win.sumUntilPresent / win.latSamples + s.latDisplayMs;
            s.displayMeasured = win.measuredSamples * 2 >= win.latSamples;
        }
        s.pacingSamples = win.pacingSamples;
        s.pacingErrMs = win.pacingSamples > 0 ? win.sumPacing / win.pacingSamples : 0.0;
        s.autoDelayMs = useTimeline ? autoDelayMs : 0.0;
        s.autoDepth = autoDepth;
        if (useTimeline && win.autoSkipped == 0) {  // секунда без опозданий
            if (QpcToMs(now - autoFloorDecayQpc) > 10000.0 && QpcToMs(now - autoLastMissQpc) > 10000.0) {
                autoLeadFloorMs = std::max(autoMinLead, autoLeadFloorMs - 0.5 * autoLeadStep);
                autoFloorDecayQpc = now;  // следующее снижение порога — ещё через 10 с
            }
            autoLeadMs = std::max(autoLeadFloorMs, autoLeadMs - autoLeadStep);
            // Очередь из одного кадра давно не опаздывала — пробуем снова без неё (с самым ранним Present)
            if (autoDepth == 2 && cfg.autoDepth == 0 && QpcToMs(now - autoDepthSinceQpc) > autoDepthRetryMs &&
                QpcToMs(now - autoLastMissQpc) > 10000.0) {
                autoDepth = 1;
                autoDepthSinceQpc = now;
                autoLeadMs = autoLeadFloorMs = autoLeadCap;
                Log::Info("Auto: trying again without a queued frame");
            }
        }
        // Без очереди продержались долго — интервал попыток снова короткий
        if (autoDepth == 1 && QpcToMs(now - autoDepthSinceQpc) > 60000.0) autoDepthRetryMs = kAutoDepthRetryMs;
        s.autoHoldsPerSec = win.autoHolds * 1000.0 / elapsedMs;
        s.vrrRequested = vrr_.load();
        s.vrrOn = s.vrrRequested && gpu.tearingSupported;
        // VRR работает — обновления монитора идут не строго через период, а под наши кадры. Судим, только
        // когда мы выводим заметно реже частоты монитора: иначе и с VRR обновления шли бы через период.
        if (s.vrrOn && mode != kGenAuto && win.refreshSamples >= 20) {
            const double variableShare = double(win.refreshVariable) / win.refreshSamples;
            if (variableShare > kVrrActiveShare)
                vrrState = 1;
            else if (s.outputFps < s.refreshHz * 0.9)
                vrrState = 0;
        }
        if (!s.vrrOn) vrrState = -1;
        s.vrrState = vrrState;
        if (win.gpuProfSamples > 0) {
            s.gpuFrameMs = win.sumGpuFrame / win.gpuProfSamples;
            s.gpuUiMs = win.sumGpuUi / win.gpuProfSamples;
        }
        s.gpuGenMs = win.gpuGenSamples > 0 ? win.sumGpuGen / win.gpuGenSamples : 0;
        if (!win.gpuProfSamples) s.gpuFrameMs = s.gpuUiMs = 0;
        // FrameBoost 4.21: some games (e.g. heavy OpenGL shader packs) keep the GPU in long blocks that our
        // work cannot cut into. Then even a plain copy of a game frame waits tens of ms, frames are lost and
        // the overlay shows FEWER frames than the game. Showing that is worse than showing the game itself:
        // after 3 such seconds the overlay steps aside (the game is seen directly) and tries again later.
        s.economy = guard.economy && mode >= kGenX2;
        if (forceRun_.load()) { guard.economy = lean; starvedUntilQpc = 0; starveSecs = 0; }  // FrameBoost 4.29: user said run anyway
        const bool full = win.start >= transitionQpc;
        if (full && cfg.capture == CaptureMethod::WGC && (forceRun_.load() || cfg.performanceGuard)) {
            const bool prevPressure = pressureX2;
            if ((s.captureFps > 0 && s.captureFps <= 45) || s.latCaptureMs > 25 ||
                (shown && (win.maxPresentMs > 45 || win.waitTimeouts > 8))) {
                pressureX2 = true;
                recovery = 0;
            } else if (s.captureFps >= 55 && s.latCaptureMs < 10 && ++recovery >= 6) {
                pressureX2 = false;
            } else if (s.captureFps < 55 || s.latCaptureMs >= 10) recovery = 0;
            if (prevPressure != pressureX2) Log::Info("Auto low-rate pacing: {}", pressureX2);
        } else if (!forceRun_.load() && !cfg.performanceGuard) pressureX2 = false;
        if (full && cfg.performanceGuard && !forceRun_.load() && mode >= kGenX2) {
            const bool old = guard.economy;
            int pause = guard.Update(s.captureFps, s.outputFps, s.gpuTotalPct, s.gpuOursPct,
                                           win.gpuProfSamples ? s.gpuFrameMs : 0, shown);
            // A severely blocked Present can leave both rates close to zero.
            // Ratio-only checks miss this because there is no useful denominator.
            if (shown && guard.reference >= 10.0 &&
                (win.maxPresentMs >= 120.0 || (s.captureFps < 3 && s.outputFps < 3 && win.presents > 0) ||
                 (s.addedLatencyMs > 140 && s.outputFps < guard.reference))) {
                pause = std::max(8, pause);
                Log::Warn("Presentation stalled: {:.1f} ms max, latency {:.1f} ms", win.maxPresentMs, s.addedLatencyMs);
            }
            if (old != guard.economy) {
                Log::Info("Performance guard: {} at {:.1f} capture FPS, GPU {:.0f}%",
                          guard.economy ? "eco x2" : "full", s.captureFps, s.gpuTotalPct);
                const UINT next = PerformanceGuard::Scale(overlay.Height(), gpu.onSecondGpu, guard.economy);
                if (flowOk) {
                    OpticalFlow replacement;
                    if (replacement.Init(gpu.device.Get(), overlay.Width(), overlay.Height(), next, guard.economy)) {
                        replacement.SetProfile(gpu.context.Get(), PickGameProfile(cfg.target.exeName, cfg.target.title));
                        replacement.ResetHudMask(gpu.context.Get());
                        priorCuts = s.sceneCuts;
                        flow = std::move(replacement);
                        interp.SetScale(next, flow.InternalWidth(), flow.InternalHeight());
                        hudFrame = ~0ull;
                        pyrFrame[0] = pyrFrame[1] = flowPair[0] = flowPair[1] = ~0ull;
                    } else Log::Warn("Performance guard: keeping previous analysis resolution");
                }
                lastMode = 0;
            }
            if (pause && now >= starvedUntilQpc) {
                starvedUntilQpc = now + MsToQpc(1000.0 * pause);
                Log::Warn("Performance guard: direct display for {} s, game {:.1f} vs reference {:.1f}, output {:.1f}",
                          pause, s.captureFps, guard.reference, s.outputFps);
            }
        }
        if (full && shown && win.gpuProfSamples > 0 && !forceRun_.load()) {
            const bool starvedNow = s.captureFps >= 3.0 && s.gpuFrameMs > 20.0 && s.outputFps < s.captureFps * 1.1;
            starveSecs = starvedNow ? starveSecs + 1 : 0;
            if (starveSecs >= 2 && now >= starvedUntilQpc) {
                starveSecs = 0;
                starvedUntilQpc = now + MsToQpc(starvePauseMs);
                Log::Warn("GPU busy: our work waited {:.0f} ms per frame, output {:.1f} FPS < game {:.1f} FPS — "
                          "showing the game directly for {:.0f} s",
                          s.gpuFrameMs, s.outputFps, s.captureFps, starvePauseMs / 1000.0);
                starvePauseMs = std::min(starvePauseMs * 2.0, 32000.0);
            }
        }
        // Loop progress alone misses capture starvation: a renderer may be
        // alive while repeatedly showing a stale texture. Require fresh input.
        if (false && full && forceRun_.load() && cfg.performanceGuard && visible_.load() && !bypass_.load()) {  // 4.34: off — with "run even when the GPU is busy" the user wants it running; real freezes are handled by the stall watchdog
            if (shown) {
                const bool stale = (s.captureFps < 8 && s.outputFps < 12) ||
                    (s.latCaptureMs > 90 && s.outputFps < s.captureFps * 1.15) ||
                    (s.addedLatencyMs > 160 && s.outputFps < 20);
                stalledWindows = stale ? stalledWindows + 1 : 0;
                if (stalledWindows >= 2 || (stale && s.addedLatencyMs > 250)) {
                    recovering = true;
                    staleUntilQpc = now + MsToQpc(2000);
                    stableWindows = stalledWindows = 0;
                    Log::Warn("Capture starvation: direct view until fresh frames arrive");
                }
            } else if (recovering) {
                stableWindows = s.captureFps >= 10 && s.latCaptureMs < 40 ? stableWindows+1 : 0;
                if (now >= staleUntilQpc && stableWindows >= 2) {
                    recovering = false;
                    Log::Info("Capture recovered: resuming with current frames");
                }
            }
        }
        if (!forceRun_.load() || !cfg.performanceGuard) recovering = false;
        s.gpuStarved = recovering || now < starvedUntilQpc;
        if (flowOk) s.sceneCuts = priorCuts + flow.PollSceneCuts(gpu.context.Get());  // значение запаздывает на секунду
        s.skippedUpdates = capture->SkippedUpdates();
        const uint64_t received = capture->ReceivedFrames();
        if (cfg.capture == CaptureMethod::WGC && (cfg.selfTest || lean || s.outputFps < s.captureFps || s.captureFps < 35))
            Log::Info("WGC received {:.1f}/s, published {:.1f}/s, slot drops {} total, presented {:.1f}/s, generated {:.1f}/s, capture lag {:.1f} ms, max Present {:.1f} ms",
                      double(received - receivedBefore)*1000.0/elapsedMs, s.captureFps, s.skippedUpdates,
                      s.outputFps, s.generatedFps, s.latCaptureMs, win.maxPresentMs);
        receivedBefore = received;
        {
            std::lock_guard lock(statsMutex_);
            // The UI thread can update these while the render thread is sampling.
            s.baselineFps = stats_.baselineFps;
            s.gpuTotalPct = stats_.gpuTotalPct;
            s.gpuGamePct = stats_.gpuGamePct;
            s.gpuOursPct = stats_.gpuOursPct;
            s.gameOnOtherGpu = stats_.gameOnOtherGpu;
            stats_ = s;
        }
        if (cfg.selfTest)
            Log::Info("diag: captured {:.1f} FPS, output {:.1f} FPS (generated {:.1f}, skipped {}, "
                      "real dropped {}, superseded {}, auto holds {}, auto skipped {}, auto lead {:.1f} ms, queue {}, "
                      "clock restarts {}, lost frames {}), "
                      "duplicates dropped {:.1f}/s, "
                      "latency {:.1f} ms (to screen {:.1f}), pacing {:.2f} ms ({} samples), variable refreshes {}/{}, "
                      "max wait {:.1f} ms, "
                      "GPU per generated frame {:.3f} ms",
                      s.captureFps, s.outputFps, s.generatedFps, win.skippedGen, win.dropped, win.superseded,
                      win.autoHolds, win.autoSkipped, autoLeadMs, autoDepth - 1, clock.TakeRestarts(), clock.TakeSkips(),
                      s.duplicatesPerSec, s.addedLatencyMs, s.latDisplayMs,
                      s.pacingErrMs, win.pacingSamples, win.refreshVariable, win.refreshSamples, win.maxWaitMs,
                      s.gpuGenMs);
        // В обычной сессии — короткая сводка раз в kLogSummaryEverySec секунд: по логу видно,
        // как шла игра, без разбора CSV
        totals.skippedGen += win.skippedGen;
        totals.dropped += win.dropped;
        totals.autoHolds += win.autoHolds;
        totals.autoSkipped += win.autoSkipped;
        if (!cfg.selfTest && (publishCount + 1) % kLogSummaryEverySec == 0) {
            // FrameBoost 4.21: video memory. If our usage is over the budget Windows gives us, the GPU
            // moves our textures in and out of system memory and every generated frame takes hundreds of ms.
            ComPtr<IDXGIAdapter3> a3;
            DXGI_QUERY_VIDEO_MEMORY_INFO vm{};
            if (gpu.adapter && SUCCEEDED(gpu.adapter.As(&a3)) &&
                SUCCEEDED(a3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &vm)))
                Log::Info("VRAM: ours {} MB, budget {} MB{}", vm.CurrentUsage >> 20, vm.Budget >> 20,
                          vm.CurrentUsage > vm.Budget ? " — OVER BUDGET" : "");
        }
        if (!cfg.selfTest && ++publishCount % kLogSummaryEverySec == 0)
            Log::Info("summary: captured {:.1f} FPS, output {:.1f} FPS, mode {}{}, generated {:.1f}/s, latency {:.1f} ms "
                      "(wait {:.1f} + to screen {:.1f}), pacing {:.1f} ms, GPU per generated frame {:.2f} ms, "
                      "duplicates {:.1f}/s, GPU load {:.0f}% (game {:.0f}%, ours {:.0f}%, priority {}){}{} | since start: generated skipped {}, real dropped {}, auto holds {}, "
                      "auto skipped {}, scene cuts {}{}",
                      s.captureFps, s.outputFps, GenModeName(mode), s.lowLatency ? " low latency" : "", s.generatedFps,
                      s.addedLatencyMs, s.latWaitMs,
                      s.latDisplayMs, s.pacingErrMs, s.gpuGenMs, s.duplicatesPerSec, s.gpuTotalPct, s.gpuGamePct,
                      s.gpuOursPct, s.gpuPriority,
                      s.vrrOn ? (vrrState == 1 ? ", VRR active" : vrrState == 0 ? ", VRR not active" : ", VRR ?") : "",
                      mode == kGenAuto ? std::format(", auto: delay {:.1f} ms, lead {:.1f} ms, queue {}", autoDelayMs,
                                                     autoLeadMs, autoDepth - 1)
                                       : std::string(),
                      totals.skippedGen, totals.dropped, totals.autoHolds, totals.autoSkipped, s.sceneCuts,
                      s.genNote.empty() ? "" : " | " + s.genNote);
        if (win.gpuSamples > 0)
            Log::Info("GPU diag: our work finished {:.1f} ms after Present (average), "
                      "to screen {:.1f} ms", win.sumGpu / win.gpuSamples, s.latDisplayMs);
        win = StatsWindow{};
        win.start = now;
        win.publishedAtStart = published;
        win.duplicatesAtStart = duplicates;
        overlay.KeepOnTop();
    };

    // Статистика DXGI говорит, на каком vblank показан последний показанный Present.
    // Точное время знаем только для того Present, о котором сообщил DXGI. Более ранние, которые не успели
    // поймать, закрываем с оценкой «показан через один период» (finishPresent).
    auto pollFrameStats = [&] {
        DXGI_FRAME_STATISTICS fs{};
        const HRESULT fsHr = overlay.SwapChain()->GetFrameStatistics(&fs);
        if (FAILED(fsHr)) {
            if (!warnedFrameStats)
                Log::Info("GetFrameStatistics unavailable ({}) — time to screen will be estimated", HrToString(fsHr));
            warnedFrameStats = true;
        } else if (fs.PresentCount > 0) {
            displayedCount = fs.PresentCount;
            displayedKnown = true;
            const int64_t shownQpc = fs.SyncQPCTime.QuadPart -
                                     (int64_t(fs.SyncRefreshCount) - int64_t(fs.PresentRefreshCount)) * periodQpc;
            // Present без ожидания vblank (VRR) DXGI относит к обновлению, во время которого он сделан, —
            // время раньше самого Present. Такое время показа не настоящее: оставляем оценку.
            for (PendingPresent& p : pending)
                if (p.presentId == fs.PresentCount && p.displayQpc == 0 && shownQpc >= p.presentQpc)
                    p.displayQpc = shownQpc;
            // Длительность обновлений монитора: с VRR они «плавают» под наши кадры
            if (lastSyncCount != 0 && fs.SyncRefreshCount > lastSyncCount) {
                const UINT n = fs.SyncRefreshCount - lastSyncCount;
                if (n <= 4) {
                    const double each = QpcToMs(fs.SyncQPCTime.QuadPart - lastSyncQpc) / n;
                    ++win.refreshSamples;
                    if (std::abs(each - periodMs) > kVrrVariableFraction * periodMs) ++win.refreshVariable;
                }
            }
            lastSyncCount = fs.SyncRefreshCount;
            lastSyncQpc = fs.SyncQPCTime.QuadPart;
        }
        const UINT shownCount = SUCCEEDED(fsHr) ? fs.PresentCount : 0;
        while (!pending.empty() && (pending.front().displayQpc != 0 || pending.front().presentId < shownCount ||
                                    pending.size() > 16)) {
            finishPresent(pending.front());
            pending.pop_front();
        }
    };

    // Пирамида яркости для кадра f (если ещё не построена), не трогая пирамиду кадра keepId.
    // Возвращает её номер или −1. Пирамида строится один раз на кадр игры.
    auto ensurePyramid = [&](const HeldFrame& f, uint64_t keepId) -> int {
        if (f.slot < 0) return -1;
        for (int i = 0; i < 2; ++i)
            if (pyrFrame[i] == f.meta.frameId) return i;
        const int slot = pyrFrame[0] == keepId ? 1 : 0;
        if (!ring.BeginRead(f.slot)) return -1;
        flow.BuildPyramid(gpu.context.Get(), ring.Srv(f.slot), slot);
        ring.EndRead(f.slot);
        // Поток, посчитанный по старой пирамиде этого места, больше не годится
        if (pyrFrame[slot] == flowPair[0] || pyrFrame[slot] == flowPair[1]) flowPair[0] = flowPair[1] = ~0ull;
        pyrFrame[slot] = f.meta.frameId;
        return slot;
    };

    // Оптический поток для пары (a, b) в обе стороны и проверка смены сцены — один раз на пару:
    // x3 и Auto строят по одной паре несколько промежуточных кадров
    int64_t previousDt = 0;
    uint64_t previousEnd = 0;
    auto ensureFlow = [&](const HeldFrame& a, const HeldFrame& b, int* pa, int* pb) -> bool {
        *pa = ensurePyramid(a, b.meta.frameId);
        *pb = ensurePyramid(b, a.meta.frameId);
        if (*pa < 0 || *pb < 0) return false;
        if (flowPair[0] == a.meta.frameId && flowPair[1] == b.meta.frameId) return true;
        ID3D11DeviceContext* ctx = gpu.context.Get();
        const int64_t dt = b.meta.captureQpc - a.meta.captureQpc;
        const float ratio = previousEnd == a.meta.frameId && previousDt > 0 &&
            QpcToMs(dt) <= kGenMaxIntervalMs ? float(double(dt)/previousDt) : 0.f;
        flow.Compute(ctx, *pa, *pb, 0, ratio);
        flow.Compute(ctx, *pb, *pa, 1, ratio);
        previousDt = dt;
        previousEnd = b.meta.frameId;
        flow.DetectSceneCut(ctx);  // смена сцены — интерполяция покажет ближайший кадр (решение на GPU)
        flowPair[0] = a.meta.frameId;
        flowPair[1] = b.meta.frameId;
        return true;
    };

    // Следующий кадр игры из кольца (по порядку, без пропусков) — в конец истории (старейший освобождается).
    // Вызывать, пока возвращает true: так забираются все пришедшие кадры.
    auto takeNewFrame = [&]() -> bool {
        FrameMeta meta;
        const uint64_t last = hist.empty() ? 0 : hist.back().meta.frameId;
        int slot = ring.AcquireNext(last, &meta);
        if (slot >= 0 && pressureX2 && QpcToMs(QpcNow() - meta.captureQpc) > 60.0) {
            ring.Release(slot);
            slot = ring.AcquireLatest(&meta);
        }
        if (slot >= 0 && meta.frameId <= last) { ring.Release(slot); return false; }
        if (slot < 0) return false;
        HeldFrame f{slot, meta, clock.OnFrame(meta.captureQpc, MsToQpc(kGenMaxIntervalMs))};
        // Насколько позже своего момента на шкале кадр оказался у нас — второе по величине за последние
        // ~32 кадра. Не «медленно забываемый» максимум: первые кадры сессии бывают со старыми метками, и он
        // держал лишнюю задержку Auto десятки секунд. И не сам максимум: один запоздавший кадр (сбой захвата)
        // поднимал задержку на 20 мс на несколько секунд — пусть лучше один раз придержится картинка.
        const double lag = QpcToMs(meta.arrivalQpc - f.time);
        if (lag > -100.0 && lag < 1000.0) {
            // Smoothed frame time can be ahead of the callback. For telemetry
            // use the original capture timestamp and reject invalid samples.
            const double measuredLag = QpcToMs(meta.arrivalQpc - meta.captureQpc);
            if (measuredLag >= 0 && measuredLag < 1000.0) {
                win.sumLag += measuredLag;
                ++win.lagSamples;
            }
            recentLags.push_back(lag);
            if (recentLags.size() > 32) recentLags.pop_front();
            std::vector<double> sorted(recentLags.begin(), recentLags.end());
            std::sort(sorted.begin(), sorted.end());
            lagMaxMs = sorted[(sorted.size() - 1) * 9 / 10];
        }
        hist.push_back(f);
        while (hist.size() > (pressureX2 && cfg.wgcSplit ? 2u : kHeldFrames)) {
            ring.Release(hist.front().slot);
            hist.pop_front();
        }
        return true;
    };

    // Ждать новый кадр игры, но не дольше deadline (QPC)
    auto waitFrameUntil = [&](int64_t deadline) {
        const int64_t left = deadline - QpcNow();
        if (left <= 0) return;
        LARGE_INTEGER due;
        due.QuadPart = -std::max<int64_t>(1, int64_t(QpcToMs(left) * 10000.0));  // относительное время, 100 нс
        SetWaitableTimerEx(timer, &due, 0, nullptr, nullptr, nullptr, 0);
        const HANDLE handles[2] = {ring.NewFrameEvent(), timer};
        WaitForMultipleObjects(2, handles, FALSE, DWORD(QpcToMs(left)) + 5);
    };

    // Просто подождать до момента deadline (QPC), высокоточным таймером
    auto sleepUntil = [&](int64_t deadline) {
        const int64_t left = deadline - QpcNow();
        if (left <= 0) return;
        LARGE_INTEGER due;
        due.QuadPart = -std::max<int64_t>(1, int64_t(QpcToMs(left) * 10000.0));
        SetWaitableTimerEx(timer, &due, 0, nullptr, nullptr, nullptr, 0);
        WaitForSingleObject(timer, DWORD(QpcToMs(left)) + 5);
    };

    // Auto: дождаться следующего обновления монитора
    auto waitVBlank = [&] {
        HRESULT hr = E_FAIL;
        if (gpu.output) hr = gpu.output->WaitForVBlank();
        if (FAILED(hr)) {
            if (!warnedVBlank) Log::Warn("WaitForVBlank: {} — Auto paces by a timer", HrToString(hr));
            warnedVBlank = true;
            waitFrameUntil(QpcNow() + periodQpc);
        }
    };

    // x2/x3: момент показа кадра k пары
    auto stepDue = [&](int k) { return stepBase + MsToQpc(stepIntervalMs * (k - 1) / stepN); };

    // FrameBoost 4.31: stall watchdog. In a heavy game a Present or a GPU wait could block this thread for up to
    // 2.5 s; the topmost overlay then froze the picture although the game itself kept running. A small thread
    // watches the loop: no progress for 150 ms -> the overlay is hidden at once (ShowWindowAsync, no waiting), the
    // game is seen directly; the loop shows it again after 0.5 s of steady progress.
    std::atomic<int64_t> progressQpc{QpcNow()};
    std::atomic<bool> loopShown{false}, wdHidden{false};
    std::atomic<bool> wdStop{false};
    std::thread watchdog([&] {
        const HWND hwnd = overlay.Hwnd();
        while (!wdStop.load()) {
            Sleep(15);
            if (!hwnd || !loopShown.load() || wdHidden.load()) continue;
            if (QpcToMs(QpcNow() - progressQpc.load()) > 250.0) {  // 4.33: 250 ms (150 hid it too often in heavy games)
                ShowWindowAsync(hwnd, SW_HIDE);
                wdHidden = true;
            }
        }
    });
    struct WdJoin {
        std::atomic<bool>& stop; std::thread& t;
        ~WdJoin() { stop = true; if (t.joinable()) t.join(); }
    } wdJoin{wdStop, watchdog};
    int64_t steadySinceQpc = 0, lastTickQpc = QpcNow();
    int64_t nonBlockUntilQpc = 0;  // FrameBoost 4.33
    int wdHides = 0;

    while (!stop_) {
        overlay.PumpMessages();
        {
            const int64_t nowQ = QpcNow();
            if (QpcToMs(nowQ - lastTickQpc) > 60.0) steadySinceQpc = nowQ;  // a long gap: not steady yet
            lastTickQpc = nowQ;
            progressQpc = nowQ;
            if (wdHidden.load() && shown && QpcToMs(nowQ - steadySinceQpc) > 300.0) {
                SetWindowPos(overlay.Hwnd(), HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
                wdHidden = false;
                if (++wdHides <= 20) Log::Info("Stall watchdog: overlay back after a stall");
            }
        }

        // Игра не в фокусе или свёрнута — прячем оверлей и ничего не выводим
        const bool wantVisible = visible_.load() && !bypass_.load() && !recovering && QpcNow() >= starvedUntilQpc;
        if (wantVisible != shown) {
            overlay.SetVisible(wantVisible);
            shown = wantVisible;
            transitionQpc = QpcNow();
            starveSecs = 0;
            lastMode = 0;
            wdHidden = false;
        }
        loopShown = shown;
        if (!shown) {
            if (visible_.load()) {
                // FrameBoost bypass: the game is shown directly; keep taking frames to measure its FPS
                while (takeNewFrame()) {
                }
                publishStatsIfDue();
                Sleep(8);
            } else {
                Sleep(16);
            }
            continue;
        }

        const int mode = effectiveMode();
        const bool vrrOn = vrr_.load() && gpu.tearingSupported;
        // FrameBoost 4.24: fixed multipliers used to show the in-between frame the moment a game frame arrived
        // and the next ones by timer. On a 240 Hz screen that landed on uneven refreshes (60 FPS x2 gave 90 FPS,
        // pacing error 15 ms: worse than no generation). Now they use Auto's even timeline and only lower its
        // rate to N x the game's FPS; VRR keeps the old path (a VRR screen shows each frame when it comes).
        // ECO x2 on fast monitors: wake on capture and one midpoint deadline,
        // rather than polling the monitor 240 times for 20 incoming frames.
        const bool eventPaced = lean && guard.economy && mode == kGenX2 && periodMs < 10.0;  // 4.34: x2 stays on the even timeline  // FrameBoost 4.28: x2 stays on the even timeline
        useTimeline = !eventPaced && (mode == kGenAuto || GenFactor(mode) >= 2);  // FrameBoost 4.31: also with VRR (the VRR path paced x3 unevenly)
        const bool lowLat = lowLatency_.load();
        if (lowLat != lastLowLat) {
            lastLowLat = lowLat;
            lastMode = 0;  // сбросить расписание и задержку Auto, как при смене режима
        }
        if (mode != lastMode) {
            fixedBudget = 0;
            stepNext = 0;  // расписание пары от прошлого режима не нужно
            genNote.clear();
            autoDelayMs = 0;
            autoSinceQpc = QpcNow();
            lastMode = mode;
        }
        // Фильтр повторов включён всегда: повторы вредят генерации (ложный интервал), WGC на
        // Windows 10 присылает их постоянно, а DDA — после каждого нашего же Present (без фильтра
        // в режиме 1:1 счётчик «Игра» показывал 63 FPS при сцене 37.5, и каждый повтор вызывал лишний Present).
        dedup.SetEnabled(true);

        OutputPlan plan;
        bool newArrived = false;

        if (useTimeline) {
            // ---- Auto: кадр на каждое обновление монитора ----
            // Показываем момент игры c = (сейчас − autoDelayMs): он всегда между двумя кадрами игры,
            // которые уже пришли, и с каждым обновлением сдвигается ровно на период монитора — без
            // рывков 1-1-1-2, при любом FPS игры. Цена — задержка около одного интервала игры.
            waitVBlank();
            // Present — за autoLeadMs до следующего обновления (с очередью кадр покажется ещё через одно)
            const double presentAfterMs = std::max(std::min(1.0, 0.25 * periodMs), periodMs - autoLeadMs);
            const int64_t presentAt = QpcNow() + MsToQpc(presentAfterMs);
            // FrameBoost 4.25: a new pair's analysis (pyramids + flow, 2-4 ms at 4K) used to start only at
            // presentAt, together with the frame itself — with x2/x3 (one or two frames per pair) or a busy GPU
            // that missed the refresh and the output stuttered. Start it right after the vblank instead and let
            // the GPU finish it while we sleep.
            if (flowOk && !guard.economy && autoDelayMs > 0.0) {
                while (takeNewFrame()) newArrived = true;
                const int64_t cEst = presentAt - MsToQpc(autoDelayMs);
                if (hist.size() >= 2 && cEst >= hist[0].time && cEst < hist.back().time) {
                    size_t i = 0;
                    while (i + 1 < hist.size() && hist[i + 1].time <= cEst) ++i;
                    int pa = -1, pb = -1;
                    if (i + 1 < hist.size() && QpcToMs(hist[i + 1].time - hist[i].time) <= kGenMaxIntervalMs &&
                        ensureFlow(hist[i], hist[i + 1], &pa, &pb))
                        gpu.context->Flush();
                }
            }
            sleepUntil(presentAt);
            while (takeNewFrame()) newArrived = true;
            if (hist.empty()) {
                publishStatsIfDue();
                continue;
            }
            // Наш прошлый кадр (с очередью — позапрошлый) должен был появиться на только что прошедшем
            // обновлении. Если ещё нет — он опоздал и покажется на следующем: этот пропускаем (иначе встанет
            // в очередь за ним, и все кадры дальше покажутся на период позже), а Present впредь делаем раньше
            pollFrameStats();
            UINT queued = 0;
            overlay.SwapChain()->GetLastPresentCount(&queued);
            if (displayedKnown && queued > displayedCount + UINT(autoDepth - 1) && lastPresentQpc > 0 &&
                QpcToMs(QpcNow() - lastPresentQpc) < 2.0 * periodMs * autoDepth) {
                ++win.autoSkipped;
                const int64_t now = QpcNow();
                // Первые секунды Auto — прогрев шейдеров и частот видеокарты: опоздания тогда не в счёт
                if (QpcToMs(now - autoSinceQpc) > 3000.0) {
                    if (autoDepth == 1 && autoLeadMs >= autoLeadCap - autoLeadStep && cfg.autoDepth == 0) {
                        // Опаздывает даже Present сразу после обновления — нужен кадр в очереди. Запас
                        // начинается с наибольшего и дальше снижается, пока кадры успевают.
                        autoDepth = 2;
                        autoLeadFloorMs = autoMinLead;
                        // Вернулись к очереди сразу после попытки без неё — следующая попытка позже
                        if (QpcToMs(now - autoDepthSinceQpc) < 10000.0)
                            autoDepthRetryMs = std::min(autoDepthRetryMs * 2.0, 160000.0);
                        autoDepthSinceQpc = now;
                        Log::Info("Auto: frames miss their refresh even when presented right after it (GPU busy) — "
                                  "keeping one frame queued (+1 refresh of latency)");
                    } else {
                        autoLeadFloorMs = std::min(autoLeadMs + autoLeadStep, autoLeadCap);
                        autoLeadMs = std::min(autoLeadMs + 3.0 * autoLeadStep, autoLeadCap);
                    }
                }
                autoLastMissQpc = now;
                publishStatsIfDue();
                continue;
            }
            const double gameMs = clock.PeriodMs();
            const bool streaming = gameMs > 0.0 && gameMs <= kGenMaxIntervalMs;
            if (!streaming)
                genNote = "waiting for a steady stream of game frames";
            else if (gameMs < periodMs * 1.05)
                genNote = std::format("nothing to add: game {:.0f} FPS >= monitor {:.0f} Hz", 1000.0 / gameMs,
                                      1000.0 / periodMs);
            else
                genNote.clear();

            if (streaming) {
                // Задержка: интервал игры + опоздание кадров к нам + запас. Растёт сразу (иначе экран
                // догонит игру и встанет), уменьшается медленно (0.05 мс за обновление — незаметно глазу)
                // С низкой задержкой — на полинтервала меньше: последние полинтервала — экстраполяция
                const double target = gameMs * (lowLat ? 0.5 : 1.0) + std::clamp(lagMaxMs, 0.0, std::min(12.0, 0.6 * gameMs)) + kAutoMarginMs;
                if (autoDelayMs <= 0.0 || std::abs(target - autoDelayMs) > gameMs)
                    autoDelayMs = target;
                else
                    autoDelayMs += std::clamp(target - autoDelayMs, -0.05, 0.5);
            }
            if (mode != kGenAuto) {
                // x2..x6: N frames per game frame, spread evenly over the refreshes
                genFactor = GenFactor(mode);
                if (streaming) {
                    fixedBudget += std::min(1.0, genFactor * periodMs / gameMs);
                    if (fixedBudget < 0.999) {
                        publishStatsIfDue();
                        continue;
                    }
                    fixedBudget = std::min(fixedBudget - 1.0, 1.0);
                }
            } else if (halfRate_.load() && streaming && gameMs > 2.0 * periodMs) {
                // Every second refresh, evenly spaced. Not when the game itself is faster than that.
                skipRefresh = !skipRefresh;
                if (skipRefresh) {
                    publishStatsIfDue();
                    continue;
                }
            }
            const int64_t c = presentAt - MsToQpc(autoDelayMs);
            const HeldFrame& newest = hist.back();
            // Низкая задержка: момент c — уже после новейшего кадра игры → экстраполяция по последней паре
            float extraT = 0.0f;
            if (lowLat && streaming && hist.size() >= 2 && c > newest.time) {
                const HeldFrame& A = hist[hist.size() - 2];
                const double gap = QpcToMs(newest.time - A.time);
                const float t = gap > 0.0 ? float(QpcToMs(c - A.time) / gap) : 0.0f;
                if (gap <= kGenMaxIntervalMs && t <= 1.0f + std::min(kMaxExtrapolation, 12.0f / float(std::max(gap, 1.0)))) extraT = t;
            }
            if (extraT > 1.0f + kAutoSnapT) {
                plan.kind = PresentKind::Generated;
                plan.a = hist.size() - 2;
                plan.b = hist.size() - 1;
                plan.t = extraT;
                plan.contentQpc = c;
            } else if (!streaming || c >= newest.time) {
                // Следующего кадра игры ещё нет — показываем последний (на экране — пауза, т. е. рывок)
                plan.kind = newest.meta.frameId == lastShownId ? PresentKind::Repeat : PresentKind::Real;
                plan.a = plan.b = hist.size() - 1;
                plan.contentQpc = newest.time;
                const bool stalled = !streaming || QpcToMs(c - newest.time) > std::max(2.0 * gameMs, kIdleRepeatMs);
                if (stalled) {
                    // Игра стоит: не выводим каждое обновление, только новый кадр и изредка повтор для панели
                    plan.idle = plan.kind == PresentKind::Repeat;
                    if (plan.idle && QpcToMs(QpcNow() - lastPresentQpc) < kIdleRepeatMs) {
                        publishStatsIfDue();
                        continue;
                    }
                } else if (plan.kind == PresentKind::Repeat) {
                    ++win.autoHolds;
                }
            } else {
                // Пара кадров вокруг момента c
                size_t i = 0;
                while (i + 1 < hist.size() && hist[i + 1].time <= c) ++i;
                if (c < hist[0].time) {
                    // Отстали больше, чем на три кадра (сразу после роста задержки) — показываем старейший
                    plan.kind = hist[0].meta.frameId == lastShownId ? PresentKind::Repeat : PresentKind::Real;
                    plan.a = plan.b = 0;
                    plan.contentQpc = hist[0].time;
                } else {
                    const HeldFrame& A = hist[i];
                    const HeldFrame& B = hist[i + 1];
                    const double gap = QpcToMs(B.time - A.time);
                    const float t = gap > 0.0 ? float(QpcToMs(c - A.time) / gap) : 1.0f;
                    const float snap = gap >= 32 ? 0.085f : 0.045f;
                    if (gap > std::min(kGenMaxIntervalMs, std::max(55.0, 2.0 * gameMs)) || t < snap || t > 1.0f - snap) {
                        const size_t k = t < 0.5f ? i : i + 1;
                        plan.kind = hist[k].meta.frameId == lastShownId ? PresentKind::Repeat : PresentKind::Real;
                        plan.a = plan.b = k;
                        plan.contentQpc = hist[k].time;
                    } else {
                        plan.kind = PresentKind::Generated;
                        plan.a = i;
                        plan.b = i + 1;
                        plan.t = t;
                        plan.contentQpc = c;
                    }
                }
            }
        } else {
            // ---- 1:1, x2, x3: по приходу кадра игры ----
            // 1) Ждём одно из трёх: новый кадр игры; время показать следующий кадр пары;
            //    долгую паузу без кадров (тогда повторяем последний — для панели статистики).
            //    Новый кадр выводим сразу, как только он пришёл (см. этап 1: ожидание vblank
            //    стоило целого периода задержки).
            const int64_t deadline = stepNext ? stepDue(stepNext) : QpcNow() + MsToQpc(kIdleRepeatMs);
            while (!stop_) {
                while (takeNewFrame()) newArrived = true;  // все пришедшие; выводим по новейшему
                if (newArrived || QpcNow() >= deadline) break;
                waitFrameUntil(deadline);
            }
            if (stop_) break;
            if (hist.empty()) {
                publishStatsIfDue();
                continue;
            }
            const size_t cur = hist.size() - 1;
            const bool havePrev = hist.size() >= 2;

            if (newArrived) {
                if (stepNext) ++win.superseded;  // прошлая пара не досмотрена — пришёл следующий кадр
                stepNext = 0;
                const double intervalMs = clock.PeriodMs();
                const double dt = havePrev ? QpcToMs(hist[cur].meta.captureQpc - hist[cur - 1].meta.captureQpc) : 0.0;
                const double age = QpcToMs(QpcNow() - hist[cur].meta.arrivalQpc);
                const bool dtOk = havePrev && dt > 0.0 && dt <= kGenMaxIntervalMs &&
                    (!eventPaced || (age < std::max(10.0, intervalMs * .65) &&
                     dt <= std::max(55.0, 2.0 * intervalMs)));

                // Сколько кадров на кадр игры помещается: x3 → x2 → 1:1
                const int wanted = GenFactor(mode);
                int n = intervalMs > 0.0 ? wanted : 1;
                while (n >= 2 && intervalMs < (n - kGenRoomMargin) * periodMs) --n;
                genFactor = n;
                if (wanted < 2)
                    genNote.clear();
                else if (intervalMs <= 0.0)
                    genNote = "waiting for a steady stream of game frames";
                else if (n < 2)
                    genNote = std::format("paused: game {:.0f} FPS > {:.0f} (no room at {:.0f} Hz), try Auto",
                                          1000.0 / intervalMs, 1000.0 / ((2 - kGenRoomMargin) * periodMs),
                                          1000.0 / periodMs);
                else if (n < wanted)
                    genNote = std::format("running as x{}: game {:.0f} FPS > {:.0f} (no room for x{} at {:.0f} Hz)", n,
                                          1000.0 / intervalMs, 1000.0 / ((wanted - kGenRoomMargin) * periodMs),
                                          wanted, 1000.0 / periodMs);
                else
                    genNote.clear();

                // Очередь вывода. Если прошлый Present ещё не на экране, новый кадр встанет в очередь вторым.
                // Когда у вывода есть запас (игра 26 FPS при x2 → 52 кадра на 75 Гц), лишний кадр
                // рассосётся сам. Когда запаса нет (x2 при 37.5 FPS или 1:1 при 75 FPS — вывод на каждом
                // vblank), не рассосётся никогда: каждый кадр будет показываться на vblank позже
                // (замеры: 39.7 мс вместо 26.3 на самопроверке; 26 мс вместо 13 в меню Cyberpunk).
                // Тогда пропускаем один кадр — очередь освобождается, и дальше снова всё вовремя.
                pollFrameStats();
                UINT lastCount = 0;
                overlay.SwapChain()->GetLastPresentCount(&lastCount);
                const bool queueBusy = displayedKnown && lastCount > displayedCount;
                const bool wantGen = n >= 2 && dtOk;
                const double perOutputMs = intervalMs > 0.0 ? intervalMs / (wantGen ? n : 1) : 1e9;
                const bool skipAllowed = QpcToMs(QpcNow() - lastSkipQpc) >= kMinSkipIntervalMs;
                // С VRR кадр показывается сразу, очереди за vblank нет
                const bool noSlack = !vrrOn && perOutputMs < kMinSlackPeriods * periodMs && skipAllowed;
                if (queueBusy && noSlack) lastSkipQpc = QpcNow();
                plan.a = havePrev ? cur - 1 : cur;
                plan.b = cur;
                if (wantGen && !(queueBusy && noSlack)) {
                    // Первый промежуточный (T = 1/N) — сейчас, остальные и сам кадр игры — через I/N.
                    // С низкой задержкой — наоборот: кадр игры сейчас, за ним экстраполяция (T = 1 + k/N).
                    plan.kind = lowLat ? PresentKind::Real : PresentKind::Generated;
                    plan.t = lowLat ? 1.0f : 1.0f / float(n);
                    plan.step = 1;
                    stepN = n;
                    stepIntervalMs = intervalMs;
                } else if (!wantGen && queueBusy && noSlack) {
                    ++win.dropped;  // этот кадр не выводим: через период придёт следующий, а очередь освободится
                    publishStatsIfDue();
                    continue;
                } else {
                    plan.kind = PresentKind::Real;
                    if (wantGen) ++win.skippedGen;
                }
            } else if (stepNext && QpcNow() >= stepDue(stepNext)) {
                plan.a = havePrev ? cur - 1 : cur;
                plan.b = cur;
                plan.step = stepNext;
                if (lowLat && havePrev) {
                    plan.kind = PresentKind::Generated;
                    plan.t = 1.0f + std::min(float(stepNext - 1) / float(stepN), 12.0f / float(std::max(1.0, stepIntervalMs)));
                } else if (!lowLat && stepNext < stepN && havePrev) {
                    plan.kind = PresentKind::Generated;
                    plan.t = float(stepNext) / float(stepN);
                } else {
                    plan.kind = PresentKind::Real;
                }
            } else {
                // Пауза: повторяем последний кадр (панель статистики, видимость оверлея)
                plan.kind = PresentKind::Repeat;
                plan.idle = true;
                plan.a = plan.b = cur;
            }
            const HeldFrame& A = hist[plan.a];
            const HeldFrame& B = hist[plan.b];
            plan.contentQpc = plan.kind == PresentKind::Generated
                                  ? A.time + int64_t(double(B.time - A.time) * plan.t)
                                  : B.time;
        }

        // 2) Ждём, когда swap chain готов принять кадр (обычно уже готов — в очереди 2 места).
        //    Ожидание отнимает «очко» у waitable-объекта, поэтому после него обязательно Present.
        //    В Auto долго не ждём: занятый swap chain — значит, наш прошлый кадр ещё не показан,
        //    и это обновление лучше пропустить, чем копить очередь.
        const int64_t waitStart = QpcNow();
        const DWORD waitResult =
            WaitForSingleObjectEx(overlay.FrameLatencyWaitable(), useTimeline ? DWORD(periodMs / 2) : (eventPaced ? 8 : 100), FALSE);
        win.maxWaitMs = std::max(win.maxWaitMs, QpcToMs(QpcNow() - waitStart));
        if (waitResult != WAIT_OBJECT_0) {
            ++win.waitTimeouts;
            if (useTimeline) {
                ++win.autoSkipped;
            } else if (plan.kind != PresentKind::Repeat && hist[plan.b].meta.frameId != lastShownId) {
                // Покажем кадр игры, как только сможем
                stepN = std::max(stepN, 1);
                stepNext = stepN;
                stepIntervalMs = stepN > 1 ? stepIntervalMs : 0.0;
                stepBase = QpcNow() - MsToQpc(stepIntervalMs * (stepN - 1) / stepN);
            }
            publishStatsIfDue();
            continue;
        }
        pollFrameStats();  // заодно забрать время показа прошлых Present

        // 3) Строим кадр в back buffer
        ID3D11DeviceContext* ctx = gpu.context.Get();
        UINT lastCount = 0;
        overlay.SwapChain()->GetLastPresentCount(&lastCount);
        bool rendered = false;
        profiler.Begin(uint64_t(lastCount + 1) << 2 | uint64_t(plan.kind));  // метка: номер Present и тип кадра

        // 3а) Новый кадр игры: маска HUD (какие пиксели давно не меняются) и, в x2/x3, его пирамида
        //     яркости — она нужна этой паре кадров и следующей, где этот кадр станет «предыдущим».
        //     В Auto пирамиду заранее не строим: в момент прихода кадра на экране ещё прошлая пара,
        //     и её пирамиды нужны.
        // FrameBoost 4.15: no analysis when x2/x3 has no room (game already near the refresh rate): it only cost
        // the game FPS (240 FPS game → 50 with 2x on a 240 Hz screen)
        if (flowOk && mode >= kGenX2 && hist.size() >= 2 && hist.back().meta.frameId != hudFrame && (useTimeline || genFactor >= 2)) {
            const HeldFrame& p = hist[hist.size() - 2];
            const HeldFrame& c = hist.back();
            if (!useTimeline) ensurePyramid(c, p.meta.frameId);
            if (ring.BeginRead(p.slot)) {
                if (ring.BeginRead(c.slot)) {
                    if (QpcToMs(c.time - p.time) > kGenMaxIntervalMs) flow.ResetHudMask(ctx);
                    flow.UpdateHudMask(ctx, ring.Srv(p.slot), ring.Srv(c.slot));
                    hudFrame = c.meta.frameId;
                    ring.EndRead(c.slot);
                }
                ring.EndRead(p.slot);
            }
        }
        profiler.Stamp(0);

        // Picture page: every picture, real or generated, is drawn into the enhancer's texture first and gets the
        // same treatment on the way to the screen (otherwise the two kinds would flicker).
        const PictureSettings picture = PictureSettings::Unpack(picture_.load());
        const bool enhance = picture.On() && enhancer.Prepare(overlay.Width(), overlay.Height());
        ID3D11RenderTargetView* const pictureRtv = enhance ? enhancer.Rtv() : overlay.BackBufferRtv();
        ID3D11Texture2D* const pictureTexture = enhance ? enhancer.Texture() : overlay.BackBuffer();

        // 3б) Оптический поток для пары (один раз на пару) и 3в) сам кадр: промежуточный (по потоку,
        //     а без него — смешиванием) или копия кадра игры
        if (plan.kind == PresentKind::Generated) {
            const HeldFrame& A = hist[plan.a];
            const HeldFrame& B = hist[plan.b];
            int pyrA = -1, pyrB = -1;
            const bool haveFlow = flowOk && ensureFlow(A, B, &pyrA, &pyrB);
            profiler.Stamp(1);
            if (ring.BeginRead(A.slot)) {
                if (ring.BeginRead(B.slot)) {
                    // FrameBoost 4.16: frames of the same pair share one vector choice (Auto, 3x and above)
                    interp.SetPair(useTimeline || GenFactor(mode) >= 3
                                       ? (uint64_t(A.meta.frameId) << 32) ^ uint64_t(B.meta.frameId) ^ 0x9E3779B9ull
                                       : 0);
                    if (haveFlow)
                        interp.Interpolate(ctx, ring.Srv(A.slot), ring.Srv(B.slot), flow.Flow(0), flow.Flow(1),
                                           flow.Luma(pyrA), flow.Luma(pyrB), flow.CutState(), flow.HudMask(),
                                           flow.GridWidth(), flow.GridHeight(), plan.t, pictureRtv,
                                           overlay.Width(), overlay.Height());
                    else
                        interp.Blend(ctx, ring.Srv(A.slot), ring.Srv(B.slot), plan.t, pictureRtv,
                                     overlay.Width(), overlay.Height());
                    ring.EndRead(B.slot);
                    rendered = true;
                }
                ring.EndRead(A.slot);
            }
            if (!rendered) {  // не смогли прочитать кадры — покажем кадр игры
                plan.kind = PresentKind::Real;
                plan.a = plan.b;
                plan.contentQpc = B.time;
            }
        } else {
            profiler.Stamp(1);
        }
        if (!rendered) {
            const HeldFrame& B = hist[plan.b];
            if (ring.BeginRead(B.slot)) {
                ctx->CopySubresourceRegion(pictureTexture, 0, 0, 0, 0, ring.Texture(B.slot), 0, nullptr);
                ring.EndRead(B.slot);
            } else {
                const float black[4] = {0, 0, 0, 1};
                ctx->ClearRenderTargetView(pictureRtv, black);
            }
        }
        if (enhance) enhancer.Draw(ctx, picture, overlay.BackBufferRtv());
        profiler.Stamp(2);

        // Диагностика --diag-dump: один промежуточный кадр и оба его соседа — в PNG
        // FrameBoost 4.19: "Save sample frames" — a middle frame (T near 0.5) every 15 s, up to 8 per session
        const bool sampleDue = cfg.saveSamples && samplesSaved < 8 && plan.kind == PresentKind::Generated &&
                               std::abs(plan.t - 0.5f) < 0.2f && QpcToMs(QpcNow() - lastSampleQpc) > 4000.0 &&
                               QpcToMs(QpcNow() - sessionStart) > 5000.0;
        if ((cfg.diagDump && !dumped && plan.kind == PresentKind::Generated &&
             QpcToMs(QpcNow() - sessionStart) > 3000.0) || sampleDue) {
            dumped = true;
            if (sampleDue) {
                ++samplesSaved;
                lastSampleQpc = QpcNow();
            }
            const std::string stamp = TimestampForFile();
            // FrameBoost 4.23: GPU copies only; reading and PNG encoding happen later off the render path
            // (the old synchronous save stalled the output ~2 s every 15 s)
            const bool ok = true;
            saver.Queue(gpu.device.Get(), ctx, overlay.BackBuffer(), cfg.logDir / std::format("dump_{}_2_gen.png", stamp));
            for (const auto& [idx, name] : {std::pair{plan.a, "1_prev"}, std::pair{plan.b, "3_next"}}) {
                const HeldFrame& f = hist[idx];
                if (!ring.BeginRead(f.slot)) continue;
                saver.Queue(gpu.device.Get(), ctx, ring.Texture(f.slot), cfg.logDir / std::format("dump_{}_{}.png", stamp, name));
                ring.EndRead(f.slot);
            }
            Log::Info("Diagnostics: frames saved to logs/dump_{}_*.png (T = {:.2f}){}", stamp, plan.t,
                      ok ? "" : " (with errors)");
        }

        // 4) Статистика поверх картинки
        if (showStats_ || cfg.selfTest) {
            const StatsSnapshot s = GetStats();
            statsUi.Render(overlay.BackBufferRtv(), overlay.Width(), overlay.Height(), s, showStats_, cfg.selfTest);
        }
        profiler.Stamp(3);
        profiler.End();

        // 5) Present. Обычно — с VSync: кадр уйдёт в ближайшую композицию DWM. С VRR (x2/x3) — сразу и
        //    без ожидания vblank: монитор с переменной частотой покажет кадр ровно в этот момент.
        //    Интервал 1, а не 0 без VRR: с 0 на DDA при игре 75 FPS задержка росла до ~25 мс и терялись кадры.
        if (gpuFenceEvent) ctx4->Signal(gpuFence.Get(), ++gpuFenceValue);  // метка «наша работа выполнена»
        const int64_t presentQpc = QpcNow();
        const bool tear = vrrOn && !useTimeline;
        // FrameBoost 4.32: never block in Present. In a heavy game DWM could hold our swap chain for seconds; a
        // blocked Present froze the render thread (no frames taken, overlay stuck). If the chain is still busy,
        // this refresh is skipped and the loop goes on.
        // 4.33: only after a Present really blocked (> 40 ms) in the last 5 s. Always non-blocking made a high
        // refresh rate (480 Hz) skip most refreshes: the chain is often still busy for one refresh there.
        const bool tryNow = nonBlocking && QpcNow() < nonBlockUntilQpc;
        const UINT flags = tear ? DXGI_PRESENT_ALLOW_TEARING : 0;
        HRESULT hr = overlay.Present(tear ? 0 : 1, flags | (tryNow ? DXGI_PRESENT_DO_NOT_WAIT : 0));
        if (tryNow && (hr == DXGI_ERROR_INVALID_CALL || hr == E_INVALIDARG)) {
            nonBlocking = false;
            hr = overlay.Present(tear ? 0 : 1, flags);
        }
        if (tryNow && hr == DXGI_ERROR_WAS_STILL_DRAWING) {
            if (useTimeline) ++win.autoSkipped;
            else if (plan.kind == PresentKind::Generated) ++win.skippedGen;
            else ++win.dropped;
            if (!useTimeline) stepNext = 0;
            pollProfiler();
            publishStatsIfDue();
            continue;
        }
        win.maxPresentMs = std::max(win.maxPresentMs, QpcToMs(QpcNow() - presentQpc));
        if (QpcToMs(QpcNow() - presentQpc) > 40.0) nonBlockUntilQpc = QpcNow() + MsToQpc(5000.0);
        progressQpc = QpcNow();
        if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) {
            Log::Error("Present: device lost: {} (reason: {})", HrToString(hr),
                       HrToString(gpu.device->GetDeviceRemovedReason()));
            break;
        }
        if (hr == DXGI_STATUS_OCCLUDED) {
            Sleep(10);
            continue;
        }
        if (FAILED(hr)) {
            Log::Error("Present: {}", HrToString(hr));
            break;
        }
        lastPresentQpc = presentQpc;

        const HeldFrame& shownB = hist[plan.b];
        PendingPresent pp;
        overlay.SwapChain()->GetLastPresentCount(&pp.presentId);
        pp.presentQpc = presentQpc;
        pp.kind = plan.kind;
        pp.t = plan.t;
        pp.frame = shownB.meta;
        pp.newFrame = plan.kind == PresentKind::Real && shownB.meta.frameId != lastShownId;
        pp.idle = plan.idle;
        pp.tear = tear;
        pp.contentQpc = plan.contentQpc;
        if (gpuFenceEvent && SUCCEEDED(gpuFence->SetEventOnCompletion(gpuFenceValue, gpuFenceEvent)) &&
            WaitForSingleObject(gpuFenceEvent, 100) == WAIT_OBJECT_0)
            pp.gpuDoneQpc = QpcNow();
        pending.push_back(pp);
        ++win.presents;
        if (plan.kind != PresentKind::Generated && !pp.newFrame) ++win.repeats;
        if (plan.kind != PresentKind::Generated) lastShownId = shownB.meta.frameId;
        if (plan.kind == PresentKind::Generated) ++win.generated;
        // x2/x3: следующий кадр пары
        if (plan.step > 0) {
            if (plan.step == 1) stepBase = presentQpc;
            stepNext = plan.step + 1;
            // Кадр игры в середине расписания (не смогли построить промежуточный) — пара закончена
            if (stepNext > stepN || (plan.kind == PresentKind::Real && plan.step > 1)) stepNext = 0;
        }

        // 6) Когда показаны прошлые Present, сколько заняла работа на GPU
        if (saver.Busy()) saver.Poll(gpu.context.Get());
        pollFrameStats();
        pollProfiler();

        // 7) Раз в секунду — обновить цифры на экране
        publishStatsIfDue();

        // Самопроверка: через 2.5 с смотрим, не видит ли захват наш собственный оверлей
        if (cfg.selfTest && mirror_ == -1 && QpcToMs(QpcNow() - sessionStart) > 2500.0 &&
            ring.BeginRead(hist.back().slot)) {
            mirror_ = CheckMirror(gpu, ring.Texture(hist.back().slot));
            ring.EndRead(hist.back().slot);
        }
    }

    // ---------------- Завершение ----------------
    while (!pending.empty()) {
        finishPresent(pending.front());
        pending.pop_front();
    }
    for (const HeldFrame& f : hist) ring.Release(f.slot);
    hist.clear();
    if (gpuFenceEvent) CloseHandle(gpuFenceEvent);
    if (timer) CloseHandle(timer);
    capture->Stop();  // сначала захват: он пишет в кольцо через наш контекст
    capture.reset();
    csv.Close();
    gpuCsv.Close();
    running_ = false;
    Log::Info("Session stopped");
    if (SUCCEEDED(coHr)) CoUninitialize();
}
