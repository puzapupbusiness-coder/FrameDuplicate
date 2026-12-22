// Диагностика (--diag-dump): сохранить кадр в PNG, чтобы глазами проверить генерацию.
// Медленно — копия кадра в оперативную память и кодирование PNG, — поэтому только для отладки.
#pragma once

#include <d3d11.h>

#include <filesystem>
#include <memory>
#include <vector>

// tex — текстура BGRA8 (кадр игры или back buffer). Поток должен быть инициализирован для COM.
bool SaveTexturePng(ID3D11Device* device, ID3D11DeviceContext* ctx, ID3D11Texture2D* tex,
                    const std::filesystem::path& file);

// FrameBoost 4.23: saving without stalling the render loop. QueueAsync only copies the texture on the GPU;
// Poll (once per frame) reads finished copies without waiting and encodes them on a background thread.
class AsyncFrameSaver {
public:
    void Queue(ID3D11Device* device, ID3D11DeviceContext* ctx, ID3D11Texture2D* tex, const std::filesystem::path& file);
    void Poll(ID3D11DeviceContext* ctx);
    bool Busy() const { return !jobs_.empty(); }
private:
    struct Job;
    std::vector<std::shared_ptr<Job>> jobs_;
};
