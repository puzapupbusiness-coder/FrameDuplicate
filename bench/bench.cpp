// CPU port of FrameBoost/ElmujaFGen optical-flow interpolation, for measuring quality changes.
// Mirrors shaders/Pyramid.hlsl, FlowSearch.hlsl, HudMask.hlsl, Interpolate.hlsl.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>
#include <algorithm>

#include <atomic>
static std::atomic<long long> g_flowTaps{0}, g_interpTaps{0};
struct Opt {
    int skipOut = 0; int band = 0; int hudSmart = 0; int qmed = 0; float qmedTol = 1.2f; float wsharp = 0, tnorm = 0; int selHalf = 0; float hudGrad = 0; float good = 0.002f; int cr = 0; int temporal = 0; float selLambda = 0; int oracle = 0; int pen = 1; float penCost = 0.1f; int hudSide = 0; int inwardS = 0; float soft = 0; int roi = 0; float edgeG = 0.1f, edgeR = 0.3f; int hudPre = 0; int hudEst = 40; float hudHold = 0.2f; int gcand = 0; int inward = 0; float edgeCost = 0.55f; float fbc = 0;
    int subpixel = 0;      // 1: half/quarter pixel refinement on level 0
    int median = 0;        // 1: 3x3 vector median on level-0 flow
    int cand9 = 0;         // 1: 3x3 neighbour blocks as candidates in interpolation
    int crossR = 0;        // 0: cross radius 1.5 (original); else wider cost window
    int occl = 0;          // 1: occlusion-aware weights
    float lambda = 0.002f;
    int fineRadius = 1, midRadius = 2, coarseRadius = 4;
    int overlap = 0;       // 1: SAD on a 12x12 window around each 8x8 block
    int medianAll = 0;     // median on every level
    int smoothOut = 0;
    int ovMaxLevel = -1, ovMin = 0;
    int q8 = 0;
    int flowScale = 1;   // 2: search stops at level 1 (half resolution), then upsample to the level-0 grid
    int dedupe = 0;
    int edge = 0;    // 1: candidates that sample outside the frame are penalised, colour from the inside side
    float single = 0; // >0: if the best match cost is above this, take the colour from one frame only
    int border = 16;
    int noBA = 0;    // 1: compute only A->B, use its negation for B->A
    int global = 0;  // 1: global motion candidate (camera turns)
    int quad = 0;   // pick the vector once per 2x2 pixels
    float fb = 0;          // >0: fall back toward plain blend when the match cost exceeds fb
};
static Opt O;

struct ImgF { int w = 0, h = 0, c = 1; std::vector<float> p;
    ImgF() {}
    ImgF(int W, int H, int C) : w(W), h(H), c(C), p(size_t(W) * H * C, 0.f) {}
    float& at(int x, int y, int k = 0) { return p[(size_t(y) * w + x) * c + k]; }
    float at(int x, int y, int k = 0) const { return p[(size_t(y) * w + x) * c + k]; }
    float load(int x, int y, int k = 0) const { x = std::clamp(x, 0, w - 1); y = std::clamp(y, 0, h - 1); return at(x, y, k); }
    // D3D linear sampler, clamp, uv in texel units * size (we pass texel-space coordinate = uv*size)
    float sampleT(float tx, float ty, int k = 0) const {
        float x = tx - 0.5f, y = ty - 0.5f;
        int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
        float fx = x - x0, fy = y - y0;
        float a = load(x0, y0, k), b = load(x0 + 1, y0, k), cc = load(x0, y0 + 1, k), d = load(x0 + 1, y0 + 1, k);
        return (a * (1 - fx) + b * fx) * (1 - fy) + (cc * (1 - fx) + d * fx) * fy;
    }
    // Catmull-Rom (sharper resampling)
    float sampleCR(float tx, float ty, int k = 0) const {
        float x = tx - 0.5f, y = ty - 0.5f;
        int x0 = (int)std::floor(x), y0 = (int)std::floor(y);
        float fx = x - x0, fy = y - y0;
        auto w = [](float t, float* o) {
            float t2 = t * t, t3 = t2 * t;
            o[0] = -0.5f * t3 + t2 - 0.5f * t; o[1] = 1.5f * t3 - 2.5f * t2 + 1; o[2] = -1.5f * t3 + 2 * t2 + 0.5f * t; o[3] = 0.5f * t3 - 0.5f * t2;
        };
        float wx[4], wy[4]; w(fx, wx); w(fy, wy);
        float s = 0;
        for (int j = 0; j < 4; j++) { float r = 0; for (int i = 0; i < 4; i++) r += wx[i] * load(x0 - 1 + i, y0 - 1 + j, k); s += wy[j] * r; }
        return std::clamp(s, 0.f, 255.f);
    }
};

static int Groups(int n, int g) { return (n + g - 1) / g; }

struct Level { int w, h, gw, gh; };
struct Pyr { std::vector<ImgF> l; };

static ImgF Luma(const ImgF& rgb) {
    ImgF o(rgb.w, rgb.h, 1);
    for (int y = 0; y < rgb.h; y++) for (int x = 0; x < rgb.w; x++)
        o.at(x, y) = (0.299f * rgb.at(x, y, 0) + 0.587f * rgb.at(x, y, 1) + 0.114f * rgb.at(x, y, 2));
    if (O.q8) for (auto& v : o.p) v = std::round(v);
    return o;
}
static thread_local std::vector<Level> g_levels;
static void MakeLevels(int W, int H) {
    g_levels.clear();
    int w = W, h = H;
    while ((int)g_levels.size() < 6) {
        g_levels.push_back({w, h, Groups(w, 8), Groups(h, 8)});
        int nw = (w + 1) / 2, nh = (h + 1) / 2;
        if (Groups(nw, 8) < 4 || Groups(nh, 8) < 4) break;
        w = nw; h = nh;
    }
}
static thread_local std::vector<Level> t_levels;
static Pyr BuildPyr(const ImgF& rgb, int W, int H) {
    MakeLevels(W, H); t_levels = g_levels;
    Pyr p;
    p.l.push_back(Luma(rgb));
    for (size_t i = 1; i < g_levels.size(); i++) {
        const ImgF& s = p.l.back();
        ImgF d(g_levels[i].w, g_levels[i].h, 1);
        for (int y = 0; y < d.h; y++) for (int x = 0; x < d.w; x++) {
            int sx = x * 2, sy = y * 2;
            auto L = [&](int a, int b) { return s.at(std::min(a, s.w - 1), std::min(b, s.h - 1)); };
            d.at(x, y) = 0.25f * (L(sx, sy) + L(sx + 1, sy) + L(sx, sy + 1) + L(sx + 1, sy + 1));
            if (O.q8) d.at(x, y) = std::round(d.at(x, y));
        }
        p.l.push_back(d);
    }
    return p;
}

