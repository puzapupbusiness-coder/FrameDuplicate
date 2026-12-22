// FrameDuplicate for macOS — GPU part. Compiled at run time (no Xcode needed to build the app).
//
// For every pair of game frames A, B:
//   lumaCS/downCS  brightness pyramid of a frame at a small analysis size
//   globalCS       motion of the whole picture (camera turn), helps flowCS with fast turns
//   flowCS         block motion A→B and B→A, coarse to fine
//   statsCS        how much the picture moved, and whether the scene was cut
//   hudCS, pinCS   pixels that stay put while the picture moves (crosshair, HUD)
//   selectCS,      one motion vector per small cell, chosen at the in-between moment, then cleaned up
//   medianCS
// For every display refresh: warpFS draws the picture for moment T (0 = A, 1 = B),
// and enhanceFS sharpens and colours it when the person asked for that.

#include <metal_stdlib>
using namespace metal;

constant int BS = 8;
constexpr sampler smp(coord::normalized, address::clamp_to_edge, filter::linear);

struct LevelParams {
    int2 size;         // level size in pixels
    int2 grid;         // blocks
    int2 coarseGrid;
    int radius;
    int hasCoarse;
    float lambda;      // cost of leaving the predicted vector
    int overlap;       // wider comparison window on coarse levels
    int subpixel;
    float prevSign;    // previous pair's vectors: +1, -1, 0 = none
    float globalScale; // camera shift A->B on the search level -> pixels of this level; negative for B->A, 0 = do not use
};

struct HudParams {     // tuned per game (Profiles.swift)
    float tolerance;   // a pixel counts as unchanged below this colour step
    float holdDiff;    // an established pixel stays fixed through changes up to this size
    float edgeRate;    // how fast the edge history follows
    float pinEdge;     // edge history from which a pixel is fixed
    int frames;        // unchanged pairs before a pixel is fixed
    int established;
    int holdDecay;
    int cap;
};

struct WarpParams {
    float2 outSize;    // output pixels
    float2 inSize;     // analysis pixels
    float2 gridSize;   // blocks on level 0
    float scale;       // output pixels per analysis pixel
    float t;
    float singleCost;  // no good match above this: use one frame, not a double image
    float cell;        // analysis pixels per vector cell
    float cameraScale; // camera shift on the search level -> analysis pixels
};

struct Stats {
    atomic_uint sad;
    atomic_uint mag;
    atomic_uint diff;
    atomic_uint count;
};
struct StatsRead { uint sad; uint mag; uint diff; uint count; };

static bool isCut(constant StatsRead& s) {
    const float n = max(float(s.count), 1.0f) * 1024.0f;
    const float sad = float(s.sad) / n, diff = float(s.diff) / n;
    return sad > 0.045f && sad > 0.30f * diff;
}

// ---------------------------------------------------------------- pyramid

kernel void lumaCS(texture2d<float, access::sample> frame [[texture(0)]],
                   texture2d<float, access::write> out [[texture(1)]],
                   uint2 id [[thread_position_in_grid]]) {
    const uint2 sz = uint2(out.get_width(), out.get_height());
    if (id.x >= sz.x || id.y >= sz.y) return;
    const float2 inv = 1.0f / float2(sz);
    const float2 c = (float2(id) + 0.5f) * inv;
    const float2 d = inv * 0.25f;
    float3 s = frame.sample(smp, c + float2(-d.x, -d.y), level(0)).rgb;
    s += frame.sample(smp, c + float2(d.x, -d.y), level(0)).rgb;
    s += frame.sample(smp, c + float2(-d.x, d.y), level(0)).rgb;
    s += frame.sample(smp, c + float2(d.x, d.y), level(0)).rgb;
    const float y = dot(s, float3(0.2126f, 0.7152f, 0.0722f)) * 0.25f;
    out.write(float4(y, y, y, 1.0f), id);
}

kernel void downCS(texture2d<float, access::sample> src [[texture(0)]],
                   texture2d<float, access::write> out [[texture(1)]],
                   uint2 id [[thread_position_in_grid]]) {
    const uint2 sz = uint2(out.get_width(), out.get_height());
    if (id.x >= sz.x || id.y >= sz.y) return;
    const float2 uv = (float2(id) * 2.0f + 1.0f) / float2(float(src.get_width()), float(src.get_height()));
    const float y = src.sample(smp, uv, level(0)).x;
    out.write(float4(y, y, y, 1.0f), id);
}

// ---------------------------------------------------------------- motion

static float loadY(texture2d<float, access::read> t, int2 p, int2 m) {
    return t.read(uint2(clamp(p, int2(0), m)), 0).x;
}

