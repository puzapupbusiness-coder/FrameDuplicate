// Промежуточный кадр по оптическому потоку (вершинный шейдер — полноэкранный треугольник из Blend.hlsl).
//
// Пиксель p кадра в момент T (0 — кадр A, 1 — кадр B) движется с вектором v (A→B):
// в кадре A он был в pA = p − T·v, в кадре B будет в pB = p + (1−T)·v.
// Какой v у пикселя p — заранее неизвестно: поток посчитан по блокам кадров A и B, а не кадра T,
// и на границе движущегося объекта и фона вектор «в точке p» часто чужой (от этого фон вокруг
// объекта размазывается). Поэтому пробуем кандидатов — векторы соседних блоков обоих потоков —
// и берём тот, при котором точки pA и pB лучше всего совпадают по яркости (небольшое окно «крестом»).
// Так делают интерполяторы в телевизорах (двунаправленный поиск в точке промежуточного кадра).
//
// T > 1 — экстраполяция (режим низкой задержки): кадр «после B», как если бы движение продолжилось.
// Подбор вектора тот же (точки pA и pB по-прежнему лежат на одной траектории), но цвет — только из B:
// кадр A старше, и смешивать с ним значило бы вычитать прошлое.

Texture2D<float4> FrameA : register(t0);
Texture2D<float4> FrameB : register(t1);
Texture2D<float4> FlowAB : register(t2);  // поток A→B по блокам 8×8: xy — вектор в пикселях, z — ошибка
Texture2D<float4> FlowBA : register(t3);  // поток B→A
Texture2D<float> LumaA : register(t4);    // яркость A и B (уровень 0 пирамиды) — для сравнения кандидатов
Texture2D<float> LumaB : register(t5);
ByteAddressBuffer CutState : register(t6);  // SceneCut.hlsl: [4] — смена сцены в этой паре кадров
Texture2D<uint> HudCount : register(t7);    // FrameBoost: HudMask.hlsl CSPin — 1 = keep in place (HUD, crosshair)
SamplerState Linear : register(s0);       // билинейный, с прижатием к краю
// FrameBoost: the vector is chosen once per 2x2 pixels in a compute pass (SelectCS) — 4x less work,
// same quality on the CPU bench — and the pixel shader only warps and blends.
Texture2D<float4> QuadVec : register(t8);   // per 2x2 pixels: xy — chosen vector A→B
RWTexture2D<float4> QuadVecOut : register(u0);

cbuffer Params : register(b0) {
    float T;
    float SingleCost;       // FrameBoost: no good match above this → one frame instead of a double image
    float2 InvSize;         // 1 / размер кадра
    float2 InvGridPixels;   // 1 / (блоков × 8): пиксель → координата текстуры потока
    float2 GridSize;        // блоков по x и y
    float QuadSize;         // FrameBoost: pixels per side of one vector cell (2, or 4 at 4K)
    float HudFrames;        // FrameBoost: static score from which a pixel is pinned (per game)
    float2 InvLumaSize;     // FrameBoost 4.14: 1 / internal size (luma, flow, pin mask)
    float Scale;            // output pixels per internal pixel
    float SelT;             // FrameBoost 4.16: moment the vectors are chosen for (0.5 when shared by several frames)
    float2 Pad3;
};

// Несовпадение A и B для кандидата v: сумма модулей разности яркости в 5 точках «крестом»
float Cost(float2 p, float2 v) {
    const float2 pa = p - SelT * v, pb = p + (1 - SelT) * v;
    // FrameBoost: 3x3 points 2 px apart (was a 5-point cross 1.5 px wide): a wider look rejects wrong
    // vectors on repeating textures (bricks, fences), scaled to the old 5-point units
    float c = 0;
    [unroll] for (int j = -1; j <= 1; ++j)
        [unroll] for (int i = -1; i <= 1; ++i) {
            const float2 d = float2(i, j) * 2.0;
            c += abs(LumaA.SampleLevel(Linear, (pa + d) * InvLumaSize, 0) - LumaB.SampleLevel(Linear, (pb + d) * InvLumaSize, 0));
        }
    return c * (5.0 / 9.0);
}

// Проверка «видна ли точка в обоих кадрах» по согласованности потоков (для перекрытий у границ
// движущихся объектов) пробовалась и ухудшила результат: поток — по блокам 8×8, и на границе блок
// содержит и объект, и фон, поэтому проверка там ненадёжна (стенд: 22.3 дБ против 24.2).
// Вернёмся к ней, когда поток будет уточняться до отдельных пикселей.
// Сколько пар кадров подряд пиксель должен не меняться, чтобы считаться HUD. Однотонная плитка
// фона на стенде (24 пикселя, едет 8 пикселей за кадр) неизменна не дольше 2–3 пар.

