// Маска HUD — по истории неподвижных пикселей.
//
// HUD (прицел, мини-карта, текст) не меняется много кадров подряд, а фон под ним движется.
// По одной паре кадров HUD не отличить от однотонного фона, по которому пролетел объект: в обоих
// случаях пиксель в A и B одинаковый. Отличает их история: для каждого пикселя считаем, сколько
// пар кадров подряд он не менялся. Если долго — это HUD, и интерполяция выводит его на месте
// (Interpolate.hlsl), а не сдвигает вместе с фоном.
// Вызывается один раз на каждый новый кадр игры: A — предыдущий, B — новый.

Texture2D<float4> FrameA : register(t0);
Texture2D<float4> FrameB : register(t1);
RWTexture2D<uint> Count : register(u0);  // FrameBoost: "static score" of the pixel (0..Cap)
// FrameBoost: how often the pixel sits on an edge that stays in place while the camera moves (0..1).
// A crosshair that inverts what is behind it, the outline of a see-through panel, the hotbar frame:
// their colours change on every turn, but their edges never move. World edges move with the camera.
// Stored as two 16-bit histories: edges across x (vertical lines) and across y (horizontal lines).
// A crosshair, text or a panel has both kinds close together; the horizon during a pure turn has only one
// and must not be pinned.
RWTexture2D<uint> EdgeStay : register(u1);
ByteAddressBuffer Global : register(t2);   // camera motion of the last pair (GlobalMotion.hlsl)
RWTexture2D<uint> Pin : register(u2);
SamplerState Linear : register(s0);  // FrameBoost 4.14: the mask can be half the frame size (4K)
static float2 g_inv;                  // 1 / mask size      // CSPin output: 1 = keep this pixel in place

// FrameBoost: a smarter static-element score (tuned per game, GameProfile.h).
//  - unchanged pair          → score + 1
//  - established pixel (score ≥ Established) on an edge that stays in place, changing by no more than
//    HoldDiff → held as static,
//    losing HoldDecay. A see-through HUD, an inverted crosshair or a glowing outline changes a little
//    while the camera turns behind it: it stays pinned instead of being dragged with the background.
//  - any larger change, or a change before the pixel is established → score 0 at once. An element the
//    player changes (a new hotbar slot, a counter) is released on the very next frame.
//  - the score never goes above Cap, so a held element is released after a bounded number of changes.
cbuffer HudParams : register(b0) {
    float Tolerance;
    float HoldDiff;
    uint Established;
    uint HoldDecay;
    uint Cap;
    float EdgeRate;     // EMA step of EdgeStay per moving pair
    float PinEdge;      // EdgeStay from which a pixel (and its neighbourhood) is pinned
    uint DilateR;       // neighbourhood radius in pixels (covers the inside of thick crosshair arms)
    uint PinFrames;     // static score from which a pixel is pinned
};

float3 Px(Texture2D<float4> t, int2 q, int2 m) {
    return t.SampleLevel(Linear, (float2(clamp(q, int2(0, 0), m)) + 0.5) * g_inv, 0).rgb;
}
float Lum(Texture2D<float4> t, int2 q, int2 m) { return dot(Px(t, q, m), float3(0.299, 0.587, 0.114)); }

// FrameBoost: the pixel sits on an edge that stays in place while the colours around it change —
// the text or border of a see-through HUD. A moving world texture moves its edges too.
// 0 = no stable edge, 1 = stable edge across x, 2 = stable edge across y
uint StableEdgeKind(int2 q, int2 m) {
    const float2 ga = float2(Lum(FrameA, q + int2(1, 0), m) - Lum(FrameA, q - int2(1, 0), m),
                             Lum(FrameA, q + int2(0, 1), m) - Lum(FrameA, q - int2(0, 1), m));
    const float2 gb = float2(Lum(FrameB, q + int2(1, 0), m) - Lum(FrameB, q - int2(1, 0), m),
                             Lum(FrameB, q + int2(0, 1), m) - Lum(FrameB, q - int2(0, 1), m));
    const float la = length(ga), lb = length(gb);
    // FrameBoost 4.23: same line, either sign. An inverted crosshair (Minecraft) is bright on dark ground and
    // dark on bright ground — its edge stays but the gradient flips, which the old test rejected.
    if (!(la >= 0.1 && lb >= 0.1 && abs(dot(ga, gb)) > 0.9 * la * lb)) return 0;
    return abs(ga.x) > abs(ga.y) ? 1 : 2;
}
float2 Unpack(uint v) { return float2(v & 0xFFFF, v >> 16) * (1.0 / 65535.0); }
uint Pack(float2 e) { const uint2 q = uint2(saturate(e) * 65535.0 + 0.5); return q.x | (q.y << 16); }