// Block difference that tolerates a change of light: a muzzle flash, a lamp, walking out of a cave. A part that is
// the same for the whole block counts only a third on coarse levels and a tenth on the fine one, so the search
// follows the texture and not the brightness.
static float blockSad(texture2d<float, access::read> a, texture2d<float, access::read> b,
                      thread const float* ref, int2 origin, int2 v, int2 m, int overlap) {
    float e[BS * BS];
    float sum = 0.0f, light = 0.0f;
    int c = 0;
    if (overlap > 0) {                         // at most (8 + 2 * 4) / 2 = 8 samples per side
        const int n = BS + 2 * overlap;
        for (int y = 0; y < n; y += 2)
            for (int x = 0; x < n; x += 2) {
                const int2 q = origin + int2(x + ((y >> 1) & 1), y + ((x >> 1) & 1)) - overlap;
                e[c] = loadY(a, q, m) - loadY(b, q + v, m);
                light += e[c++];
            }
    } else {
        for (int y = 0; y < BS; ++y)
            for (int x = 0; x < BS; ++x) {
                e[c] = ref[c] - loadY(b, origin + int2(x, y) + v, m);
                light += e[c++];
            }
    }
    light /= float(c);
    for (int i = 0; i < c; ++i) sum += abs(e[i] - light);
    return sum / float(c) + (overlap > 0 ? 0.35f : 0.1f) * abs(light);
}

// The plain difference, brightness included: tells a new scene from a moving one
static float plainSad(texture2d<float, access::read> b, thread const float* ref, int2 origin, int2 v, int2 m) {
    float sum = 0.0f;
    for (int i = 0; i < BS * BS; ++i) sum += abs(ref[i] - loadY(b, origin + int2(i % BS, i / BS) + v, m));
    return sum / float(BS * BS);
}

// One thread per candidate shift of the whole picture on a 1/8 level. The lowest cost wins.
constant int GX = 48;
constant int GY = 24;
kernel void globalCS(texture2d<float, access::read> from [[texture(0)]],
                     texture2d<float, access::read> to [[texture(1)]],
                     device atomic_uint* best [[buffer(0)]],
                     uint2 id [[thread_position_in_grid]]) {
    const int2 d = int2(id) - int2(GX, GY);
    if (d.x > GX || d.y > GY) return;
    const int2 sz = int2(int(from.get_width()), int(from.get_height()));
    float sum = 0.0f;
    int n = 0;
    for (int y = 0; y < 18; ++y)
        for (int x = 0; x < 32; ++x) {
            const int2 p = int2(float2(sz) * (0.05f + 0.9f * (float2(float(x), float(y)) + 0.5f) / float2(32.0f, 18.0f)));
            const int2 q = p + d;
            if (q.x < 0 || q.y < 0 || q.x >= sz.x || q.y >= sz.y) continue;
            sum += abs(from.read(uint2(p), 0).x - to.read(uint2(q), 0).x);
            ++n;
        }
    if (n < 144) return;
    const float cost = sum / float(n) + 0.0001f * length(float2(d)) / float(GX);
    atomic_fetch_min_explicit(best, (uint(saturate(cost * 0.5f) * 524287.0f) << 13) | (id.y * 97u + id.x), memory_order_relaxed);
}

static int2 toInt(float2 v) { return int2(rint(v)); }