bool IsHud(float2 q) {
    return (HudCount.Load(int3(floor(q), 0)) & 1) != 0;  // за краем кадра Load вернёт 0 — «не HUD»
}

// FrameBoost 4.24: inside a fixed screen element — fixed pixels on all four sides within 24 internal pixels
// (an inventory slot, a button, a panel). Whatever changes in there is HUD content, not the world moving.
bool InsideHud(float2 q) {
    [branch] if (!IsHud(q + float2(-8, 0)) && !IsHud(q + float2(8, 0)) && !IsHud(q + float2(0, -8)) && !IsHud(q + float2(0, 8)))
        return false;  // nothing fixed nearby (almost every pixel of the world): one cheap test
    uint sides = 0;
    [unroll] for (int d = 0; d < 4; ++d) {
        const float2 dir = d == 0 ? float2(-1, 0) : (d == 1 ? float2(1, 0) : (d == 2 ? float2(0, -1) : float2(0, 1)));
        bool hit = false;
        [unroll] for (int k = 1; k <= 8; ++k) hit = hit || IsHud(q + dir * (3.0 * k));
        sides += hit ? 1 : 0;
    }
    return sides == 4;
}

// Несовпадение, ниже которого лучше уже не найти (сумма по 5 точкам ≈ 0.4 шага 8-битной яркости):
// остальных кандидатов можно не проверять — в однотонных и неподвижных областях это большинство пикселей
static const float kGoodEnough = 0.002;

// FrameBoost: a point outside the frame (new content entering at the screen edge while turning)
bool Outside(float2 q) {  // q in internal pixels
    const float2 size = 1.0 / InvLumaSize;
    return q.x < 0.5 || q.y < 0.5 || q.x > size.x - 0.5 || q.y > size.y - 0.5;
}

void Try(float2 p, float2 v, inout float2 best, inout float bestCost) {
    [branch] if (bestCost <= kGoodEnough) return;
    // FrameBoost: neighbouring blocks usually share a vector — skip the repeated cost
    [branch] if (bestCost < 1e8 && all(abs(v - best) < 0.01)) return;
    float c = Cost(p, v);
    // FrameBoost: clamped samples at the edge look like a perfect match and smear the border —
    // a candidate that leaves the frame on one side can't be verified, on both sides it is wrong
    const bool oa = Outside(p - SelT * v), ob = Outside(p + (1 - SelT) * v);
    if (oa && ob) c += 1.0;
    else if (oa || ob) c = 0.55;
    if (c >= bestCost) return;
    // Кандидат, который берёт цвет из точки HUD в A или B, «тащит» интерфейс на движущийся фон
    // (вокруг прицела появляются его обрывки) — штрафуем. Проверяем, только если он побеждает.
    // FrameBoost: only when both ends land on pinned pixels (the "HUD matches itself, the world behind it
    // stops" case). With one end pinned the match cost already tells right from wrong, and the penalty
    // mostly pushed edges next to flat, still areas (sky, flat walls count as pinned) onto wrong vectors.
    if (IsHud(p - SelT * v) && IsHud(p + (1 - SelT) * v)) c += 1.0;
    if (c < bestCost) {
        bestCost = c;
        best = v;
    }
}


float3 SelectVector(float2 p) {
    float2 best = 0;
    float bestCost = 1e9;

    // Кандидаты 1–2: сглаженные (билинейно) векторы обоих потоков в точке p — для плавных областей
    Try(p, FlowAB.SampleLevel(Linear, p * InvGridPixels, 0).xy, best, bestCost);
    Try(p, -FlowBA.SampleLevel(Linear, p * InvGridPixels, 0).xy, best, bestCost);

    // FrameBoost 4.13: candidates 3–20 — the block under the point and its 8 neighbours, both flows
    // (was the 4 nearest block centres). Edges of objects that moved further than a block now find the
    // right vector: +0.3 dB on the bench.
    [branch] if (bestCost <= kGoodEnough) return float3(best, bestCost);
    // A fast pan can cross several blocks between low-FPS captures. Trace
    // the provisional vector back to both source locations and re-evaluate
    // there before expanding to the local 3x3 neighbourhood.
    [branch] if (dot(best,best) > 16.0 && bestCost > 0.015) {
        const float2 seed = best;
        Try(p,FlowAB.SampleLevel(Linear,(p-SelT*seed)*InvGridPixels,0).xy,best,bestCost);
        Try(p,-FlowBA.SampleLevel(Linear,(p+(1-SelT)*seed)*InvGridPixels,0).xy,best,bestCost);
    }
    const int2 c0 = int2(floor(p * (1.0 / 8.0)));
    const int2 gm = int2(GridSize) - 1;
    [loop] for (int j = -1; j <= 1; ++j)
        [loop] for (int i = -1; i <= 1; ++i) {
            const int2 b = clamp(c0 + int2(i, j), int2(0, 0), gm);
            Try(p, FlowAB.Load(int3(b, 0)).xy, best, bestCost);
            Try(p, -FlowBA.Load(int3(b, 0)).xy, best, bestCost);
        }
    return float3(best, bestCost);
}

