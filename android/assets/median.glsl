// A single wrong vector among right ones is replaced by the median of its neighbours
layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform sampler2D lumaA;
layout(binding = 1) uniform sampler2D lumaB;
layout(binding = 2) uniform sampler2D rough;
layout(binding = 0, rgba16f) writeonly uniform image2D outV;
uniform vec2 inSize;
uniform float cell;
void main() {
    ivec2 id = ivec2(gl_GlobalInvocationID.xy), sz = imageSize(outV);
    if (id.x >= sz.x || id.y >= sz.y) return;
    vec4 r = texelFetch(rough, id, 0);
    if (id.x > 0 && id.y > 0 && id.x + 1 < sz.x && id.y + 1 < sz.y) {
        vec2 v[9];
        for (int k = 0; k < 9; ++k) v[k] = texelFetch(rough, id + ivec2(k % 3 - 1, k / 3 - 1), 0).xy;
        float best = 1e30;
        int bi = 4;
        for (int i = 0; i < 9; ++i) {
            float d = 0.0;
            for (int j = 0; j < 9; ++j) d += abs(v[i].x - v[j].x) + abs(v[i].y - v[j].y);
            if (d < best) {
                best = d;
                bi = i;
            }
        }
        if (bi != 4) {
            float c = matchCost(lumaA, lumaB, (vec2(id) + 0.5) * cell, v[bi], 1.0 / inSize);
            if (c <= r.z * 2.0 + 0.01) r = vec4(v[bi], c, 0.0);
        }
    }
    imageStore(outV, id, r);
}