kernel void flowCS(texture2d<float, access::read> from [[texture(0)]],
                   texture2d<float, access::read> to [[texture(1)]],
                   texture2d<float, access::read> coarse [[texture(2)]],
                   texture2d<float, access::read> prev [[texture(3)]],
                   texture2d<float, access::write> flow [[texture(4)]],
                   constant LevelParams& P [[buffer(0)]],
                   constant uint& camera [[buffer(1)]],
                   uint2 id [[thread_position_in_grid]]) {
    if (int(id.x) >= P.grid.x || int(id.y) >= P.grid.y) return;
    const int2 origin = int2(id) * BS;
    const int2 m = P.size - 1;
    float ref[BS * BS];
    for (int y = 0; y < BS; ++y)
        for (int x = 0; x < BS; ++x) ref[y * BS + x] = loadY(from, origin + int2(x, y), m);

    float2 pred = float2(0.0f);
    if (P.hasCoarse != 0)
        pred = coarse.read(uint2(clamp(int2(id) / 2, int2(0), P.coarseGrid - 1)), 0).xy * 2.0f;

    // Standing still first: ties on flat areas then stay at rest
    int2 best = int2(0);
    float bestSad = blockSad(from, to, ref, origin, best, m, P.overlap);
    float bestCost = bestSad + P.lambda * length(pred);

    if (P.hasCoarse != 0) {
        for (int k = 0; k < 9; ++k) {
            const int2 c = clamp(int2(id) / 2 + int2(k % 3 - 1, k / 3 - 1), int2(0), P.coarseGrid - 1);
            const int2 v = toInt(coarse.read(uint2(c), 0).xy * 2.0f);
            if (v.x == best.x && v.y == best.y) continue;
            const float sad = blockSad(from, to, ref, origin, v, m, P.overlap);
            const float cost = sad + P.lambda * length(float2(v) - pred);
            if (cost < bestCost) { bestCost = cost; bestSad = sad; best = v; }
        }
    }
    // The previous pair's motion usually continues
    if (P.prevSign != 0.0f) {
        for (int k = 0; k < 5; ++k) {
            const int2 d = int2(k == 1 ? 1 : (k == 2 ? -1 : 0), k == 3 ? 1 : (k == 4 ? -1 : 0));
            const int2 c = clamp(int2(id) + d, int2(0), P.grid - 1);
            const int2 v = toInt(prev.read(uint2(c), 0).xy * P.prevSign);
            if (v.x == best.x && v.y == best.y) continue;
            const float sad = blockSad(from, to, ref, origin, v, m, P.overlap);
            const float cost = sad + P.lambda * length(float2(v) - pred);
            if (cost < bestCost) { bestCost = cost; bestSad = sad; best = v; }
        }
    }
    if (P.globalScale != 0.0f && camera != 0xFFFFFFFFu && bestSad > 0.0f) {
        const uint g = camera & 0x1FFFu;
        const int2 gv = toInt(float2(float(int(g % 97u) - GX), float(int(g / 97u) - GY)) * P.globalScale);
        const int r = P.hasCoarse != 0 ? 0 : 1;
        for (int j = -r; j <= r; ++j)
            for (int i = -r; i <= r; ++i) {
                const int2 v = gv + int2(i, j);
                const float sad = blockSad(from, to, ref, origin, v, m, P.overlap);
                const float cost = sad + P.lambda * length(float2(v) - pred);
                if (cost < bestCost) { bestCost = cost; bestSad = sad; best = v; }
            }
    }
    const int2 center = best;
    if (bestSad > 0.0f) {
        for (int dy = -P.radius; dy <= P.radius; ++dy)
            for (int dx = -P.radius; dx <= P.radius; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int2 v = center + int2(dx, dy);
                const float sad = blockSad(from, to, ref, origin, v, m, P.overlap);
                const float cost = sad + P.lambda * length(float2(v) - pred);
                if (cost < bestCost) { bestCost = cost; bestSad = sad; best = v; }
            }
    }
    float2 f = float2(best);
    if (P.subpixel != 0 && bestSad > 0.0f) {
        const float l = blockSad(from, to, ref, origin, best + int2(-1, 0), m, P.overlap);
        const float r = blockSad(from, to, ref, origin, best + int2(1, 0), m, P.overlap);
        const float u = blockSad(from, to, ref, origin, best + int2(0, -1), m, P.overlap);
        const float w = blockSad(from, to, ref, origin, best + int2(0, 1), m, P.overlap);
        const float ex = l + r - 2.0f * bestSad, ey = u + w - 2.0f * bestSad;
        if (ex > 1e-6f) f.x += clamp(0.5f * (l - r) / ex, -0.5f, 0.5f);
        if (ey > 1e-6f) f.y += clamp(0.5f * (u - w) / ey, -0.5f, 0.5f);
    }
    flow.write(float4(f.x, f.y, plainSad(to, ref, origin, best, m), bestSad), id);
}

kernel void statsCS(texture2d<float, access::read> flow [[texture(0)]],
                    texture2d<float, access::read> lumaA [[texture(1)]],
                    texture2d<float, access::read> lumaB [[texture(2)]],
                    device Stats& S [[buffer(0)]],
                    uint2 id [[thread_position_in_grid]]) {
    if (id.x >= flow.get_width() || id.y >= flow.get_height()) return;
    const float4 f = flow.read(id, 0);
    const int2 m = int2(int(lumaA.get_width()), int(lumaA.get_height())) - 1;
    float d = 0.0f;
    for (int k = 0; k < 4; ++k) {
        const int2 p = int2(id) * BS + int2(2 + (k & 1) * 4, 2 + (k >> 1) * 4);
        d += abs(loadY(lumaA, p, m) - loadY(lumaB, p, m)) * 0.25f;
    }
    // Where the shapes still match only the light changed: a flash is not a new scene
    if (f.w > 0.03f) atomic_fetch_add_explicit(&S.sad, uint(min(f.z, 1.0f) * 1024.0f), memory_order_relaxed);
    atomic_fetch_add_explicit(&S.mag, uint(min(length(f.xy), 64.0f) * 1024.0f), memory_order_relaxed);
    atomic_fetch_add_explicit(&S.diff, uint(min(d, 1.0f) * 1024.0f), memory_order_relaxed);
    atomic_fetch_add_explicit(&S.count, 1u, memory_order_relaxed);
}