// flow image: c=3 (vx, vy, err)
static thread_local int t_level = 0;
static float BlockSadF(const ImgF& from, const ImgF& to, int ox, int oy, float vx, float vy) {
    float sum = 0; int n = 0;
    int ov = ((O.ovMaxLevel < 0 || t_level <= O.ovMaxLevel) && t_level >= O.ovMin) ? O.overlap : 0;
    int b0 = -ov, b1 = 8 + ov;
    bool frac = (vx != std::floor(vx)) || (vy != std::floor(vy));
    for (int y = b0; y < b1; y++) for (int x = b0; x < b1; x++) {
        if (O.skipOut) {
            float tx = ox + x + vx, ty = oy + y + vy;
            if (ox + x < 0 || oy + y < 0 || ox + x >= from.w || oy + y >= from.h || tx < 0 || ty < 0 || tx > to.w - 1 || ty > to.h - 1) continue;
        }
        float r = from.load(ox + x, oy + y);
        float t = frac ? to.sampleT(ox + x + vx + 0.5f, oy + y + vy + 0.5f) : to.load(ox + x + (int)vx, oy + y + (int)vy);
        sum += std::fabs(r - t); n++;
    }
    g_flowTaps += n;
    if (O.skipOut) { int tot = (b1 - b0) * (b1 - b0); return n >= tot * O.skipOut / 8 ? sum / n / 255.f : 1e3f; }
    return sum / n / 255.f;
}

static void VecMedian(ImgF& f) {
    ImgF o = f;
    for (int y = 0; y < f.h; y++) for (int x = 0; x < f.w; x++) {
        // vector median: candidate minimising sum of L1 distances to the 3x3 neighbours
        float bx = 0, by = 0, bd = 1e30f, be = 0;
        for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
            int cx = std::clamp(x + i, 0, f.w - 1), cy = std::clamp(y + j, 0, f.h - 1);
            float vx = f.at(cx, cy, 0), vy = f.at(cx, cy, 1);
            float dsum = 0;
            for (int jj = -1; jj <= 1; jj++) for (int ii = -1; ii <= 1; ii++) {
                int qx = std::clamp(x + ii, 0, f.w - 1), qy = std::clamp(y + jj, 0, f.h - 1);
                dsum += std::fabs(vx - f.at(qx, qy, 0)) + std::fabs(vy - f.at(qx, qy, 1));
            }
            if (dsum < bd) { bd = dsum; bx = vx; by = vy; be = f.at(cx, cy, 2); }
        }
        o.at(x, y, 0) = bx; o.at(x, y, 1) = by; o.at(x, y, 2) = (bx == f.at(x, y, 0) && by == f.at(x, y, 1)) ? f.at(x, y, 2) : be;
    }
    f = o;
}

// Global (camera) motion: exhaustive search on a 1/8 level using sparse sample points, refine on 1/4.
static void GlobalMotion(const Pyr& from, const Pyr& to, float* gx, float* gy) {
    int L = (int)g_levels.size();
    int lc = std::min(3, L - 1);
    const ImgF& f = from.l[lc]; const ImgF& t = to.l[lc];
    const int R = 48;
    // sample grid: 48 x 27 points in the central 90% of the image
    float best = 1e30f; int bx = 0, by = 0;
    for (int vy = -R / 2; vy <= R / 2; vy++)
        for (int vx = -R; vx <= R; vx++) {
            double sum = 0; int n = 0;
            for (int j = 0; j < 27; j++) for (int i = 0; i < 48; i++) {
                int x = int(f.w * (0.05f + 0.9f * (i + 0.5f) / 48)), y = int(f.h * (0.05f + 0.9f * (j + 0.5f) / 27));
                int x2 = x + vx, y2 = y + vy;
                if (x2 < 0 || y2 < 0 || x2 >= t.w || y2 >= t.h) continue;
                sum += std::fabs(f.at(x, y) - t.at(x2, y2)); n++;
            }
            if (n < 300) continue;
            float c = float(sum / n) + 0.02f * std::hypot(vx, vy) / R;
            if (c < best) { best = c; bx = vx; by = vy; }
        }
    *gx = bx * float(1 << lc); *gy = by * float(1 << lc);
}