// One thread per 2x2 pixels: choose the vector at the quad centre
[numthreads(8, 8, 1)]
void SelectCS(uint3 id : SV_DispatchThreadID) {
    uint w, h;
    QuadVecOut.GetDimensions(w, h);
    if (any(id.xy >= uint2(w, h))) return;
    const float2 p = (float2(id.xy) * QuadSize + QuadSize * 0.5) / Scale;  // centre of the cell, internal pixels
    QuadVecOut[id.xy] = float4(SelectVector(p), 0);  // vector in internal pixels
}

// FrameBoost 4.19: 3x3 vector median of the chosen vectors. A single cell with a wrong vector among right ones
// was a sparkle or a torn bit of texture; the median vector replaces it when it matches at most twice as badly
// (+0.15 dB on the bench, fewer isolated defects). Reads QuadVec (t8), writes QuadVecOut.
[numthreads(8, 8, 1)]
void MedianCS(uint3 id : SV_DispatchThreadID) {
    uint w, h;
    QuadVecOut.GetDimensions(w, h);
    if (any(id.xy >= uint2(w, h))) return;
    const float3 c0 = QuadVec.Load(int3(id.xy, 0)).xyz;
    if (any(id.xy == 0) || any(id.xy >= uint2(w, h) - 1) || c0.z >= 1e8) {
        QuadVecOut[id.xy] = float4(c0, 0);
        return;
    }
    float2 v[9];
    [unroll] for (int k = 0; k < 9; ++k) v[k] = QuadVec.Load(int3(int2(id.xy) + int2(k % 3 - 1, k / 3 - 1), 0)).xy;
    float best = 1e30;
    int bi = 4;
    [unroll] for (int i = 0; i < 9; ++i) {
        float d = 0;
        [unroll] for (int j = 0; j < 9; ++j) d += abs(v[i].x - v[j].x) + abs(v[i].y - v[j].y);
        if (d < best) { best = d; bi = i; }
    }
    float3 r = c0;
    [branch] if (bi != 4 && any(v[bi] != c0.xy)) {
        const float2 p = (float2(id.xy) * QuadSize + QuadSize * 0.5) / Scale;
        const float cm = Cost(p, v[bi]);
        if (cm <= c0.z * 2.0 + 0.01) r = float3(v[bi], cm);
    }
    QuadVecOut[id.xy] = float4(r, 0);
}

// The same test for the finished picture, in output pixels. With the half internal pixel of Outside() the
// outermost rows and columns of the picture always counted as outside.
bool OutsidePicture(float2 q) {
    return any(q < 0.49) || any(q > 1.0 / InvSize - 0.49);
}