// ---------------------------------------------------------------- fixed screen elements

// What we know about a pixel, packed into 32 bits:
//   bits 0-7    score: unchanged pairs near some detail
//   bits 8-15   age: unchanged pairs, flat areas too
//   bits 16-23  how often it sits on an upright edge that stays while the camera moves
//   bits 24-31  the same for level edges
// An inverted crosshair or a see-through panel changes colour on every turn, but its edges never move.
static int edgeKind(texture2d<float, access::read> a, texture2d<float, access::read> b, int2 q, int2 m) {
    const float2 ga = float2(loadY(a, q + int2(1, 0), m) - loadY(a, q - int2(1, 0), m),
                             loadY(a, q + int2(0, 1), m) - loadY(a, q - int2(0, 1), m));
    const float2 gb = float2(loadY(b, q + int2(1, 0), m) - loadY(b, q - int2(1, 0), m),
                             loadY(b, q + int2(0, 1), m) - loadY(b, q - int2(0, 1), m));
    const float la = length(ga), lb = length(gb);
    if (la < 0.1f || lb < 0.1f || abs(dot(ga, gb)) <= 0.9f * la * lb) return 0;   // either sign: inverted crosshairs flip
    return abs(ga.x) > abs(ga.y) ? 1 : 2;
}

static float follow(uint old, bool hit, float rate) {
    const float e = float(old) + ((hit ? 255.0f : 0.0f) - float(old)) * rate;
    return hit ? ceil(e) : floor(e);
}

kernel void hudCS(texture2d<float, access::sample> A [[texture(0)]],
                  texture2d<float, access::sample> B [[texture(1)]],
                  texture2d<float, access::read> lumaA [[texture(2)]],
                  texture2d<float, access::read> lumaB [[texture(3)]],
                  texture2d<uint, access::read> old [[texture(4)]],
                  texture2d<uint, access::write> out [[texture(5)]],
                  constant StatsRead& S [[buffer(0)]],
                  constant HudParams& H [[buffer(1)]],
                  uint2 id [[thread_position_in_grid]]) {
    if (id.x >= out.get_width() || id.y >= out.get_height()) return;
    if (isCut(S)) {
        out.write(uint4(0u, 0u, 0u, 0u), id);
        return;
    }
    const uint h = old.read(id, 0).x;
    const int score = int(h & 255u);
    uint ex = (h >> 16) & 255u, ey = h >> 24;
    const float moved = float(S.mag) / (max(float(S.count), 1.0f) * 1024.0f);
    const bool moving = moved > 0.5f;
    const int2 p = int2(id);
    const int2 m = int2(int(out.get_width()), int(out.get_height())) - 1;
    const float2 uv = (float2(id) + 0.5f) / float2(float(out.get_width()), float(out.get_height()));
    const float3 d3 = abs(A.sample(smp, uv, level(0)).rgb - B.sample(smp, uv, level(0)).rgb);
    const float d = max(d3.x, max(d3.y, d3.z));
    const bool still = d <= H.tolerance;
    uint age = (h >> 8) & 255u;
    int n = 0;
    const int kind = (moving || (score >= H.established && !still && d <= H.holdDiff)) ? edgeKind(lumaA, lumaB, p, m) : 0;
    if (still) {
        // flat areas (sky, fog) also "do not change": without some detail nearby they are no evidence
        const float l0 = loadY(lumaB, p, m);
        float c = 0.0f;
        for (int k = 0; k < 9; ++k) c = max(c, abs(loadY(lumaB, p + (int2(k % 3, k / 3) - 1) * 2, m) - l0));
        // a still camera proves little: count, but do not fix anything new
        n = c < 0.03f ? 0 : (moving || score >= H.frames ? min(score + 1, H.cap) : score);
        if (d > 0.5f * H.tolerance) age = 0u; else if (moving) age = min(age + 1u, 255u);
    } else {
        age = 0u;
        if (score >= H.established && d <= H.holdDiff && kind != 0) n = max(score - H.holdDecay, 0);
    }
    if (moving) {
        ex = uint(follow(ex, kind == 1, H.edgeRate));
        ey = uint(follow(ey, kind == 2, H.edgeRate));
    } else if (d > H.holdDiff && kind == 0) {
        ex /= 2u;
        ey /= 2u;
    }
    out.write(uint4(uint(n) | (age << 8) | (ex << 16) | (ey << 24), 0u, 0u, 0u), id);
}

