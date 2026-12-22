// Keeps what we know when the analysis size changes
layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform usampler2D old;
layout(binding = 0, r32ui) writeonly uniform uimage2D outState;
void main() {
    ivec2 p = ivec2(gl_GlobalInvocationID.xy), sz = imageSize(outState);
    if (p.x >= sz.x || p.y >= sz.y) return;
    ivec2 from = textureSize(old, 0);
    imageStore(outState, p, uvec4(texelFetch(old, min(ivec2((vec2(p) + 0.5) * vec2(from) / vec2(sz)), from - 1), 0).x, 0u, 0u, 0u));
}