static thread_local float t_gx = 0, t_gy = 0;
static thread_local const std::vector<ImgF>* t_prev = nullptr; static thread_local float t_prevSign = 1;
static std::vector<ImgF> ComputeFlow(const Pyr& from, const Pyr& to) {
    float gmx = 0, gmy = 0;
    if (O.global) GlobalMotion(from, to, &gmx, &gmy);
    t_gx = gmx; t_gy = gmy;
    int L = (int)g_levels.size();
    std::vector<ImgF> flow(L);
    const int startL = O.flowScale == 2 ? 1 : 0;
    for (int l = L - 1; l >= startL; l--) {
        const Level& lv = g_levels[l];
        t_level = l;
        ImgF f(lv.gw, lv.gh, 3);
        bool hasCoarse = l + 1 < L;
        int radius = !hasCoarse ? O.coarseRadius : (l == 0 ? O.fineRadius : O.midRadius);
        for (int gy = 0; gy < lv.gh; gy++) for (int gx = 0; gx < lv.gw; gx++) {
            int ox = gx * 8, oy = gy * 8;
            float px = 0, py = 0; int bx = 0, by = 0; float bestCost = 1e9f, bestSad = 1;
            if (hasCoarse) {
                const ImgF& c = flow[l + 1];
                int pgx = gx >> 1, pgy = gy >> 1;
                px = c.load(pgx, pgy, 0) * 2; py = c.load(pgx, pgy, 1) * 2;
                for (int i = 0; i < (O.global ? 11 : 10); i++) {
                    int vx = 0, vy = 0;
                    if (i == 10) { vx = (int)std::lround(gmx / (1 << l)); vy = (int)std::lround(gmy / (1 << l)); }
                    else if (i < 9) {
                        int dx = 0, dy = 0;
                        if (i > 0) { unsigned k = i - 1; dx = int(k % 3) - 1; dy = int(k / 3) - 1; }
                        vx = (int)std::lround(c.load(pgx + dx, pgy + dy, 0) * 2);
                        vy = (int)std::lround(c.load(pgx + dx, pgy + dy, 1) * 2);
                    }
                    float sad = BlockSadF(from.l[l], to.l[l], ox, oy, vx, vy);
                    float cost = sad + O.lambda * std::hypot(vx - px, vy - py);
                    if (cost < bestCost) { bestCost = cost; bestSad = sad; bx = vx; by = vy; }
                }
            }
            if (t_prev && O.temporal && (int)t_prev->size() > l && (*t_prev)[l].w == lv.gw) {
                const ImgF& pf = (*t_prev)[l];
                for (int k = 0; k < (O.temporal == 2 ? 5 : 1); k++) {
                    int qx = gx + (k == 1) - (k == 2), qy = gy + (k == 3) - (k == 4);
                    int vx = (int)std::lround(pf.load(qx, qy, 0) * t_prevSign), vy = (int)std::lround(pf.load(qx, qy, 1) * t_prevSign);
                    float sad = BlockSadF(from.l[l], to.l[l], ox, oy, vx, vy);
                    float cost = sad + O.lambda * std::hypot(vx - px, vy - py);
                    if (cost < bestCost) { bestCost = cost; bestSad = sad; bx = vx; by = vy; }
                }
            }
            if (hasCoarse && O.inwardS) {
                const ImgF& c = flow[l + 1];
                int pgx = gx >> 1, pgy = gy >> 1;
                int sx = pgx < O.inwardS ? 1 : (pgx >= c.w - O.inwardS ? -1 : 0);
                int sy = pgy < O.inwardS ? 1 : (pgy >= c.h - O.inwardS ? -1 : 0);
                if (sx || sy) for (int k = 1; k <= 3; k++) {
                    int qx = pgx + sx * k * O.inwardS, qy = pgy + sy * k * O.inwardS;
                    int rx = pgx + sx * 2 * k * O.inwardS, ry = pgy + sy * 2 * k * O.inwardS;
                    int vx = (int)std::lround((2 * c.load(qx, qy, 0) - c.load(rx, ry, 0)) * 2), vy = (int)std::lround((2 * c.load(qx, qy, 1) - c.load(rx, ry, 1)) * 2);
                    float sad = BlockSadF(from.l[l], to.l[l], ox, oy, vx, vy);
                    float cost = sad + O.lambda * std::hypot(vx - px, vy - py);
                    if (cost < bestCost) { bestCost = cost; bestSad = sad; bx = vx; by = vy; }
                }
            }
            if (!hasCoarse && O.global) {
                int vx = (int)std::lround(gmx / (1 << l)), vy = (int)std::lround(gmy / (1 << l));
                for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
                    float sad = BlockSadF(from.l[l], to.l[l], ox, oy, vx + dx, vy + dy);
                    float cost = sad + O.lambda * std::hypot(vx + dx - px, vy + dy - py);
                    if (cost < bestCost) { bestCost = cost; bestSad = sad; bx = vx + dx; by = vy + dy; }
                }
            }
            int cx = bx, cy = by;
            for (int dy = -radius; dy <= radius; dy++) for (int dx = -radius; dx <= radius; dx++) {
                int vx = cx + dx, vy = cy + dy;
                float sad = BlockSadF(from.l[l], to.l[l], ox, oy, vx, vy);
                float cost = sad + O.lambda * std::hypot(vx - px, vy - py);
                if (cost < bestCost) { bestCost = cost; bestSad = sad; bx = vx; by = vy; }
            }
            float fx = bx, fy = by;
            if (O.subpixel == 2 && l == startL) {
                float c0 = BlockSadF(from.l[l], to.l[l], ox, oy, bx, by);
                float xl = BlockSadF(from.l[l], to.l[l], ox, oy, bx - 1, by), xr = BlockSadF(from.l[l], to.l[l], ox, oy, bx + 1, by);
                float yu = BlockSadF(from.l[l], to.l[l], ox, oy, bx, by - 1), yd = BlockSadF(from.l[l], to.l[l], ox, oy, bx, by + 1);
                float dx = xl + xr - 2 * c0, dy = yu + yd - 2 * c0;
                if (dx > 1e-6f) fx += std::clamp(0.5f * (xl - xr) / dx, -0.5f, 0.5f);
                if (dy > 1e-6f) fy += std::clamp(0.5f * (yu - yd) / dy, -0.5f, 0.5f);
            }
            if (O.subpixel == 1 && l == startL) {
                // half then quarter pixel refinement with bilinear SAD
                float step = 0.5f;
                for (int it = 0; it < 2; it++, step *= 0.5f) {
                    float cbx = fx, cby = fy;
                    for (int dy = -1; dy <= 1; dy++) for (int dx = -1; dx <= 1; dx++) {
                        if (!dx && !dy) continue;
                        float vx = cbx + dx * step, vy = cby + dy * step;
                        float sad = BlockSadF(from.l[l], to.l[l], ox, oy, vx, vy);
                        float cost = sad + O.lambda * std::hypot(vx - px, vy - py);
                        if (cost < bestCost) { bestCost = cost; bestSad = sad; fx = vx; fy = vy; }
                    }
                }
            }
            f.at(gx, gy, 0) = fx; f.at(gx, gy, 1) = fy; f.at(gx, gy, 2) = bestSad;
        }
        if (O.medianAll || (O.median && l == startL)) VecMedian(f);
        flow[l] = f;
    }
    if (startL == 1) {
        // bilinear upsample of level-1 vectors (x2) onto the level-0 block grid
        const Level& l0 = g_levels[0];
        const ImgF& c = flow[1];
        ImgF f(l0.gw, l0.gh, 3);
        for (int gy = 0; gy < l0.gh; gy++) for (int gx = 0; gx < l0.gw; gx++) {
            float tx = (gx + 0.5f) * 0.5f, ty = (gy + 0.5f) * 0.5f;   // texel coordinate in the level-1 grid
            f.at(gx, gy, 0) = c.sampleT(tx, ty, 0) * 2;
            f.at(gx, gy, 1) = c.sampleT(tx, ty, 1) * 2;
            f.at(gx, gy, 2) = c.load(gx >> 1, gy >> 1, 2);
        }
        flow[0] = f;
    }
    return flow;
}

