// The picture for moment t (0 = A, 1 = B)
layout(binding = 0) uniform sampler2D A;
layout(binding = 1) uniform sampler2D B;
layout(binding = 2) uniform sampler2D vectors;
layout(binding = 3) uniform usampler2D pin;
layout(binding = 4) uniform sampler2D lumaA;
layout(std140, binding = 0) uniform StatsRead { uvec4 stats; uint camera; };
uniform vec2 outSize;       // output pixels
uniform vec2 inSize;        // analysis pixels
uniform float t;
uniform float singleCost;   // no good match above this: use one frame, not a double image
uniform float cell;
uniform int flip;           // 1: drawing to the screen, where row 0 is the bottom
layout(location = 0) out vec4 color;

float maxDiff(vec4 a, vec4 b) {
    vec3 d = abs(a.rgb - b.rgb);
    return max(d.x, max(d.y, d.z));
}

// Half an output pixel of room: the outermost row of a picture that does not move is still inside
bool outside(vec2 q) {
    vec2 m = 0.49 * inSize / outSize;
    return q.x < m.x || q.y < m.y || q.x > inSize.x - m.x || q.y > inSize.y - m.y;
}

bool pinned(vec2 q) {
    if (q.x < 0.0 || q.y < 0.0 || q.x >= inSize.x || q.y >= inSize.y) return false;
    return (texelFetch(pin, ivec2(q), 0).x & 1u) != 0u;
}

// Enclosed by fixed pixels on all four sides: an inventory slot, a button
bool insideHud(vec2 q) {
    if (!pinned(q + vec2(-8.0, 0.0)) && !pinned(q + vec2(8.0, 0.0)) && !pinned(q + vec2(0.0, -8.0)) && !pinned(q + vec2(0.0, 8.0))) return false;
    for (int s = 0; s < 4; ++s) {
        vec2 dir = vec2(s == 0 ? -1.0 : (s == 1 ? 1.0 : 0.0), s == 2 ? -1.0 : (s == 3 ? 1.0 : 0.0));
        bool hit = false;
        for (int k = 1; k <= 8 && !hit; ++k) hit = pinned(q + dir * (3.0 * float(k)));
        if (!hit) return false;
    }
    return true;
}

float luma(vec2 q) { return textureLod(lumaA, q / inSize, 0.0).x; }

vec4 picture() {
    vec2 p = gl_FragCoord.xy;
    if (flip != 0) p.y = outSize.y - p.y;
    vec2 inv = 1.0 / outSize;
    vec4 a0 = textureLod(A, p * inv, 0.0), b0 = textureLod(B, p * inv, 0.0);
    if (t <= 0.001) return a0;
    if (t >= 0.999) return b0;
    if (isCut(stats)) return t < 0.5 ? a0 : b0;

    vec2 u = p * (inSize / outSize);
    bool same = maxDiff(a0, b0) <= 2.0 / 255.0;
    uint flags = texelFetch(pin, min(ivec2(u), textureSize(pin, 0) - 1), 0).x;
    bool fixedHere = (flags & 1u) != 0u || insideHud(u);
    if (same && (fixedHere || (flags & 2u) != 0u)) return b0;

    vec4 q = texelFetch(vectors, min(ivec2(u / cell), textureSize(vectors, 0) - 1), 0);
    vec2 pa = u - t * q.xy, pb = u + (1.0 - t) * q.xy;
    vec4 cA = textureLod(A, pa / inSize, 0.0);
    vec4 cB = textureLod(B, pb / inSize, 0.0);

    // A side that left the screen, or that shows a fixed element there, is not usable
    bool na = outside(pa) || pinned(pa);
    bool nb = outside(pb) || pinned(pb);
    if (fixedHere) {
        // between thin letters and in see-through slots the world still moves: let it, if both frames agree
        if (maxDiff(cA, cB) < 0.035 && !na && !nb && q.z < 0.12) return mix(cA, cB, t);
        return mix(a0, b0, t);
    }
    if (same && (pinned(pa) || pinned(pb))) return b0;
    if (na && nb) return mix(a0, b0, t);
    if (na) return cB;
    if (nb) return cA;

    // Lean toward the nearer real frame: less blur than an even mix of two warped pictures
    float wB = t < 0.5 ? 0.5 * pow(2.0 * t, 1.4) : 1.0 - 0.5 * pow(2.0 - 2.0 * t, 1.4);
    // No good match (small fast things): ease to one frame, judged against local detail
    float y = luma(pa);
    float tex = abs(luma(pa + vec2(2.0, 0.0)) - y) + abs(luma(pa - vec2(2.0, 0.0)) - y) +
                abs(luma(pa + vec2(0.0, 2.0)) - y) + abs(luma(pa - vec2(0.0, 2.0)) - y);
    float cost = q.z / (1.0 + 5.0 * tex);
    wB = mix(wB, t < 0.5 ? 0.0 : 1.0, saturate((cost - 0.5 * singleCost) / singleCost));
    return mix(cA, cB, wB);
}

void main() { color = vec4(picture().rgb, 1.0); }
