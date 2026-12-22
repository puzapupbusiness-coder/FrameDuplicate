// One thread per candidate shift of the whole picture on a 1/8 level. The lowest cost wins.
layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform sampler2D from;
layout(binding = 1) uniform sampler2D to;
layout(std430, binding = 0) buffer Stats { uint sad; uint mag; uint diff; uint count; uint camera; };
void main() {
    ivec2 id = ivec2(gl_GlobalInvocationID.xy);
    ivec2 d = id - ivec2(GX, GY);
    if (d.x > GX || d.y > GY) return;
    ivec2 sz = textureSize(from, 0);
    float sum = 0.0;
    int n = 0;
    for (int y = 0; y < 18; ++y)
        for (int x = 0; x < 32; ++x) {
            ivec2 p = ivec2(vec2(sz) * (0.05 + 0.9 * (vec2(float(x), float(y)) + 0.5) / vec2(32.0, 18.0)));
            ivec2 q = p + d;
            if (q.x < 0 || q.y < 0 || q.x >= sz.x || q.y >= sz.y) continue;
            sum += abs(texelFetch(from, p, 0).x - texelFetch(to, q, 0).x);
            ++n;
        }
    if (n < 144) return;
    float cost = sum / float(n) + 0.0001 * length(vec2(d)) / float(GX);
    atomicMin(camera, (uint(saturate(cost * 0.5) * 524287.0) << 13) | uint(id.y * 97 + id.x));
}
