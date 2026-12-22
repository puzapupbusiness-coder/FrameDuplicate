// Bit 0: keep this pixel in place. Bit 1: flat and unchanged for long (weaker evidence).
layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform usampler2D state;
layout(binding = 1) uniform usampler2D before;
layout(binding = 0, r32ui) writeonly uniform uimage2D pin;
uniform float pinEdge;
uniform int frames;

vec2 edges(ivec2 q, ivec2 m) {
    uint h = texelFetch(state, clamp(q, ivec2(0), m), 0).x;
    return vec2(float((h >> 16) & 255u), float(h >> 24)) / 255.0;
}

void main() {
    ivec2 p = ivec2(gl_GlobalInvocationID.xy), sz = imageSize(pin);
    if (p.x >= sz.x || p.y >= sz.y) return;
    ivec2 m = sz - 1;
    uint h = texelFetch(state, p, 0).x;
    int age = int((h >> 8) & 255u);
    bool on = int(h & 255u) >= frames;
    if (!on) {
        // a fixed pixel is let go only well below the limit: no flicker at the border
        bool known = all(lessThan(p, textureSize(before, 0)));
        float limit = known && (texelFetch(before, p, 0).x & 1u) != 0u ? pinEdge * 0.75 : pinEdge;
        vec2 near = vec2(0.0);
        for (int k = 0; k < 9; ++k) near = max(near, edges(p + ivec2(k % 3, k / 3) - 1, m));
        if (near.x >= limit || near.y >= limit) {
            // both kinds close together: a shape fixed to the screen, not a long line like the horizon
            vec2 far = vec2(0.0);
            for (int j = -6; j <= 6; ++j)
                for (int i = -6; i <= 6; ++i) far = max(far, edges(p + ivec2(i, j), m));
            on = (near.x >= limit && far.y >= limit) || (near.y >= limit && far.x >= limit);
        }
    }
    if (!on && age >= frames) {            // inside of letters
        int hits = 0;
        for (int k = 0; k < 4; ++k) {
            ivec2 v = k == 0 ? ivec2(-2, 0) : (k == 1 ? ivec2(2, 0) : (k == 2 ? ivec2(0, -2) : ivec2(0, 2)));
            hits += int(texelFetch(state, clamp(p + v, ivec2(0), m), 0).x & 255u) >= frames ? 1 : 0;
        }
        on = hits >= 2;
    }
    imageStore(pin, p, uvec4((on ? 1u : 0u) | (age >= max(8, frames) ? 2u : 0u), 0u, 0u, 0u));
}
