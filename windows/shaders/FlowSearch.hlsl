// Оптический поток, один уровень пирамиды: для каждого блока 8×8 кадра From — куда он
// сдвинулся в кадре To (поиск по сумме модулей разностей яркости, SAD).
//
// Идём от грубого уровня к точному. На самом грубом — полный перебор в радиусе SearchRadius
// (на полном разрешении это ±SearchRadius·2^уровень пикселей). На остальных — кандидаты
// с грубого уровня: вектор «родителя» и восьми его соседей (×2, уровень вдвое больше) и ноль,
// затем уточнение вокруг лучшего. Штраф Lambda за отклонение от предсказания сглаживает поле
// и не даёт ровным участкам (где любой сдвиг одинаково хорош) получать случайные векторы.

Texture2D<float> From : register(t0);
Texture2D<float> To : register(t1);
Texture2D<float4> Coarse : register(t2);  // поток грубого уровня: xy — вектор (пиксели того уровня)
RWTexture2D<float4> Flow : register(u0);
Texture2D<float4> Prev : register(t4);    // FrameBoost: previous pair's A→B flow of this level (null = none)
cbuffer Temporal : register(b1) { float PrevSign; float3 TemporalPad; };  // +1 A→B, −1 B→A, 0 = no previous
ByteAddressBuffer Global : register(t3);  // FrameBoost: GlobalMotion.hlsl result (packed cost | index)   // поток этого уровня: xy — вектор в пикселях, z — средняя ошибка

cbuffer Params : register(b0) {
    int2 LevelSize;       // размер уровня в пикселях
    int2 GridSize;        // блоков на уровне
    int2 CoarseGridSize;  // блоков на грубом уровне
    int SearchRadius;     // радиус перебора вокруг лучшего кандидата
    int HasCoarse;        // 0 — самый грубый уровень
    float Lambda;         // штраф за пиксель отклонения от предсказанного вектора
    int Overlap;          // FrameBoost: окно сравнения шире блока на столько пикселей с каждой стороны (грубые уровни)
    int Subpixel;         // FrameBoost: 1 — дробный вектор по параболе через соседние сдвиги (полное разрешение)
    float GlobalScale;    // FrameBoost: global vector (1/8-level pixels) → this level's pixels; 0 = none
};

#define BS 8

static float g_ref[BS * BS];  // блок кадра From — читаем один раз

static float g_e[BS * BS];

// FrameDuplicate 4.37: tolerates a change of light — a muzzle flash, a lamp, walking out of a cave. A part of the
// difference that is the same for the whole block counts only a third on coarse levels and a tenth on the fine one,
// so the search follows the texture and not the brightness (+2 dB on scenes that get lighter, others unchanged).
float BlockSad(int2 origin, int2 v) {
    const int2 m = LevelSize - 1;
    float sum = 0, light = 0;
    // FrameBoost: wider window on coarse levels (few blocks there, so it is cheap) — fewer wrong vectors
    [branch] if (Overlap > 0) {
        const int n = BS + 2 * Overlap;  // Overlap is at most 4: at most 8 samples per side
        const int count = (n >> 1) * (n >> 1);
        // Stratified samples keep the 16x16 support with a quarter of the reads.
        int c = 0;
        [loop] for (int wy = 0; wy < n; wy += 2)
            [loop] for (int wx = 0; wx < n; wx += 2) {
                const int2 q = origin + int2(wx + ((wy >> 1) & 1), wy + ((wx >> 1) & 1)) - Overlap;
                const float e = From.Load(int3(clamp(q, int2(0, 0), m), 0)) - To.Load(int3(clamp(q + v, int2(0, 0), m), 0));
                g_e[c++] = e;
                light += e;
            }
        light /= float(count);
        [loop] for (int i = 0; i < count; ++i) sum += abs(g_e[i] - light);
        return sum / float(count) + 0.35 * abs(light);
    }
    float4 e4[BS * BS / 4];  // four pixels at a time: half the code for the shader compiler
    [unroll] for (int y = 0; y < BS; ++y)
        [unroll] for (int x = 0; x < BS; x += 4) {
            const int2 q = origin + int2(x, y) + v;
            const int4 qx = clamp(q.x + int4(0, 1, 2, 3), 0, m.x);
            const int qy = clamp(q.y, 0, m.y);
            const float4 t = float4(To.Load(int3(qx.x, qy, 0)), To.Load(int3(qx.y, qy, 0)), To.Load(int3(qx.z, qy, 0)), To.Load(int3(qx.w, qy, 0)));
            const int k = y * BS + x;
            const float4 e = float4(g_ref[k], g_ref[k + 1], g_ref[k + 2], g_ref[k + 3]) - t;
            e4[k / 4] = e;
            light += dot(e, 1);
        }
    light *= 1.0 / (BS * BS);
    [unroll] for (int k = 0; k < BS * BS / 4; ++k) sum += dot(abs(e4[k] - light), 1);
    return sum * (1.0 / (BS * BS)) + 0.1 * abs(light);
}

// The plain difference, brightness included: SceneCut.hlsl tells a new scene from a moving one with it
float PlainSad(int2 origin, int2 v) {
    const int2 m = LevelSize - 1;
    float sum = 0;
    [unroll] for (int y = 0; y < BS; ++y)
        [unroll] for (int x = 0; x < BS; ++x)
            sum += abs(g_ref[y * BS + x] - To.Load(int3(clamp(origin + int2(x, y) + v, int2(0, 0), m), 0)));
    return sum * (1.0 / (BS * BS));
}

