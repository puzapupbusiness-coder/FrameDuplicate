// The picture page: sharper and clearer. Runs over the finished picture, only when something is turned up.
precision highp float;
precision highp int;
layout(binding = 0) uniform sampler2D picture;
uniform vec4 amount;        // sharpness, vibrance, contrast, shadows: 0..1
uniform int flip;           // 1: drawing to the screen, where row 0 is the bottom
layout(location = 0) out vec4 color;

vec3 at(ivec2 p) { return texelFetch(picture, clamp(p, ivec2(0), textureSize(picture, 0) - 1), 0).rgb; }
float luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    if (flip != 0) p.y = textureSize(picture, 0).y - 1 - p.y;
    vec3 c = at(p);
    if (amount.x > 0.0) {
        // Adapts to the contrast already there, so hard edges get no halo (the idea of AMD's CAS)
        vec3 b = at(p + ivec2(0, -1)), d = at(p + ivec2(-1, 0)), f = at(p + ivec2(1, 0)), h = at(p + ivec2(0, 1));
        vec3 mn = min(c, min(min(b, d), min(f, h))), mx = max(c, max(max(b, d), max(f, h)));
        vec3 w = -0.2 * amount.x * sqrt(clamp(min(mn, 1.0 - mx) / max(mx, vec3(1.0 / 255.0)), 0.0, 1.0));
        c = clamp((c + w * (b + d + f + h)) / (1.0 + 4.0 * w), 0.0, 1.0);
    }
    if (amount.w > 0.0) {
        float y = luma(c), dark = 1.0 - y, base = max(y, 1.0 / 255.0);
        c = clamp(c * min(pow(base, 1.0 - 0.45 * amount.w * dark * dark) / base, 4.0), 0.0, 1.0);
    }
    if (amount.z > 0.0) c = mix(c, c * c * (3.0 - 2.0 * c), 0.6 * amount.z);
    if (amount.y > 0.0) {
        float l = luma(c), s = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b));
        c = clamp(l + (c - l) * (1.0 + 0.9 * amount.y * (1.0 - s)), 0.0, 1.0);      // dull colours gain most
    }
    color = vec4(c, 1.0);
}
