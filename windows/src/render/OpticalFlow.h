// Оптический поток на compute-шейдерах (вариант B — работает на любой видеокарте с D3D11).
//
// 1) Для каждого кадра — пирамида яркости: полное разрешение, ½, ¼ … (shaders/Pyramid.hlsl).
// 2) Поток между двумя пирамидами — поиск блоков 8×8 от грубого уровня к точному
//    (shaders/FlowSearch.hlsl). Результат — вектор на каждый блок 8×8 полного разрешения
//    и средняя ошибка блока (по ней интерполяция решает, какому кадру доверять).
// Пирамид две: при новом кадре строим пирамиду только для него, пирамида предыдущего уже есть.
// 3) Смена сцены (shaders/SceneCut.hlsl): по ошибкам потока решаем на GPU, можно ли интерполировать.
// 4) Маска HUD (shaders/HudMask.hlsl): сколько пар кадров подряд каждый пиксель не менялся.
#pragma once
#include "render/GameProfile.h"

#include "common/Common.h"

#include <d3d11.h>

class OpticalFlow {
public:
    static constexpr int kMaxLevels = 7;  // FrameBoost: one more level so 4K keeps the same search range

    // FrameBoost 4.14: scale 2 runs luma, flow and the HUD mask at half the frame size (4K): ~4x less work
    bool Init(ID3D11Device* device, UINT width, UINT height, UINT scale = 1, bool eco = false);
    UINT InternalWidth() const { return levels_[0].w; }
    UINT InternalHeight() const { return levels_[0].h; }

    // Пирамида яркости кадра frame (BGRA) в слот pyramid (0 или 1)
    void BuildPyramid(ID3D11DeviceContext* ctx, ID3D11ShaderResourceView* frame, int pyramid);
    // Поток из пирамиды from в пирамиду to → направление dir (0 или 1)
    void Compute(ID3D11DeviceContext* ctx, int from, int to, int dir, float ratio = 1.0f);

    // FrameBoost: flow on the level-0 block grid (searched at half resolution, median-filtered, spread out)
    ID3D11ShaderResourceView* Flow(int dir) const { return startLevel_ > 0 ? outSrv_[dir].Get() : medSrv_[dir].Get(); }
    ID3D11ShaderResourceView* Luma(int pyramid) const { return pyrSrv_[pyramid][0].Get(); }  // яркость кадра

    // После Compute в обе стороны: смена сцены ли это (результат остаётся на GPU — его читает интерполяция)
    void DetectSceneCut(ID3D11DeviceContext* ctx);
    ID3D11ShaderResourceView* CutState() const { return stateSrv_.Get(); }
    // Сколько смен сцены с начала (читается без ожидания: значение запаздывает на один вызов)
    uint64_t PollSceneCuts(ID3D11DeviceContext* ctx);
    // Для стенда качества: флаг смены сцены, доля плохих блоков и средняя ошибка блока последней пары
    // (с ожиданием GPU)
    bool ReadLastCut(ID3D11DeviceContext* ctx, float* badFraction, float* meanError = nullptr);

    // Маска HUD: на каждый новый кадр игры (a — предыдущий, b — новый, оба BGRA)
    void UpdateHudMask(ID3D11DeviceContext* ctx, ID3D11ShaderResourceView* a, ID3D11ShaderResourceView* b);
    void ResetHudMask(ID3D11DeviceContext* ctx);
    void SetProfile(ID3D11DeviceContext* ctx, const GameProfile& p);  // FrameBoost: static-element tuning
    ID3D11ShaderResourceView* HudMask() const { return pinSrv_.Get(); }  // FrameBoost: 1 = keep in place
    UINT GridWidth() const { return levels_[0].gw; }
    UINT GridHeight() const { return levels_[0].gh; }
    int Levels() const { return numLevels_; }
    int FinestSearchLevel() const { return startLevel_; }  // FrameBoost: 1 at 1080p/1440p, 2 at 4K

private:
    struct Level {
        UINT w = 0, h = 0;    // размер уровня в пикселях
        UINT gw = 0, gh = 0;  // блоков 8×8
    };
    Level levels_[kMaxLevels];
    int numLevels_ = 0;

    ComPtr<ID3D11ComputeShader> lumaCs_, downCs_, searchCs_, medianCs_;
    ComPtr<ID3D11ShaderResourceView> medSrv_[2], outSrv_[2];
    ComPtr<ID3D11UnorderedAccessView> medUav_[2], outUav_[2];
    ComPtr<ID3D11ComputeShader> upsampleCs_;
    ComPtr<ID3D11Buffer> upsampleParams_;
    int startLevel_ = 0;
    int globalLevel_ = 0;
    ComPtr<ID3D11ComputeShader> globalCs_;
    ComPtr<ID3D11UnorderedAccessView> globalUav_[2];
    ComPtr<ID3D11ShaderResourceView> globalSrv_[2];
    ComPtr<ID3D11Buffer> params_[kMaxLevels];  // параметры поиска для каждого уровня (не меняются)
    ComPtr<ID3D11ShaderResourceView> pyrSrv_[2][kMaxLevels];
    ComPtr<ID3D11UnorderedAccessView> pyrUav_[2][kMaxLevels];
    ComPtr<ID3D11ShaderResourceView> flowSrv_[2][kMaxLevels];
    ComPtr<ID3D11UnorderedAccessView> flowUav_[2][kMaxLevels];
    // FrameBoost: the previous pair's A→B flow per level — motion continues, so it is a candidate
    ComPtr<ID3D11Texture2D> flowTex_[2][kMaxLevels], prevTex_[kMaxLevels];
    ComPtr<ID3D11ShaderResourceView> prevSrv_[kMaxLevels];
    ComPtr<ID3D11UnorderedAccessView> prevUav_[kMaxLevels];
    ComPtr<ID3D11Buffer> temporalParams_[15];  // b1: sign +1 A→B, −1 B→A, 0 none
    bool hasPrev_ = false, hasPrevFlow_ = false;

    ComPtr<ID3D11ComputeShader> cutCountCs_, cutDecideCs_;
    ComPtr<ID3D11Buffer> cutParams_, state_, stateStaging_;
    ComPtr<ID3D11UnorderedAccessView> stateUav_;
    ComPtr<ID3D11ShaderResourceView> stateSrv_;
    bool statePending_ = false;  // копия состояния в staging ещё не прочитана

    ComPtr<ID3D11ComputeShader> hudCs_;
    ComPtr<ID3D11Buffer> hudParams_;  // FrameBoost
    ComPtr<ID3D11ShaderResourceView> hudSrv_;
    ComPtr<ID3D11UnorderedAccessView> hudUav_;
    ComPtr<ID3D11ComputeShader> pinCs_;  // FrameBoost
    ComPtr<ID3D11SamplerState> linear_;  // FrameBoost 4.14: frame → half-size averages
    ComPtr<ID3D11UnorderedAccessView> edgeUav_, pinUav_;
    ComPtr<ID3D11ShaderResourceView> pinSrv_;
    GameProfile profile_;
    uint64_t sceneCuts_ = 0;
};