static float Lum(const ImgF& im, int x, int y) {
    x = std::clamp(x, 0, im.w - 1); y = std::clamp(y, 0, im.h - 1);
    return 0.299f * im.at(x, y, 0) + 0.587f * im.at(x, y, 1) + 0.114f * im.at(x, y, 2);
}
// a pixel on an edge that stays in place while its colours change (text or border of a see-through HUD)
static bool StableEdge(const ImgF& a, const ImgF& b, int x, int y) {
    float ax = Lum(a, x + 1, y) - Lum(a, x - 1, y), ay = Lum(a, x, y + 1) - Lum(a, x, y - 1);
    float bx = Lum(b, x + 1, y) - Lum(b, x - 1, y), by = Lum(b, x, y + 1) - Lum(b, x, y - 1);
    float ga = std::hypot(ax, ay), gb = std::hypot(bx, by);
    if (ga < O.edgeG * 255.f || gb < O.edgeG * 255.f) return false;
    return std::hypot(ax - bx, ay - by) < O.edgeR * std::max(ga, gb);
}
static void UpdateHud(std::vector<unsigned>& cnt, const ImgF& a, const ImgF& b) {
    std::vector<float> g;
    if (O.hudGrad > 0) {  // max local contrast in a 5x5 neighbourhood
        std::vector<float> g1(size_t(a.w) * a.h);
        for (int y = 0; y < a.h; y++) for (int x = 0; x < a.w; x++)
            g1[size_t(y) * a.w + x] = std::max(std::fabs(Lum(a, x + 1, y) - Lum(a, x - 1, y)), std::fabs(Lum(a, x, y + 1) - Lum(a, x, y - 1)));
        g.assign(g1.size(), 0);
        for (int y = 0; y < a.h; y++) for (int x = 0; x < a.w; x++) {
            float m = 0;
            for (int j = -2; j <= 2; j += 2) for (int i = -2; i <= 2; i += 2) {
                int xx = std::clamp(x + i, 0, a.w - 1), yy = std::clamp(y + j, 0, a.h - 1);
                m = std::max(m, g1[size_t(yy) * a.w + xx]);
            }
            g[size_t(y) * a.w + x] = m;
        }
    }
    for (int i = 0; i < a.w * a.h; i++) {
        float d = 0;
        for (int k = 0; k < 3; k++) d = std::max(d, std::fabs(a.p[i * 3 + k] - b.p[i * 3 + k]));
        if (O.hudGrad > 0 && g[i] < O.hudGrad && d <= 1.5f) { cnt[i] = 0; continue; }
        if (!O.hudSmart) { cnt[i] = d <= 1.5f ? std::min(cnt[i] + 1, 255u) : 0; continue; }
        unsigned s = cnt[i];
        if (d <= 1.5f) cnt[i] = std::min(s + 1, 96u);
        else if (s >= (unsigned)O.hudEst && d <= O.hudHold * 255.f && StableEdge(a, b, i % a.w, i / a.w)) cnt[i] = s > 4 ? s - 4 : 0;
        else cnt[i] = 0;
    }
}

struct Ctx { const ImgF *A, *B; const ImgF *LA, *LB; const ImgF *FAB, *FBA; const std::vector<unsigned>* hud; float T; float gx = 0, gy = 0; };

static bool IsHud(const Ctx& c, float qx, float qy) {
    int x = (int)qx, y = (int)qy;  // HLSL float->int truncation
    if (x < 0 || y < 0 || x >= c.A->w || y >= c.A->h) return false;
    return (*c.hud)[size_t(y) * c.A->w + x] >= 6;
}
static float Cost(const Ctx& c, float px, float py, float vx, float vy) {
    g_interpTaps += O.crossR ? 9 : 5;
    float pax = px - c.T * vx, pay = py - c.T * vy, pbx = px + (1 - c.T) * vx, pby = py + (1 - c.T) * vy;
    float s = 0;
    if (O.crossR == 0) {
        static const float d[5][2] = {{0, 0}, {-1.5f, 0}, {1.5f, 0}, {0, -1.5f}, {0, 1.5f}};
        for (auto& o : d) s += std::fabs(c.LA->sampleT(pax + o[0], pay + o[1]) - c.LB->sampleT(pbx + o[0], pby + o[1])) / 255.f;
    } else {
        // 3x3 at spacing crossR (9 taps) scaled to 5-tap units
        float r = (float)O.crossR;
        for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++)
            s += std::fabs(c.LA->sampleT(pax + i * r, pay + j * r) - c.LB->sampleT(pbx + i * r, pby + j * r)) / 255.f;
        s *= 5.f / 9.f;
    }
    return s;
}
static thread_local float t_sx = 0, t_sy = 0;  // smooth vector at this pixel (selection prior)
static void Try(const Ctx& c, float px, float py, float vx, float vy, float& bx, float& by, float& bc) {
    if (bc <= O.good) return;
    if (O.dedupe && bc < 1e8f && std::fabs(vx - bx) < 0.01f && std::fabs(vy - by) < 0.01f) return;
    float cc = Cost(c, px, py, vx, vy);
    if (O.selLambda > 0) cc += O.selLambda * std::hypot(vx - t_sx, vy - t_sy);
    if (O.edge) {
        const float W = (float)c.A->w, H = (float)c.A->h;
        auto out = [&](float x, float y) { return x < 0.5f || y < 0.5f || x > W - 0.5f || y > H - 0.5f; };
        const bool oa = out(px - c.T * vx, py - c.T * vy), ob = out(px + (1 - c.T) * vx, py + (1 - c.T) * vy);
        if (oa && ob) cc += 1.0f;
        else if (oa || ob) cc = O.edgeCost;   // can't verify the match: treat as mediocre
    }
    if (cc >= bc) return;
    {
        bool ha = IsHud(c, px - c.T * vx, py - c.T * vy), hb = IsHud(c, px + (1 - c.T) * vx, py + (1 - c.T) * vy);
        if (O.pen == 1 ? (ha || hb) : O.pen == 2 ? (ha && hb) : O.pen == 3 ? ((ha || hb) && cc > O.penCost) : false) cc += 1.0f;
    }
    if (cc < bc) { bc = cc; bx = vx; by = vy; }
}


