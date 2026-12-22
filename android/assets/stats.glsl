layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform sampler2D flow;
layout(binding = 1) uniform sampler2D lumaA;
layout(binding = 2) uniform sampler2D lumaB;
layout(std430, binding = 0) buffer Stats { uint sad; uint mag; uint diff; uint count; uint camera; };
void main() {
    ivec2 id = ivec2(gl_GlobalInvocationID.xy), sz = textureSize(flow, 0);
    if (id.x >= sz.x || id.y >= sz.y) return;
    vec4 f = texelFetch(flow, id, 0);
    ivec2 m = textureSize(lumaA, 0) - 1;
    float d = 0.0;
    for (int k = 0; k < 4; ++k) {
        ivec2 p = id * BS + ivec2(2 + (k & 1) * 4, 2 + (k >> 1) * 4);
        d += abs(loadY(lumaA, p, m) - loadY(lumaB, p, m)) * 0.25;
    }
    // Where the shapes still match only the light changed: a flash is not a new scene
    if (f.w > 0.03) atomicAdd(sad, uint(min(f.z, 1.0) * 1024.0));
    atomicAdd(mag, uint(min(length(f.xy), 64.0) * 1024.0));
    atomicAdd(diff, uint(min(d, 1.0) * 1024.0));
    atomicAdd(count, 1u);
}
