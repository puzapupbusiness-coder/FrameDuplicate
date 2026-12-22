layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform sampler2D src;
layout(binding = 0, rgba16f) writeonly uniform image2D outY;
void main() {
    ivec2 id = ivec2(gl_GlobalInvocationID.xy), sz = imageSize(outY);
    if (id.x >= sz.x || id.y >= sz.y) return;
    float y = textureLod(src, (vec2(id) * 2.0 + 1.0) / vec2(textureSize(src, 0)), 0.0).x;
    imageStore(outY, id, vec4(y, y, y, 1.0));
}
