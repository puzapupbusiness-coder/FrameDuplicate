// What we know about a pixel, packed into 32 bits: see Shaders.metal, hudCS
layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform sampler2D A;
layout(binding = 1) uniform sampler2D B;
layout(binding = 2) uniform sampler2D lumaA;
layout(binding = 3) uniform sampler2D lumaB;
layout(binding = 4) uniform usampler2D old;
layout(binding = 0, r32ui) writeonly uniform uimage2D outState;
layout(std140, binding = 0) uniform StatsRead { uvec4 stats; uint camera; };
uniform float tolerance;
uniform float holdDiff;
uniform float edgeRate;
uniform int frames;
uniform int established;
uniform int holdDecay;
uniform int cap;

vec2 slope(sampler2D t, ivec2 q, ivec2 m) {
    return vec2(loadY(t, q + ivec2(1, 0), m) - loadY(t, q - ivec2(1, 0), m), loadY(t, q + ivec2(0, 1), m) - loadY(t, q - ivec2(0, 1), m));
}

int edgeKind(ivec2 q, ivec2 m) {
    vec2 ga = slope(lumaA, q, m), gb = slope(lumaB, q, m);
    float la = length(ga), lb = length(gb);
    if (la < 0.1 || lb < 0.1 || abs(dot(ga, gb)) <= 0.9 * la * lb) return 0;
    return abs(ga.x) > abs(ga.y) ? 1 : 2;
}

uint follow(uint before, bool hit) {
    float e = float(before) + ((hit ? 255.0 : 0.0) - float(before)) * edgeRate;
    return uint(hit ? ceil(e) : floor(e));
}

void main() {
    ivec2 p = ivec2(gl_GlobalInvocationID.xy), sz = imageSize(outState);
    if (p.x >= sz.x || p.y >= sz.y) return;
    if (isCut(stats)) {
        imageStore(outState, p, uvec4(0u));
        return;
    }
    uint h = texelFetch(old, p, 0).x;
    int score = int(h & 255u);
    uint ex = (h >> 16) & 255u, ey = h >> 24;
    float moved = float(stats.y) / (max(float(stats.w), 1.0) * 1024.0);
    bool moving = moved > 0.5;
    ivec2 m = sz - 1;
    vec2 uv = (vec2(p) + 0.5) / vec2(sz);
    vec3 d3 = abs(textureLod(A, uv, 0.0).rgb - textureLod(B, uv, 0.0).rgb);
    float d = max(d3.x, max(d3.y, d3.z));
    bool still = d <= tolerance;
    uint age = (h >> 8) & 255u;
    int n = 0;
    int kind = (moving || (score >= established && !still && d <= holdDiff)) ? edgeKind(p, m) : 0;
    if (still) {
        float l0 = loadY(lumaB, p, m), c = 0.0;
        for (int k = 0; k < 9; ++k) c = max(c, abs(loadY(lumaB, p + (ivec2(k % 3, k / 3) - 1) * 2, m) - l0));
        n = c < 0.03 ? 0 : (moving || score >= frames ? min(score + 1, cap) : score);
        if (d > 0.5 * tolerance) age = 0u; else if (moving) age = min(age + 1u, 255u);
    } else {
        age = 0u;
        if (score >= established && d <= holdDiff && kind != 0) n = max(score - holdDecay, 0);
    }
    if (moving) {
        ex = follow(ex, kind == 1);
        ey = follow(ey, kind == 2);
    } else if (d > holdDiff && kind == 0) {
        ex /= 2u;
        ey /= 2u;
    }
    imageStore(outState, p, uvec4(uint(n) | (age << 8) | (ex << 16) | (ey << 24), 0u, 0u, 0u));
}