static float2 edges(texture2d<uint, access::read> state, int2 q, int2 m) {
    const uint h = state.read(uint2(clamp(q, int2(0), m)), 0).x;
    return float2(float((h >> 16) & 255u), float(h >> 24)) / 255.0f;
}

// Bit 0: keep this pixel in place. Bit 1: flat and unchanged for long (weaker evidence).
kernel void pinCS(texture2d<uint, access::read> state [[texture(0)]],
                  texture2d<uint, access::read> before [[texture(1)]],
                  texture2d<uint, access::write> pin [[texture(2)]],
                  constant HudParams& H [[buffer(0)]],
                  uint2 id [[thread_position_in_grid]]) {
    if (id.x >= pin.get_width() || id.y >= pin.get_height()) return;
    const int2 p = int2(id);
    const int2 m = int2(int(pin.get_width()), int(pin.get_height())) - 1;
    const uint h = state.read(id, 0).x;
    const int age = int((h >> 8) & 255u);
    bool on = int(h & 255u) >= H.frames;
    if (!on) {
        // a fixed pixel is let go only well below the limit: no flicker at the border
        const bool known = id.x < before.get_width() && id.y < before.get_height();
        const float limit = known && (before.read(id, 0).x & 1u) != 0u ? H.pinEdge * 0.75f : H.pinEdge;
        float2 near = float2(0.0f);
        for (int k = 0; k < 9; ++k) {
            const float2 e = edges(state, p + int2(k % 3, k / 3) - 1, m);
            near = float2(max(near.x, e.x), max(near.y, e.y));
        }
        if (near.x >= limit || near.y >= limit) {
            // both kinds close together: a shape fixed to the screen, not a long line like the horizon
            float2 far = float2(0.0f);
            for (int j = -6; j <= 6; ++j)
                for (int i = -6; i <= 6; ++i) {
                    const float2 e = edges(state, p + int2(i, j), m);
                    far = float2(max(far.x, e.x), max(far.y, e.y));
                }
            on = (near.x >= limit && far.y >= limit) || (near.y >= limit && far.x >= limit);
        }
    }
    if (!on && age >= H.frames) {            // inside of letters
        int hits = 0;
        for (int k = 0; k < 4; ++k) {
            const int2 v = k == 0 ? int2(-2, 0) : (k == 1 ? int2(2, 0) : (k == 2 ? int2(0, -2) : int2(0, 2)));
            hits += int(state.read(uint2(clamp(p + v, int2(0), m)), 0).x & 255u) >= H.frames ? 1 : 0;
        }
        on = hits >= 2;
    }
    pin.write(uint4((on ? 1u : 0u) | (age >= max(8, H.frames) ? 2u : 0u), 0u, 0u, 0u), id);
}

// Keeps what we know when the analysis size changes
kernel void rescaleCS(texture2d<uint, access::read> old [[texture(0)]],
                      texture2d<uint, access::write> out [[texture(1)]],
                      uint2 id [[thread_position_in_grid]]) {
    if (id.x >= out.get_width() || id.y >= out.get_height()) return;
    const float2 k = float2(float(old.get_width()), float(old.get_height())) / float2(float(out.get_width()), float(out.get_height()));
    out.write(uint4(old.read(uint2((float2(id) + 0.5f) * k), 0).x, 0u, 0u, 0u), id);
}

static bool pinned(texture2d<uint, access::read> pin, float2 q) {
    if (q.x < 0.0f || q.y < 0.0f || q.x >= float(pin.get_width()) || q.y >= float(pin.get_height())) return false;
    return (pin.read(uint2(q), 0).x & 1u) != 0u;
}

// Enclosed by fixed pixels on all four sides: an inventory slot, a button
static bool insideHud(texture2d<uint, access::read> pin, float2 q) {
    if (!pinned(pin, q + float2(-8.0f, 0.0f)) && !pinned(pin, q + float2(8.0f, 0.0f)) &&
        !pinned(pin, q + float2(0.0f, -8.0f)) && !pinned(pin, q + float2(0.0f, 8.0f))) return false;
    for (int s = 0; s < 4; ++s) {
        const float2 dir = float2(s == 0 ? -1.0f : (s == 1 ? 1.0f : 0.0f), s == 2 ? -1.0f : (s == 3 ? 1.0f : 0.0f));
        bool hit = false;
        for (int k = 1; k <= 8 && !hit; ++k) hit = pinned(pin, q + dir * (3.0f * float(k)));
        if (!hit) return false;
    }
    return true;
}

// ---------------------------------------------------------------- choosing the vector

static bool outside(float2 q, float2 size) {
    return q.x < 0.5f || q.y < 0.5f || q.x > size.x - 0.5f || q.y > size.y - 0.5f;
}