static ImgF Oracle(const ImgF& A, const ImgF& B, const ImgF& R, float T, int range, ImgF* vecs) {
    ImgF out(A.w, A.h, 3);
    int gw = (A.w + 7) / 8, gh = (A.h + 7) / 8;
    *vecs = ImgF(gw, gh, 2);
    for (int gy = 0; gy < gh; gy++) for (int gx = 0; gx < gw; gx++) {
        float best = 1e30f; int bvx = 0, bvy = 0;
        for (int vy = -range / 2; vy <= range / 2; vy++) for (int vx = -range; vx <= range; vx++) {
            float e = 0;
            for (int y = gy * 8; y < std::min(A.h, gy * 8 + 8); y += 2) for (int x = gx * 8; x < std::min(A.w, gx * 8 + 8); x += 2) {
                float px = x + 0.5f, py = y + 0.5f;
                for (int k = 0; k < 3; k++) {
                    float v = (1 - T) * A.sampleT(px - T * vx, py - T * vy, k) + T * B.sampleT(px + (1 - T) * vx, py + (1 - T) * vy, k);
                    e += std::fabs(v - R.at(x, y, k));
                }
            }
            if (e < best) { best = e; bvx = vx; bvy = vy; }
        }
        vecs->at(gx, gy, 0) = bvx; vecs->at(gx, gy, 1) = bvy;
        for (int y = gy * 8; y < std::min(A.h, gy * 8 + 8); y++) for (int x = gx * 8; x < std::min(A.w, gx * 8 + 8); x++) {
            float px = x + 0.5f, py = y + 0.5f;
            for (int k = 0; k < 3; k++)
                out.at(x, y, k) = (1 - T) * A.sampleT(px - T * bvx, py - T * bvy, k) + T * B.sampleT(px + (1 - T) * bvx, py + (1 - T) * bvy, k);
        }
    }
    return out;
}
static ImgF Interpolate(const Ctx& c) {
    Ctx cs = c; if (O.selHalf) cs.T = 0.5f;
    const ImgF& A = *c.A; const ImgF& B = *c.B;
    ImgF out(A.w, A.h, 3);
    int gw = c.FAB->w, gh = c.FAB->h;
    auto selectAt = [&](float px, float py, float& bx, float& by, float& bc) {
        bx = 0; by = 0; bc = 1e9f;
        // flow sampled bilinearly: texel coordinate = p/8
        float fx = px / 8.f, fy = py / 8.f;
        t_sx = 0.5f * (c.FAB->sampleT(fx, fy, 0) - c.FBA->sampleT(fx, fy, 0)); t_sy = 0.5f * (c.FAB->sampleT(fx, fy, 1) - c.FBA->sampleT(fx, fy, 1));
        Try(cs, px, py, c.FAB->sampleT(fx, fy, 0), c.FAB->sampleT(fx, fy, 1), bx, by, bc);
        Try(cs, px, py, -c.FBA->sampleT(fx, fy, 0), -c.FBA->sampleT(fx, fy, 1), bx, by, bc);
        float gxf = px / 8.f - 0.5f, gyf = py / 8.f - 0.5f;
        int g0x = (int)std::floor(gxf), g0y = (int)std::floor(gyf);
        if (O.cand9 == 2) {
            // nearest block and its 8 neighbours (block centre grid round instead of floor)
            int cxg = (int)std::floor(px / 8.f), cyg = (int)std::floor(py / 8.f);
            for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
                int bxg = std::clamp(cxg + i, 0, gw - 1), byg = std::clamp(cyg + j, 0, gh - 1);
                Try(cs, px, py, c.FAB->at(bxg, byg, 0), c.FAB->at(bxg, byg, 1), bx, by, bc);
                Try(cs, px, py, -c.FBA->at(bxg, byg, 0), -c.FBA->at(bxg, byg, 1), bx, by, bc);
            }
        } else if (O.cand9 == 3) {
            // the 4 nearest blocks of both flows + the 4 next-ring blocks of A->B on the diagonal side
            for (int i = 0; i < 4; i++) {
                int bxg = std::clamp(g0x + (i & 1), 0, gw - 1), byg = std::clamp(g0y + (i >> 1), 0, gh - 1);
                Try(cs, px, py, c.FAB->at(bxg, byg, 0), c.FAB->at(bxg, byg, 1), bx, by, bc);
                Try(cs, px, py, -c.FBA->at(bxg, byg, 0), -c.FBA->at(bxg, byg, 1), bx, by, bc);
            }
            const int ox[4] = {-1, 2, -1, 2}, oy[4] = {-1, -1, 2, 2};
            for (int i = 0; i < 4; i++) {
                int bxg = std::clamp(g0x + ox[i], 0, gw - 1), byg = std::clamp(g0y + oy[i], 0, gh - 1);
                Try(cs, px, py, c.FAB->at(bxg, byg, 0), c.FAB->at(bxg, byg, 1), bx, by, bc);
            }
        } else if (O.cand9) {
            for (int j = -1; j <= 2; j++) for (int i = -1; i <= 2; i++) {
                int bxg = std::clamp(g0x + i, 0, gw - 1), byg = std::clamp(g0y + j, 0, gh - 1);
                Try(cs, px, py, c.FAB->at(bxg, byg, 0), c.FAB->at(bxg, byg, 1), bx, by, bc);
                Try(cs, px, py, -c.FBA->at(bxg, byg, 0), -c.FBA->at(bxg, byg, 1), bx, by, bc);
            }
        } else {
            for (int i = 0; i < 4; i++) {
                int bxg = std::clamp(g0x + (i & 1), 0, gw - 1), byg = std::clamp(g0y + (i >> 1), 0, gh - 1);
                Try(cs, px, py, c.FAB->at(bxg, byg, 0), c.FAB->at(bxg, byg, 1), bx, by, bc);
                Try(cs, px, py, -c.FBA->at(bxg, byg, 0), -c.FBA->at(bxg, byg, 1), bx, by, bc);
            }
        }
        if (O.gcand) Try(cs, px, py, c.gx, c.gy, bx, by, bc);
        if (O.inward) {
            int ix = g0x, iy = g0y;
            if (g0x < O.inward) ix = O.inward; else if (g0x > gw - 1 - O.inward) ix = gw - 1 - O.inward;
            if (g0y < O.inward) iy = O.inward; else if (g0y > gh - 1 - O.inward) iy = gh - 1 - O.inward;
            if (ix != g0x || iy != g0y) {
                ix = std::clamp(ix, 0, gw - 1); iy = std::clamp(iy, 0, gh - 1);
                Try(cs, px, py, c.FAB->at(ix, iy, 0), c.FAB->at(ix, iy, 1), bx, by, bc);
                Try(cs, px, py, -c.FBA->at(ix, iy, 0), -c.FBA->at(ix, iy, 1), bx, by, bc);
            }
        }
    };
    // per-quad selection, optionally a 3x3 vector median of the chosen vectors
    int qw = (A.w + 1) / 2, qh = (A.h + 1) / 2;
    std::vector<float> QX, QY, QC;
    if (O.quad) {
        QX.resize(size_t(qw) * qh); QY = QX; QC = QX;
        for (int qy = 0; qy < qh; qy++) for (int qx = 0; qx < qw; qx++) {
            float bx, by, bc; selectAt(qx * 2 + 1.0f, qy * 2 + 1.0f, bx, by, bc);
            size_t i = size_t(qy) * qw + qx; QX[i] = bx; QY[i] = by; QC[i] = bc;
        }
        if (O.qmed) {
            std::vector<float> NX = QX, NY = QY, NC = QC;
            for (int qy = 1; qy < qh - 1; qy++) for (int qx = 1; qx < qw - 1; qx++) {
                float best = 1e30f; int bi = -1;
                for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) {
                    size_t k = size_t(qy + j) * qw + qx + i; float d = 0;
                    for (int jj = -1; jj <= 1; jj++) for (int ii = -1; ii <= 1; ii++) {
                        size_t m = size_t(qy + jj) * qw + qx + ii; d += std::fabs(QX[k] - QX[m]) + std::fabs(QY[k] - QY[m]);
                    }
                    if (d < best) { best = d; bi = (int)k; }
                }
                size_t i0 = size_t(qy) * qw + qx;
                float px = qx * 2 + 1.0f, py = qy * 2 + 1.0f;
                float cm = Cost(cs, px, py, QX[bi], QY[bi]);
                if (cm <= QC[i0] * O.qmedTol + 0.01f) { NX[i0] = QX[bi]; NY[i0] = QY[bi]; NC[i0] = cm; }
            }
            QX.swap(NX); QY.swap(NY); QC.swap(NC);
        }
    }
    for (int y = 0; y < A.h; y++) for (int x = 0; x < A.w; x++) {
        float px = x + 0.5f, py = y + 0.5f;
        if (IsHud(c, px, py)) { for (int k = 0; k < 3; k++) out.at(x, y, k) = A.at(x, y, k) * (1 - c.T) + B.at(x, y, k) * c.T; continue; }
        float bx, by, bc;
        if (O.quad) { size_t i = size_t(y / 2) * qw + x / 2; bx = QX[i]; by = QY[i]; bc = QC[i]; }
        else selectAt(px, py, bx, by, bc);
        if (O.quad) { px = x + 0.5f; py = y + 0.5f; }
        float ax = px - c.T * bx, ay = py - c.T * by, qx = px + (1 - c.T) * bx, qy = py + (1 - c.T) * by;
        float wB = c.T;
        if (O.occl) {
            // per-side local match error: compare each side's sample with the other side's
            // block flow error at the landing points (high error => that side is occluded)
            float eA = c.FAB->sampleT(ax / 8.f, ay / 8.f, 2), eB = c.FBA->sampleT(qx / 8.f, qy / 8.f, 2);
            float wa = (1 - c.T) / (eA + 0.01f), wb = c.T / (eB + 0.01f);
            float mix = bc > 0.15f ? 1.f : bc / 0.15f;   // only when the pixel match is poor
            wB = c.T * (1 - mix) + (wb / (wa + wb)) * mix;
        }
        if (O.fbc > 0) {
            // forward-backward consistency at the two landing points: the side whose own flow agrees
            // with the chosen vector sees this surface; the other is likely occluded
            float vax = c.FAB->sampleT(ax / 8.f, ay / 8.f, 0), vay = c.FAB->sampleT(ax / 8.f, ay / 8.f, 1);
            float vbx = c.FBA->sampleT(qx / 8.f, qy / 8.f, 0), vby = c.FBA->sampleT(qx / 8.f, qy / 8.f, 1);
            float eA = std::hypot(vax - bx, vay - by), eB = std::hypot(vbx + bx, vby + by);
            float d = eA - eB;  // >0: A side inconsistent
            float k = std::clamp((std::fabs(d) - O.fbc) / O.fbc, 0.f, 1.f);
            if (k > 0) wB = wB + ((d > 0 ? 1.f : 0.f) - wB) * k;
        }
        if (O.edge) {
            const float W = (float)A.w, H = (float)A.h;
            auto out = [&](float x, float y) { return x < 0.5f || y < 0.5f || x > W - 0.5f || y > H - 0.5f; };
            const bool oa = out(ax, ay), ob = out(qx, qy);
            if (oa && !ob) wB = 1.f; else if (ob && !oa) wB = 0.f;
            else if (O.hudSide) { bool ha = IsHud(c, ax, ay), hb = IsHud(c, qx, qy); if (ha && !hb) wB = 1.f; else if (hb && !ha) wB = 0.f; }
        }
        if (O.wsharp > 0 && wB == c.T && c.T < 1) {
            wB = c.T < 0.5f ? 0.5f * std::pow(2 * c.T, O.wsharp) : 1 - 0.5f * std::pow(2 - 2 * c.T, O.wsharp);
        }
        float bce = bc;
        if (O.tnorm > 0 && bc < 1e8f) {
            const ImgF& LA = *c.LA;
            float l0 = LA.sampleT(ax, ay), tex = 0;
            static const float dd[4][2] = {{-2, 0}, {2, 0}, {0, -2}, {0, 2}};
            for (auto& o : dd) tex += std::fabs(LA.sampleT(ax + o[0], ay + o[1]) - l0) / 255.f;
            bce = bc / (1 + O.tnorm * tex);
        }
        if (O.soft > 0 && O.single > 0 && bc < 1e8f) {
            float k = std::clamp((bce - O.single * (1 - O.soft)) / (2 * O.single * O.soft), 0.f, 1.f);
            wB = wB + (((c.T < 0.5f) ? 0.f : 1.f) - wB) * k;
        } else if (O.single > 0 && bc > O.single && bc < 1e8f) wB = c.T < 0.5f ? 0.f : 1.f;
        float fbm = 0;
        if (O.fb > 0) fbm = std::clamp((bc - O.fb) / O.fb, 0.f, 1.f);
        for (int k = 0; k < 3; k++) {
            float a = O.cr ? A.sampleCR(ax, ay, k) : A.sampleT(ax, ay, k), b = O.cr ? B.sampleCR(qx, qy, k) : B.sampleT(qx, qy, k);
            float v = a * (1 - wB) + b * wB;
            if (fbm > 0) v = v * (1 - fbm) + (A.at(x, y, k) * (1 - c.T) + B.at(x, y, k) * c.T) * fbm;
            out.at(x, y, k) = v;
        }
    }
    return out;
}

