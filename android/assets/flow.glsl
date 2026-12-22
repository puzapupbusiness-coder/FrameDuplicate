layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform sampler2D from;
layout(binding = 1) uniform sampler2D to;
layout(binding = 2) uniform sampler2D coarse;
layout(binding = 3) uniform sampler2D prev;
layout(binding = 0, rgba16f) writeonly uniform image2D flow;
layout(std140, binding = 0) uniform StatsRead { uvec4 stats; uint camera; };
uniform ivec2 size;         // level size in pixels
uniform ivec2 grid;         // blocks
uniform ivec2 coarseGrid;
uniform int radius;
uniform int hasCoarse;
uniform float lambda;       // cost of leaving the predicted vector
uniform int overlap;        // 4: wider comparison window on coarse levels, 0: the block itself
uniform int subpixel;
uniform float prevSign;     // previous pair's vectors: +1, -1, 0 = none
uniform float globalScale;  // camera shift on the search level -> pixels of this level; negative for B->A, 0 = do not use

vec4 own[16];               // the block in `from`, 2x2 pixels per entry
vec4 wide[16];              // the wider window in `from`
vec2 invSize;
ivec2 last;

vec4 quad(sampler2D t, ivec2 p) { return textureGather(t, (vec2(p) + 1.0) * invSize); }

ivec2 spread(int k) {       // 64 samples spread over 16x16 pixels
    int x = (k & 7) * 2, y = (k >> 3) * 2;
    return ivec2(x + ((y >> 1) & 1), y + ((x >> 1) & 1)) - 4;
}

// A part of the difference that is the same for the whole block is a change of light: it counts only a little
float blockSad(ivec2 origin, ivec2 v) {
    vec4 e[16];
    float light = 0.0, sum = 0.0;
    if (overlap > 0) {
        for (int i = 0; i < 16; ++i) {
            ivec2 o = origin + v;
            e[i] = wide[i] - vec4(loadY(to, o + spread(i * 4), last), loadY(to, o + spread(i * 4 + 1), last),
                                  loadY(to, o + spread(i * 4 + 2), last), loadY(to, o + spread(i * 4 + 3), last));
            light += dot(e[i], vec4(1.0));
        }
    } else {
        for (int i = 0; i < 16; ++i) {
            e[i] = own[i] - quad(to, origin + ivec2(i & 3, i >> 2) * 2 + v);
            light += dot(e[i], vec4(1.0));
        }
    }
    light /= 64.0;
    for (int i = 0; i < 16; ++i) sum += dot(abs(e[i] - light), vec4(1.0));
    return sum / 64.0 + (overlap > 0 ? 0.35 : 0.1) * abs(light);
}

float plainSad(ivec2 origin, ivec2 v) {
    float sum = 0.0;
    for (int i = 0; i < 16; ++i) sum += dot(abs(own[i] - quad(to, origin + ivec2(i & 3, i >> 2) * 2 + v)), vec4(1.0));
    return sum / 64.0;
}

ivec2 best;
float bestSad, bestCost;
vec2 pred;

void attempt(ivec2 origin, ivec2 v) {
    float sad = blockSad(origin, v);
    float cost = sad + lambda * length(vec2(v) - pred);
    if (cost < bestCost) {
        bestCost = cost;
        bestSad = sad;
        best = v;
    }
}

ivec2 toInt(vec2 v) { return ivec2(roundEven(v)); }

void main() {
    ivec2 id = ivec2(gl_GlobalInvocationID.xy);
    if (id.x >= grid.x || id.y >= grid.y) return;
    ivec2 origin = id * BS;
    last = size - 1;
    invSize = 1.0 / vec2(size);
    for (int i = 0; i < 16; ++i) {
        own[i] = quad(from, origin + ivec2(i & 3, i >> 2) * 2);
        if (overlap > 0)
            wide[i] = vec4(loadY(from, origin + spread(i * 4), last), loadY(from, origin + spread(i * 4 + 1), last),
                           loadY(from, origin + spread(i * 4 + 2), last), loadY(from, origin + spread(i * 4 + 3), last));
    }

    pred = vec2(0.0);
    if (hasCoarse != 0) pred = texelFetch(coarse, clamp(id / 2, ivec2(0), coarseGrid - 1), 0).xy * 2.0;

    // Standing still first: ties on flat areas then stay at rest
    best = ivec2(0);
    bestSad = blockSad(origin, best);
    bestCost = bestSad + lambda * length(pred);

    if (hasCoarse != 0) {
        for (int k = 0; k < 9; ++k) {
            ivec2 c = clamp(id / 2 + ivec2(k % 3 - 1, k / 3 - 1), ivec2(0), coarseGrid - 1);
            ivec2 v = toInt(texelFetch(coarse, c, 0).xy * 2.0);
            if (v != best) attempt(origin, v);
        }
    }
    // The previous pair's motion usually continues
    if (prevSign != 0.0) {
        for (int k = 0; k < 5; ++k) {
            ivec2 d = ivec2(k == 1 ? 1 : (k == 2 ? -1 : 0), k == 3 ? 1 : (k == 4 ? -1 : 0));
            ivec2 v = toInt(texelFetch(prev, clamp(id + d, ivec2(0), grid - 1), 0).xy * prevSign);
            if (v != best) attempt(origin, v);
        }
    }
    if (globalScale != 0.0 && camera != 0xFFFFFFFFu && bestSad > 0.0) {
        uint g = camera & 0x1FFFu;
        ivec2 gv = toInt(vec2(float(int(g % 97u) - GX), float(int(g / 97u) - GY)) * globalScale);
        int r = hasCoarse != 0 ? 0 : 1;
        for (int j = -r; j <= r; ++j)
            for (int i = -r; i <= r; ++i) attempt(origin, gv + ivec2(i, j));
    }
    ivec2 center = best;
    if (bestSad > 0.0) {
        for (int dy = -radius; dy <= radius; ++dy)
            for (int dx = -radius; dx <= radius; ++dx)
                if (dx != 0 || dy != 0) attempt(origin, center + ivec2(dx, dy));
    }
    vec2 f = vec2(best);
    if (subpixel != 0 && bestSad > 0.0) {
        float side[4];
        for (int k = 0; k < 4; ++k) side[k] = blockSad(origin, best + (k < 2 ? ivec2(k * 2 - 1, 0) : ivec2(0, k * 2 - 5)));
        float ex = side[0] + side[1] - 2.0 * bestSad, ey = side[2] + side[3] - 2.0 * bestSad;
        if (ex > 1e-6) f.x += clamp(0.5 * (side[0] - side[1]) / ex, -0.5, 0.5);
        if (ey > 1e-6) f.y += clamp(0.5 * (side[2] - side[3]) / ey, -0.5, 0.5);
    }
    imageStore(flow, id, vec4(f, plainSad(origin, best), bestSad));
}