float4 PSMain(float4 pos : SV_Position) : SV_Target {
    const float2 p = pos.xy;  // центр пикселя (x + 0.5, y + 0.5)
    const int3 pi = int3(p, 0);

    // Смена сцены: интерполировать не между чем — показываем ближайший по времени кадр (при T = 1/2 — A)
    if (CutState.Load(4) != 0) return T <= 0.5 ? FrameA.Load(pi) : FrameB.Load(pi);

    const float2 u = p / Scale;
    const uint flags = HudCount.Load(int3(u,0));
    const float4 a0 = FrameA.Load(pi), b0 = FrameB.Load(pi);
    const float3 localDiff = abs(a0.rgb-b0.rgb);
    const bool same = max(localDiff.r,max(localDiff.g,localDiff.b)) <= 2.0/255.0;
    // Reconstruct screen-space content at its original coordinates. A changed
    // icon switches to the closest real sample instead of leaving two outlines.
    // The low-resolution mask also covers world pixels between thin glyphs.
    // Preserve a stationary destination, but let two agreeing world samples
    // pass through holes in the HUD instead of blending screen-space ghosts.
    const bool fixedRegion = (flags & 1) || InsideHud(u);
    if (fixedRegion && (same || T >= 1)) return b0;
    if ((flags & 2) && same && T < 1) return b0;
    const float3 q = QuadVec.Load(int3(uint2(pi.xy) / uint(QuadSize), 0)).xyz;
    const float2 best = q.xy * Scale;  // FrameBoost 4.14: internal → output pixels
    const float2 pa = p - T * best, pb = p + (1 - T) * best;
    const float4 cA = FrameA.SampleLevel(Linear, pa * InvSize, 0);
    const float4 cB = FrameB.SampleLevel(Linear, pb * InvSize, 0);
    const uint ma = HudCount.Load(int3(floor(pa / Scale),0));
    const uint mb = HudCount.Load(int3(floor(pb / Scale),0));
    // Reject stationary content at the *source* too, including the part
    // behind a thick fixed border. This prevents a second, translated copy.
    const bool ha = (ma & 1) != 0, hb = (mb & 1) != 0;
    if (T >= 1) {
        if (hb || OutsidePicture(pb) || (q.z > SingleCost && T > 1.2 && same)) return b0;
        return cB;
    }
    // FrameBoost 4.18: lean a little toward the nearer real frame (T 1/4 → 0.18 instead of 0.25). Two warped
    // frames never line up exactly; mixing them half and half is what looked blurry while turning.
    float wB = T < 0.5 ? 0.5 * pow(2.0 * T, 1.4) : 1.0 - 0.5 * pow(2.0 - 2.0 * T, 1.4);
    // FrameBoost: take the colour only from the side that is inside the frame
    const bool oa = OutsidePicture(pa), ob = OutsidePicture(pb);
    if (fixedRegion) {
        const float3 disagree = abs(cA.rgb-cB.rgb);
        const bool agree = max(disagree.r,max(disagree.g,disagree.b)) < 0.035;
        if (agree && !oa && !ob && !ha && !hb && q.z < 0.12)
            return lerp(cA,cB,T);
        return lerp(a0,b0,T);
    }
    if (same && (ha || hb)) return b0;
    if ((oa || ha) && (ob || hb)) return lerp(a0,b0,T);
    if (oa || ha) return cB;
    if (ob || hb) return cA;
    // Per-pixel disagreement can expose a bad warp even if the surrounding
    // block matched. Only sharpen the selection where the two colours diverge.
    const float3 residual = abs(cA.rgb - cB.rgb);
    const float mismatch = max(residual.r, max(residual.g, residual.b));
    // If the originals agree and one projection hits exactly that colour,
    // keep it. Do not suppress a coherently moving object crossing this pixel.
    if (same && mismatch > 0.012) {
        const float3 da = abs(cA.rgb-a0.rgb), db = abs(cB.rgb-b0.rgb);
        if (min(dot(da,da),dot(db,db)) < 0.0005 || q.z > 0.08) return b0;
    }
    const float reject = smoothstep(0.15, 0.55, mismatch) * smoothstep(0.22, 0.8, q.z);
    wB = lerp(wB, T < 0.5 ? 0 : 1, reject);
    // FrameBoost: no good match at all (small fast object, cursor) — one frame instead of a double image
    // FrameBoost: eased in (from half the threshold to one and a half) instead of a hard switch — a hard
    // switch made patches jump between smooth and real-frame-only motion ("some parts feel low FPS")
    // FrameBoost 4.18: the match cost is judged against the local detail: on leaves, grass and gravel even the
    // right vector leaves a high cost (sub-pixel differences), and those areas fell back to one frame — they
    // moved at the game's own FPS while everything else was smooth
    [branch] if (q.z > 0.5 * SingleCost && q.z < 1e8) {
        const float2 la = pa / Scale;
        const float l0 = LumaA.SampleLevel(Linear, la * InvLumaSize, 0);
        float tex = 0;
        [unroll] for (int k = 0; k < 4; ++k) {
            const float2 d = k == 0 ? float2(-2, 0) : (k == 1 ? float2(2, 0) : (k == 2 ? float2(0, -2) : float2(0, 2)));
            tex += abs(LumaA.SampleLevel(Linear, (la + d) * InvLumaSize, 0) - l0);
        }
        const float cost = q.z / (1.0 + 5.0 * tex);
        wB = lerp(wB, T < 0.5 ? 0 : 1, saturate((cost - 0.5 * SingleCost) / SingleCost));
    }
    return lerp(cA, cB, wB);
}