static float matchCost(texture2d<float, access::sample> a, texture2d<float, access::sample> b,
                       float2 p, float2 v, float2 inv) {
    const float2 pa = p - 0.5f * v, pb = p + 0.5f * v;
    float c = 0.0f;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i) {
            const float2 d = float2(float(i), float(j)) * 2.0f;
            c += abs(a.sample(smp, (pa + d) * inv, level(0)).x - b.sample(smp, (pb + d) * inv, level(0)).x);
        }
    return c * (5.0f / 9.0f);
}

struct Pick { float2 v; float cost; };

static void tryVector(texture2d<float, access::sample> a, texture2d<float, access::sample> b,
                      texture2d<uint, access::read> pin, float2 p, float2 v, float2 size, thread Pick& best) {
    if (best.cost <= 0.002f) return;
    if (best.cost < 1e8f && abs(v.x - best.v.x) < 0.01f && abs(v.y - best.v.y) < 0.01f) return;
    float c = matchCost(a, b, p, v, 1.0f / size);
    const bool oa = outside(p - 0.5f * v, size), ob = outside(p + 0.5f * v, size);
    if (oa && ob) c += 1.0f;
    else if (oa || ob) c = 0.55f;           // cannot be checked: better than a bad match, worse than a good one
    if (c >= best.cost) return;
    if (pinned(pin, p - 0.5f * v) && pinned(pin, p + 0.5f * v)) c += 1.0f;
    if (c < best.cost) { best.v = v; best.cost = c; }
}

constant float BORDER = 0.1f;    // cost of a border vector taken from further inside

kernel void selectCS(texture2d<float, access::sample> lumaA [[texture(0)]],
                     texture2d<float, access::sample> lumaB [[texture(1)]],
                     texture2d<float, access::sample> flowAB [[texture(2)]],
                     texture2d<float, access::sample> flowBA [[texture(3)]],
                     texture2d<uint, access::read> pin [[texture(4)]],
                     texture2d<float, access::write> out [[texture(5)]],
                     constant WarpParams& P [[buffer(0)]],
                     constant uint& camera [[buffer(1)]],
                     uint2 id [[thread_position_in_grid]]) {
    if (id.x >= out.get_width() || id.y >= out.get_height()) return;
    const float2 p = (float2(id) + 0.5f) * P.cell;
    const float2 inv = 1.0f / (P.gridSize * float(BS));
    Pick best;
    best.v = float2(0.0f);
    best.cost = 1e9f;
    tryVector(lumaA, lumaB, pin, p, flowAB.sample(smp, p * inv, level(0)).xy, P.inSize, best);
    tryVector(lumaA, lumaB, pin, p, -flowBA.sample(smp, p * inv, level(0)).xy, P.inSize, best);
    if (best.cost > 0.002f) {
        if (best.cost > 0.015f && dot(best.v, best.v) > 16.0f) {   // fast motion: look where the vector points
            const float2 s = best.v;
            tryVector(lumaA, lumaB, pin, p, flowAB.sample(smp, (p - 0.5f * s) * inv, level(0)).xy, P.inSize, best);
            tryVector(lumaA, lumaB, pin, p, -flowBA.sample(smp, (p + 0.5f * s) * inv, level(0)).xy, P.inSize, best);
        }
        const float2 g = 1.0f / P.gridSize;
        const float2 c0 = floor(p / float(BS)) + 0.5f;             // block centres: sampling there reads one block
        for (int j = -1; j <= 1; ++j)
            for (int i = -1; i <= 1; ++i) {
                const float2 uv = (c0 + float2(float(i), float(j))) * g;
                tryVector(lumaA, lumaB, pin, p, flowAB.sample(smp, uv, level(0)).xy, P.inSize, best);
                tryVector(lumaA, lumaB, pin, p, -flowBA.sample(smp, uv, level(0)).xy, P.inSize, best);
            }
    }
    // A fast turn: near the border one frame no longer shows this place, so nothing there can be matched and the
    // best match is a chance hit. Use the motion found further inside, where both frames still show the picture.
    if (best.cost > 0.03f && camera != 0xFFFFFFFFu) {
        const uint g = camera & 0x1FFFu;
        const float2 turn = abs(float2(float(int(g % 97u) - GX), float(int(g / 97u) - GY))) * P.cameraScale;
        const float2 margin = min(turn + 1.5f * float(BS), P.inSize * 0.5f);
        const float2 q = clamp(p, margin, P.inSize - margin);
        if (max(turn.x, turn.y) > 4.0f && (q.x != p.x || q.y != p.y)) {
            const float2 uv = (floor(q / float(BS)) + 0.5f) / P.gridSize;
            for (int k = 0; k < 2; ++k) {
                const float2 v = k == 0 ? flowAB.sample(smp, uv, level(0)).xy : -flowBA.sample(smp, uv, level(0)).xy;
                const bool oa = outside(p - 0.5f * v, P.inSize), ob = outside(p + 0.5f * v, P.inSize);
                if (oa != ob && best.cost > BORDER) { best.v = v; best.cost = BORDER; }
                else if (!oa && !ob) tryVector(lumaA, lumaB, pin, p, v, P.inSize, best);
            }
        }
    }
    out.write(float4(best.v.x, best.v.y, min(best.cost, 100.0f), 0.0f), id);
}

