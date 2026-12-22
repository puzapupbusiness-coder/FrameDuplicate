layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform sampler2D frame;
layout(binding = 0, rgba16f) writeonly uniform image2D outY;
void main() {
    ivec2 id = ivec2(gl_GlobalInvocationID.xy), sz = imageSize(outY);
    if (id.x >= sz.x || id.y >= sz.y) return;
    vec2 inv = 1.0 / vec2(sz);
    vec2 c = (vec2(id) + 0.5) * inv, d = inv * 0.25;
    vec3 s = textureLod(frame, c + vec2(-d.x, -d.y), 0.0).rgb;
    s += textureLod(frame, c + vec2(d.x, -d.y), 0.0).rgb;
    s += textureLod(frame, c + vec2(-d.x, d.y), 0.0).rgb;
    s += textureLod(frame, c + vec2(d.x, d.y), 0.0).rgb;
    float y = dot(s, vec3(0.2126, 0.7152, 0.0722)) * 0.25;
    imageStore(outY, id, vec4(y, y, y, 1.0));
}