[numthreads(16, 16, 1)]
void CSMain(uint3 id : SV_DispatchThreadID) {
    uint w, h;
    Count.GetDimensions(w, h);
    if (any(id.xy >= uint2(w, h))) return;
    g_inv = 1.0 / float2(w, h);
    const float3 a = Px(FrameA, int2(id.xy), int2(w, h) - 1), b = Px(FrameB, int2(id.xy), int2(w, h) - 1);
    const float3 d3 = abs(a - b);
    const float d = max(d3.x, max(d3.y, d3.z));
    // Low byte: persistent detail. Next byte: uninterrupted colour history,
    // including flat interiors. These are separate forms of evidence.
    const uint history = Count[id.xy];
    const uint s = history & 255;
    const uint age = d <= Tolerance ? min(255u, (history >> 8) + 1) : 0;
    const uint g = Global.Load(0);
    const bool moving = g != 0xFFFFFFFFu && (g & 0x1FFF) != 24u * 97u + 48u;  // zero shift = 24 * 97 + 48
    // the edge test reads 12 texels: only when it can matter
    const uint kind = (moving || (s >= Established && d > Tolerance && d <= HoldDiff))
                          ? StableEdgeKind(int2(id.xy), int2(w, h) - 1) : 0;
    const bool edge = kind != 0;
    uint n = 0;
    if (d <= Tolerance) {
        // FrameBoost 4.16: only where there is some detail within 2 px. Distant, foggy, low-contrast scenery
        // drifting slowly changes less than Tolerance per frame and was pinned as HUD — it then moved only at
        // the game's own FPS ("far things still feel like low FPS"). A flat HUD area needs no pinning anyway.
        const int2 q = int2(id.xy), m = int2(w, h) - 1;
        const float l0 = Lum(FrameA, q, m);
        float contrast = 0;
        [unroll] for (int k = 0; k < 8; ++k) {
            const int2 o = int2(k == 0 || k == 3 || k == 5 ? -2 : (k == 1 || k == 6 ? 0 : 2),
                                k < 3 ? -2 : (k < 5 ? 0 : 2));
            contrast = max(contrast, abs(Lum(FrameA, q + o, m) - l0));
        }
        n = contrast >= 8.0 / 255.0 ? min(s + 1, Cap) : 0;
    }
    else if (s >= Established && d <= HoldDiff && edge)
        n = s > HoldDecay ? s - HoldDecay : 0;
    Count[id.xy] = n | (age << 8);

    // edge history only while the camera moves: a still camera says nothing about what is fixed to the screen
    float2 prev = Unpack(EdgeStay[id.xy]);
    if (moving) prev = lerp(prev, float2(kind == 1, kind == 2), EdgeRate);
    else if (d > HoldDiff && !edge) prev *= 0.5;
    EdgeStay[id.xy] = Pack(prev);
}

// FrameBoost: final "keep in place" mask for the interpolation
[numthreads(16, 16, 1)]
void CSPin(uint3 id : SV_DispatchThreadID) {
    uint w, h;
    Pin.GetDimensions(w, h);
    if (any(id.xy >= uint2(w, h))) return;
    // hysteresis: a pinned pixel is released only well below the threshold (no flicker at its border)
    const float thr = (Pin[id.xy] & 1) ? PinEdge * 0.75 : PinEdge;
    const uint history = Count[id.xy];
    const uint age = history >> 8;
    uint pin = (history & 255) >= PinFrames ? 1 : 0;
    const int r = int(DilateR);
    const int2 m = int2(w, h) - 1;
    float2 nearMax = 0, farMax = 0;  // history maxima: close (radius r) and wider (radius 4r)
    [unroll] for (int j = -1; j <= 1; ++j)
        [unroll] for (int i = -1; i <= 1; ++i)
            nearMax = max(nearMax, Unpack(EdgeStay[clamp(int2(id.xy) + int2(i, j) * r, int2(0, 0), m)]));
    [branch] if (!pin && any(nearMax >= thr)) {
        // FrameBoost 4.23: denser and wider (step r, radius 6r). With step 2r the 2-pixel edge bands were
        // missed, and a crosshair arm farther than 4r from the other bar was never pinned (Minecraft: the
        // arms of the crosshair broke apart while turning)
        [loop] for (int j = -6; j <= 6; ++j)
            [loop] for (int i = -6; i <= 6; ++i)
                farMax = max(farMax, Unpack(EdgeStay[clamp(int2(id.xy) + int2(i, j) * r, int2(0, 0), m)]));
        // both kinds of fixed edges nearby: a screen-fixed shape, not a long line like the horizon
        if ((nearMax.x >= thr && farMax.y >= thr) || (nearMax.y >= thr && farMax.x >= thr)) pin = 1;
    }
    // Complete the interior of small glyphs from stable neighbours. Keep
    // an independent weak flag for larger constant areas. Never lock a
    // moving pixel just because an unrelated anchor is nearby.
    if (!pin && age >= PinFrames) {
        uint hits = 0;
        [unroll] for (int k=0; k<4; ++k) {
            int2 v = k==0 ? int2(-1,0) : k==1 ? int2(1,0) : k==2 ? int2(0,-1) : int2(0,1);
            uint other = Count[clamp(int2(id.xy)+v*2, int2(0,0),m)] & 255;
            hits += other >= PinFrames ? 1 : 0;
        }
        if (hits >= 2) pin = 1;
    }
    Pin[id.xy] = pin | (age >= max(8u,PinFrames) ? 2u : 0u);
}