kernel void medianCS(texture2d<float, access::sample> lumaA [[texture(0)]],
                     texture2d<float, access::sample> lumaB [[texture(1)]],
                     texture2d<float, access::read> in [[texture(2)]],
                     texture2d<float, access::write> out [[texture(3)]],
                     constant WarpParams& P [[buffer(0)]],
                     uint2 id [[thread_position_in_grid]]) {
    const uint w = out.get_width(), h = out.get_height();
    if (id.x >= w || id.y >= h) return;
    float4 r = in.read(id, 0);
    if (id.x > 0u && id.y > 0u && id.x + 1u < w && id.y + 1u < h) {
        float2 v[9];
        for (int k = 0; k < 9; ++k) v[k] = in.read(uint2(int2(id) + int2(k % 3 - 1, k / 3 - 1)), 0).xy;
        float best = 1e30f;
        int bi = 4;
        for (int i = 0; i < 9; ++i) {
            float d = 0.0f;
            for (int j = 0; j < 9; ++j) d += abs(v[i].x - v[j].x) + abs(v[i].y - v[j].y);
            if (d < best) { best = d; bi = i; }
        }
        if (bi != 4) {
            const float c = matchCost(lumaA, lumaB, (float2(id) + 0.5f) * P.cell, v[bi], 1.0f / P.inSize);
            if (c <= r.z * 2.0f + 0.01f) r = float4(v[bi].x, v[bi].y, c, 0.0f);
        }
    }
    out.write(r, id);
}

// ---------------------------------------------------------------- the picture for moment T

struct VOut { float4 pos [[position]]; };

vertex VOut fullVS(uint vid [[vertex_id]]) {
    VOut o;
    o.pos = float4(vid == 1u ? 3.0f : -1.0f, vid == 2u ? 3.0f : -1.0f, 0.0f, 1.0f);
    return o;
}

static float maxDiff(float4 a, float4 b) {
    const float3 d = abs(a.rgb - b.rgb);
    return max(d.x, max(d.y, d.z));
}

// Half an output pixel of room: when the analysis is smaller than the picture, the outermost row of a picture that
// does not move is still inside
static bool gone(float2 q, float2 inSize, float2 outSize) {
    const float2 m = 0.49f * inSize / outSize;
    return q.x < m.x || q.y < m.y || q.x > inSize.x - m.x || q.y > inSize.y - m.y;
}