static double Psnr(const ImgF& a, const ImgF& b, int border = 16) {
    double se = 0; long n = 0;
    for (int y = border; y < a.h - border; y++) for (int x = border; x < a.w - border; x++) {
        if (O.roi && !(y >= 440 && y < 520 && x >= 40 && x < 420)) continue;
        if (O.band > 0 && x >= O.band && y >= O.band && x < a.w - O.band && y < a.h - O.band) continue;
        for (int k = 0; k < 3; k++) { double d = a.at(x, y, k) - b.at(x, y, k); se += d * d; n++; }
    }
    double mse = se / n;
    return mse <= 1e-9 ? 99 : 10 * std::log10(255.0 * 255.0 / mse);
}

static int g_mask = 7;
static std::vector<ImgF> LoadSeq(const char* path, int* mask) {
    FILE* f = fopen(path, "rb");
    int hdr[4]; if (fread(hdr, 4, 4, f) != 4) exit(1);
    *mask = hdr[3];
    std::vector<ImgF> v;
    std::vector<unsigned char> buf(size_t(hdr[1]) * hdr[2] * 3);
    for (int i = 0; i < hdr[0]; i++) {
        if (fread(buf.data(), 1, buf.size(), f) != buf.size()) exit(1);
        ImgF im(hdr[2], hdr[1], 3);
        for (size_t j = 0; j < buf.size(); j++) im.p[j] = buf[j];
        v.push_back(im);
    }
    fclose(f);
    return v;
}
static void SavePPM(const ImgF& im, const std::string& path) {
    FILE* f = fopen(path.c_str(), "wb");
    fprintf(f, "P6\n%d %d\n255\n", im.w, im.h);
    for (float v : im.p) { unsigned char c = (unsigned char)std::clamp(std::lround(v), 0L, 255L); fwrite(&c, 1, 1, f); }
    fclose(f);
}