[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID) {
    if (any(id.xy >= uint2(GridSize))) return;
    const int2 origin = int2(id.xy) * BS;
    const int2 m = LevelSize - 1;
    [unroll] for (int y = 0; y < BS; ++y)
        [unroll] for (int x = 0; x < BS; ++x)
            g_ref[y * BS + x] = From.Load(int3(clamp(origin + int2(x, y), int2(0, 0), m), 0));

    // FrameBoost: the camera's global motion, as a candidate on every level
    int2 gv = 0;
    bool hasGlobal = false;
    [branch] if (GlobalScale > 0) {
        const uint packed = Global.Load(0);
        if (packed != 0xFFFFFFFF) {
            const uint gi = packed & 0x1FFF;
            gv = int2(round(float2(int(gi % 97) - 48, int(gi / 97) - 24) * GlobalScale));
            hasGlobal = true;
        }
    }

    float2 pred = 0;
    int2 best = 0;
    float bestCost = 1e9, bestSad = 1;
    if (HasCoarse) {
        const int2 parent = int2(id.xy >> 1);
        const int2 cm = CoarseGridSize - 1;
        pred = Coarse.Load(int3(clamp(parent, int2(0, 0), cm), 0)).xy * 2;
        // Кандидаты: родитель (он же предсказание) — первым, чтобы при равенстве победил он
        [loop] for (int i = 0; i < 11; ++i) {
            int2 v = 0;
            if (i == 10) {
                if (!hasGlobal) continue;
                v = gv;
            } else if (i < 9) {
                const uint k = i >= 5 ? uint(i) : uint(i) - 1;  // соседи 3×3 по порядку
                const int2 d = i == 0 ? int2(0, 0) : int2(int(k % 3) - 1, int(k / 3) - 1);
                v = int2(round(Coarse.Load(int3(clamp(parent + d, int2(0, 0), cm), 0)).xy * 2));
            }
            if (i > 0 && all(v == best)) continue;
            const float sad = BlockSad(origin, v);
            const float cost = sad + Lambda * length(float2(v) - pred);
            if (cost < bestCost) {
                bestCost = cost;
                bestSad = sad;
                best = v;
            }
        }
    }

    // FrameBoost 4.13: the previous pair's vectors at this block and its 4 neighbours. Camera and objects keep
    // moving the same way from frame to frame, so this finds fast motion the coarse levels missed
    // (+0.4 dB synthetic, +0.08 dB real video on the bench).
    // Zero penalized cost cannot be beaten. Preserve subpixel fitting below.
    [branch] if (PrevSign != 0 && bestCost > 0) {
        const int2 gm = GridSize - 1;
        [loop] for (int k = 0; k < 5; ++k) {
            const int2 d = k == 0 ? int2(0, 0) : (k == 1 ? int2(1, 0) : (k == 2 ? int2(-1, 0) : (k == 3 ? int2(0, 1) : int2(0, -1))));
            const int2 v = int2(round(Prev.Load(int3(clamp(int2(id.xy) + d, int2(0, 0), gm), 0)).xy * PrevSign));
            const float sad = BlockSad(origin, v);
            const float cost = sad + Lambda * length(float2(v) - pred);
            if (cost < bestCost) {
                bestCost = cost;
                bestSad = sad;
                best = v;
            }
        }
    }

    // FrameBoost: on the coarsest level also look around the global vector
    [branch] if (!HasCoarse && hasGlobal) {
        [loop] for (int gy = -1; gy <= 1; ++gy)
            [loop] for (int gx = -1; gx <= 1; ++gx) {
                const int2 v = gv + int2(gx, gy);
                const float sad = BlockSad(origin, v);
                const float cost = sad + Lambda * length(float2(v) - pred);
                if (cost < bestCost) {
                    bestCost = cost;
                    bestSad = sad;
                    best = v;
                }
            }
    }

    // Уточнение вокруг лучшего (на самом грубом уровне — полный перебор вокруг нуля)
    const int2 center = best;
    [branch] if (bestCost > 0)
    [loop] for (int dy = -SearchRadius; dy <= SearchRadius; ++dy)
        [loop] for (int dx = -SearchRadius; dx <= SearchRadius; ++dx) {
            const int2 v = center + int2(dx, dy);
            const float sad = BlockSad(origin, v);
            const float cost = sad + Lambda * length(float2(v) - pred);
            if (cost < bestCost) {
                bestCost = cost;
                bestSad = sad;
                best = v;
            }
        }

    // FrameBoost: sub-pixel vector from a parabola through the neighbouring integer shifts
    float2 fbest = float2(best);
    [branch] if (Subpixel != 0) {
        const float c0 = bestSad;
        float side[4];  // left, right, up, down
        [loop] for (int k = 0; k < 4; ++k)
            side[k] = BlockSad(origin, best + (k < 2 ? int2(k * 2 - 1, 0) : int2(0, k * 2 - 5)));
        const float xl = side[0], xr = side[1], yu = side[2], yd = side[3];
        const float dx = xl + xr - 2 * c0, dy = yu + yd - 2 * c0;
        if (dx > 1e-6) fbest.x += clamp(0.5 * (xl - xr) / dx, -0.5, 0.5);
        if (dy > 1e-6) fbest.y += clamp(0.5 * (yu - yd) / dy, -0.5, 0.5);
    }

    Flow[id.xy] = float4(fbest, PlainSad(origin, best), bestSad);  // w — the same without the change of light
}