fragment float4 warpFS(VOut in [[stage_in]],
                       texture2d<float, access::sample> A [[texture(0)]],
                       texture2d<float, access::sample> B [[texture(1)]],
                       texture2d<float, access::read> vectors [[texture(2)]],
                       texture2d<uint, access::read> pin [[texture(3)]],
                       texture2d<float, access::sample> lumaA [[texture(4)]],
                       constant WarpParams& P [[buffer(0)]],
                       constant StatsRead& S [[buffer(1)]]) {
    const float2 p = in.pos.xy;
    const float2 inv = 1.0f / P.outSize;
    const float4 a0 = A.sample(smp, p * inv, level(0)), b0 = B.sample(smp, p * inv, level(0));
    if (P.t <= 0.001f) return a0;
    if (P.t >= 0.999f) return b0;
    const float4 nearest = P.t < 0.5f ? a0 : b0;
    if (isCut(S)) return nearest;

    const float2 u = p * (P.inSize / P.outSize);
    const bool same = maxDiff(a0, b0) <= 2.0f / 255.0f;
    const uint flags = pin.read(min(uint2(u), uint2(pin.get_width() - 1u, pin.get_height() - 1u)), 0).x;
    const bool fixedHere = (flags & 1u) != 0u || insideHud(pin, u);
    if (same && (fixedHere || (flags & 2u) != 0u)) return b0;

    const uint2 cell = min(uint2(u / P.cell), uint2(vectors.get_width() - 1u, vectors.get_height() - 1u));
    const float4 q = vectors.read(cell, 0);
    const float2 pa = u - P.t * q.xy, pb = u + (1.0f - P.t) * q.xy;
    const float4 cA = A.sample(smp, pa / P.inSize, level(0));
    const float4 cB = B.sample(smp, pb / P.inSize, level(0));

    // A side that left the screen, or that shows a fixed element there, is not usable
    const bool na = gone(pa, P.inSize, P.outSize) || pinned(pin, pa);
    const bool nb = gone(pb, P.inSize, P.outSize) || pinned(pin, pb);
    const float apart = maxDiff(cA, cB);
    if (fixedHere) {
        // between thin letters and in see-through slots the world still moves: let it, if both frames agree
        if (apart < 0.035f && !na && !nb && q.z < 0.12f) return mix(cA, cB, P.t);
        return mix(a0, b0, P.t);
    }
    if (same && (pinned(pin, pa) || pinned(pin, pb))) return b0;
    if (na && nb) return mix(a0, b0, P.t);
    if (na) return cB;
    if (nb) return cA;

    // Lean toward the nearer real frame: less blur than an even mix of two warped pictures
    float wB = P.t < 0.5f ? 0.5f * pow(2.0f * P.t, 1.4f) : 1.0f - 0.5f * pow(2.0f - 2.0f * P.t, 1.4f);
    // No good match (small fast things): ease to one frame. Judged against local detail — leaves and
    // gravel leave a high cost even with the right vector.
    const float2 li = 1.0f / P.inSize;
    const float y = lumaA.sample(smp, pa * li, level(0)).x;
    float tex = abs(lumaA.sample(smp, (pa + float2(2.0f, 0.0f)) * li, level(0)).x - y);
    tex += abs(lumaA.sample(smp, (pa - float2(2.0f, 0.0f)) * li, level(0)).x - y);
    tex += abs(lumaA.sample(smp, (pa + float2(0.0f, 2.0f)) * li, level(0)).x - y);
    tex += abs(lumaA.sample(smp, (pa - float2(0.0f, 2.0f)) * li, level(0)).x - y);
    const float cost = q.z / (1.0f + 5.0f * tex);
    wB = mix(wB, P.t < 0.5f ? 0.0f : 1.0f, saturate((cost - 0.5f * P.singleCost) / P.singleCost));
    return mix(cA, cB, wB);
}

// ---------------------------------------------------------------- picture enhancement

struct EnhanceParams {   // each 0..1, all 0 gives the picture back unchanged
    float sharpness;
    float vibrance;
    float contrast;
    float shadows;
};

static float3 pixelAt(texture2d<float, access::read> t, int2 p) {
    const int2 m = int2(int(t.get_width()), int(t.get_height())) - 1;
    return t.read(uint2(clamp(p, int2(0), m)), 0).rgb;
}

fragment float4 enhanceFS(VOut in [[stage_in]],
                          texture2d<float, access::read> picture [[texture(0)]],
                          constant EnhanceParams& P [[buffer(0)]]) {
    const int2 p = int2(in.pos.xy);
    const float3 weights = float3(0.2126f, 0.7152f, 0.0722f);
    const float3 zero = float3(0.0f, 0.0f, 0.0f), one = float3(1.0f, 1.0f, 1.0f);
    float3 c = pixelAt(picture, p);
    const float alpha = picture.read(uint2(p), 0).w;     // round window corners stay see-through
    if (P.sharpness > 0.0f) {
        // Less where the picture already has strong edges, so that no halos appear (the idea behind AMD's CAS)
        const float3 b = pixelAt(picture, p + int2(0, -1)), d = pixelAt(picture, p + int2(-1, 0));
        const float3 f = pixelAt(picture, p + int2(1, 0)), h = pixelAt(picture, p + int2(0, 1));
        const float3 lo = min(c, min(min(b, d), min(f, h))), hi = max(c, max(max(b, d), max(f, h)));
        const float3 room = clamp(min(lo, one - hi) / max(hi, one / 255.0f), zero, one);
        const float3 w = sqrt(room) * (-0.2f * P.sharpness);
        c = clamp((c + w * (b + d + f + h)) / (one + 4.0f * w), zero, one);
    }
    if (P.shadows > 0.0f) {
        const float y = dot(c, weights), y1 = max(y, 1.0f / 255.0f);
        const float g = 1.0f - 0.45f * P.shadows * (1.0f - y) * (1.0f - y);
        c = clamp(c * min(pow(y1, g) / y1, 4.0f), zero, one);
    }
    if (P.contrast > 0.0f) c = c + (c * c * (3.0f - 2.0f * c) - c) * (0.6f * P.contrast);
    if (P.vibrance > 0.0f) {
        const float l = dot(c, weights);
        const float s = max(c.x, max(c.y, c.z)) - min(c.x, min(c.y, c.z));
        c = clamp(l + (c - l) * (1.0f + 0.9f * P.vibrance * (1.0f - s)), zero, one);
    }
    return float4(min(c.x, alpha), min(c.y, alpha), min(c.z, alpha), alpha);
}