int main(int argc, char** argv) {
    // args: key=value options, then sequence files
    std::vector<std::string> seqs; bool dump = false, baselines = false, verbose = false;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto eq = a.find('=');
        if (eq == std::string::npos) {
            if (a == "dump") dump = true; else if (a == "baselines") baselines = true; else if (a == "v") verbose = true; else seqs.push_back(a);
            continue;
        }
        std::string k = a.substr(0, eq); float v = atof(a.substr(eq + 1).c_str());
        if (k == "subpixel") O.subpixel = v; else if (k == "median") O.median = v; else if (k == "cand9") O.cand9 = v;
        else if (k == "crossR") O.crossR = v; else if (k == "occl") O.occl = v; else if (k == "lambda") O.lambda = v;
        else if (k == "fine") O.fineRadius = v; else if (k == "mid") O.midRadius = v; else if (k == "coarse") O.coarseRadius = v;
        else if (k == "overlap") O.overlap = v; else if (k == "fb") O.fb = v; else if (k == "ovl") O.ovMaxLevel = v; else if (k == "ovmin") O.ovMin = v; else if (k == "q8") O.q8 = v; else if (k == "fs") O.flowScale = v; else if (k == "dedupe") O.dedupe = v; else if (k == "quad") O.quad = v; else if (k == "global") O.global = v; else if (k == "noBA") O.noBA = v; else if (k == "edge") O.edge = v; else if (k == "single") O.single = v; else if (k == "border") O.border = v; else if (k == "medianAll") O.medianAll = v; else if (k == "skipOut") O.skipOut = v; else if (k == "band") O.band = v; else if (k == "edgeCost") O.edgeCost = v; else if (k == "gcand") O.gcand = v; else if (k == "hudSmart") O.hudSmart = v; else if (k == "qmed") O.qmed = v; else if (k == "qmedTol") O.qmedTol = v; else if (k == "wsharp") O.wsharp = v; else if (k == "tnorm") O.tnorm = v; else if (k == "selHalf") O.selHalf = v; else if (k == "hudGrad") O.hudGrad = v; else if (k == "good") O.good = v; else if (k == "cr") O.cr = v; else if (k == "temporal") O.temporal = v; else if (k == "selLambda") O.selLambda = v; else if (k == "oracle") O.oracle = v; else if (k == "pen") O.pen = v; else if (k == "penCost") O.penCost = v; else if (k == "hudSide") O.hudSide = v; else if (k == "inwardS") O.inwardS = v; else if (k == "soft") O.soft = v; else if (k == "roi") O.roi = v; else if (k == "edgeG") O.edgeG = v; else if (k == "edgeR") O.edgeR = v; else if (k == "hudPre") O.hudPre = v; else if (k == "hudEst") O.hudEst = v; else if (k == "hudHold") O.hudHold = v; else if (k == "inward") O.inward = v; else if (k == "fbc") O.fbc = v;
    }
    std::vector<std::string> lines(seqs.size());
    std::vector<double> sums(seqs.size(), 0); std::vector<int> cnts(seqs.size(), 0);
    #pragma omp parallel for schedule(dynamic)
    for (size_t si = 0; si < seqs.size(); si++) {
        const std::string& s = seqs[si];
        int mask = 7;
        auto fr = LoadSeq(s.c_str(), &mask);
        int W = fr[0].w, H = fr[0].h;
        std::vector<unsigned> hud(size_t(W) * H, 0);
        for (int i = 0; i < O.hudPre; i++) UpdateHud(hud, fr[0], fr[0]);
        for (int i = 0; i + 1 <= 10; i++) UpdateHud(hud, fr[i], fr[i + 1]);
        const ImgF& A = fr[9]; const ImgF& B = fr[10];
        Pyr pa = BuildPyr(A, W, H), pb = BuildPyr(B, W, H);
        std::vector<ImgF> prevFlow;
        if (O.temporal) { Pyr p8 = BuildPyr(fr[8], W, H); prevFlow = ComputeFlow(p8, pa); t_prev = &prevFlow; t_prevSign = 1; }
        auto fab = ComputeFlow(pa, pb); float GX = t_gx, GY = t_gy;
        t_prevSign = -1;
        auto fba = O.noBA ? fab : ComputeFlow(pb, pa);
        t_prev = nullptr;
        if (O.noBA) for (auto& lv : fba) for (size_t q = 0; q < lv.p.size(); q += 3) { lv.p[q] = -lv.p[q]; lv.p[q + 1] = -lv.p[q + 1]; }
        float Ts[3] = {0.5f, 1.f / 3, 2.f / 3}; int refIdx[3] = {11, 12, 13};
        char buf[400]; std::string nm = s.substr(s.rfind('/') + 1);
        std::string line = nm;
        {   // scene-cut decision as in SceneCut.hlsl
            int bad = 0; double errSum = 0; int nb = fab[0].w * fab[0].h;
            for (int i = 0; i < nb; i++) { float e = std::min(fab[0].p[i * 3 + 2], fba[0].p[i * 3 + 2]); if (e > 0.10f) bad++; errSum += e; }
            bool cut = bad > 0.35 * nb && errSum / nb > 0.05;
            snprintf(buf, sizeof buf, " [bad %.0f%%%s]", 100.0 * bad / nb, cut ? " CUT" : ""); line += buf;
        }
        for (int t = 0; t < 3; t++) {
            if (!(mask & (1 << t))) continue;
            Ctx c{&A, &B, &pa.l[0], &pb.l[0], &fab[0], &fba[0], &hud, Ts[t], GX, GY};
            ImgF out = Interpolate(c);
            if (O.oracle && t == 0) {
                ImgF vv; ImgF orc = Oracle(A, B, fr[refIdx[t]], Ts[t], O.oracle, &vv);
                double po = Psnr(orc, fr[refIdx[t]], O.border);
                // per-block: where is ours much worse than the oracle
                int worse = 0, nb = 0; double lossSum = 0;
                for (int gy = 2; gy < vv.h - 2; gy++) for (int gx = 2; gx < vv.w - 2; gx++) {
                    double eo = 0, eu = 0;
                    for (int y = gy * 8; y < gy * 8 + 8; y++) for (int x = gx * 8; x < gx * 8 + 8; x++) for (int k = 0; k < 3; k++) {
                        double r = fr[refIdx[t]].at(x, y, k); eo += std::fabs(orc.at(x, y, k) - r); eu += std::fabs(out.at(x, y, k) - r);
                    }
                    nb++; if (eu > eo * 2 + 8 * 8 * 3 * 3) { worse++; lossSum += eu - eo; }
                }
                snprintf(buf, sizeof buf, " [oracle %.2f, ours-bad blocks %.1f%%]", po, 100.0 * worse / nb); line += buf;
                if (dump) { SavePPM(orc, "dump/" + nm + ".oracle.ppm"); }
            }
            double p = Psnr(out, fr[refIdx[t]], O.border);
            snprintf(buf, sizeof buf, "  T%d %.2f", t, p); line += buf;
            sums[si] += p; cnts[si]++;
            if (dump && t == (mask & 1 ? 0 : 1)) SavePPM(out, "dump/" + nm + ".ppm");
            if (dump && t == 0) {
                printf("%s global %.1f %.1f\n", nm.c_str(), GX, GY);
                for (int gy = fab[0].h / 2 + 10; gy < fab[0].h / 2 + 12; gy++) {
                    for (int gx = 0; gx < 8; gx++) printf(" AB(%.0f,%.0f)", fab[0].at(gx, gy, 0), fab[0].at(gx, gy, 1));
                    printf(" ...");
                    for (int gx = fab[0].w / 2; gx < fab[0].w / 2 + 3; gx++) printf(" AB(%.0f,%.0f)", fab[0].at(gx, gy, 0), fab[0].at(gx, gy, 1));
                    printf("\n");
                    for (int gx = 0; gx < 8; gx++) printf(" BA(%.0f,%.0f)", fba[0].at(gx, gy, 0), fba[0].at(gx, gy, 1));
                    printf("\n");
                }
            }
        }
        if (baselines) {
            int t = mask & 1 ? 0 : 1; float T = Ts[t];
            ImgF bl(W, H, 3); for (size_t j = 0; j < bl.p.size(); j++) bl.p[j] = (1 - T) * A.p[j] + T * B.p[j];
            snprintf(buf, sizeof buf, "   | blend %.2f repeat %.2f", Psnr(bl, fr[refIdx[t]]), Psnr(T < 0.5f ? A : B, fr[refIdx[t]])); line += buf;
        }
        lines[si] = line;
    }
    double sum = 0, vsum = 0; int n = 0, vn = 0;
    for (size_t i = 0; i < seqs.size(); i++) {
        if (verbose) printf("%s\n", lines[i].c_str());
        bool real = seqs[i].find("vseq") != std::string::npos;
        (real ? vsum : sum) += sums[i]; (real ? vn : n) += cnts[i];
    }
    printf("synthetic %.3f   real %.3f   flowTaps %.1fM  interpTaps %.1fM\n", n ? sum / n : 0, vn ? vsum / vn : 0, g_flowTaps / 1e6, g_interpTaps / 1e6);
}
