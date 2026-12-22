// Counts pixels that differ from the picture before. None: the system sent the same picture twice.
layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform sampler2D lumaA;
layout(binding = 1) uniform sampler2D lumaB;
layout(std430, binding = 0) buffer Count { uint changed; };
shared uint found;
void main() {
    if (gl_LocalInvocationIndex == 0u) found = 0u;
    barrier();
    ivec2 id = ivec2(gl_GlobalInvocationID.xy), sz = textureSize(lumaA, 0);
    if (id.x < sz.x && id.y < sz.y && abs(texelFetch(lumaA, id, 0).x - texelFetch(lumaB, id, 0).x) > 0.0005) atomicAdd(found, 1u);
    barrier();
    if (gl_LocalInvocationIndex == 0u && found > 0u) atomicAdd(changed, found);
}
