// D3D11-устройство на той видеокарте, к которой подключён монитор с игрой.
// В системе есть ещё встроенная графика Ryzen, поэтому адаптер выбираем явно,
// а не «первый попавшийся».
//
// Устройств два, оба на одной видеокарте:
//   * устройство рендера — им пользуется только рендер-поток (оверлей, интерполяция, ImGui);
//   * устройство захвата — только поток захвата DDA/WGC.
// Раздельные устройства нужны потому, что AcquireNextFrame (DDA) держит блокировку
// своего устройства всё время ожидания кадра и иначе тормозил бы вывод.
// Кадры между устройствами передаются через общие текстуры (см. FrameRing) — только на GPU.
#pragma once

#include "common/Common.h"

#include <d3d11_4.h>
#include <dxgi1_6.h>

#include <string>

struct GpuDevice {
    ComPtr<IDXGIFactory2> factory;
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<IDXGIOutput> output;  // выход (монитор), на котором окно игры
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    std::wstring adapterName;
    bool tearingSupported = false;  // понадобится для VRR на этапе 5

    // Устройство на видеокарте, к которой подключён монитор
    // secondGpu: FrameBoost 4.23 — do our work on another GPU (e.g. the CPU's integrated graphics), so a game
    // that holds the main GPU in long blocks cannot delay it. Windows moves frames between the GPUs.
    bool CreateForMonitor(HMONITOR monitor, bool multithreadProtected, bool secondGpu = false);
    bool onSecondGpu = false;
    // Ещё одно устройство на той же видеокарте, что и other
    bool CreateOnSameAdapter(const GpuDevice& other, bool multithreadProtected);
    // FrameBoost: use the same device and context as `other` (capture and render on one GPU context)
    void ShareFrom(const GpuDevice& other) {
        factory = other.factory;
        adapter = other.adapter;
        output = other.output;
        device = other.device;
        context = other.context;
        adapterName = other.adapterName;
        tearingSupported = other.tearingSupported;
        onSecondGpu = other.onSecondGpu;
    }
    void Reset();

private:
    bool CreateDevice(bool multithreadProtected);
};

// Класс приоритета процесса ElmujaFGen в планировщике видеокарты.
// Когда игра загружает видеокарту на 100%, наша работа ждёт в очереди за кадром игры, и Windows
// показывает наш кадр на 1–2 vblank позже. REALTIME (как у композиции Windows) вытесняет чужую работу —
// наша задержка меньше, но игра может терять FPS: её постоянно прерывают (Cyberpunk: ~43 → ~30–34 FPS
// с генерацией). Поэтому выбор за пользователем: Realtime / High / Normal (меню трея, на лету).
// Затрагивает только наш процесс, игру не трогает.
// Замеры: приоритет отдельных устройств (SetGPUThreadPriority) задержку не уменьшал — его не используем.
enum GpuPriorityLevel : int { kGpuPriorityNormal = 0, kGpuPriorityHigh = 1, kGpuPriorityRealtime = 2, kGpuPriorityAbove = 3 };
const char* GpuPriorityName(int level);
// Возвращает уровень, который удалось поставить (REALTIME система может не дать — тогда HIGH)
int SetProcessGpuPriority(int level);
