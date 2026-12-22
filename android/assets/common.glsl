// Shared by all shaders except copy.glsl. The engine puts "#version 310 es" in front.
// This is the same algorithm as mac/Resources/Shaders.metal; the comments there explain the why.
// Row 0 of every texture is the top of the picture.
precision highp float;
precision highp int;
precision highp sampler2D;
precision highp usampler2D;
precision highp image2D;
precision highp uimage2D;

const int BS = 8;
const int GX = 48;
const int GY = 24;

float saturate(float x) { return clamp(x, 0.0, 1.0); }

float loadY(sampler2D t, ivec2 p, ivec2 m) { return texelFetch(t, clamp(p, ivec2(0), m), 0).x; }

// s: sum of block differences, sum of movement, sum of plain change, number of blocks
bool isCut(uvec4 s) {
    float n = max(float(s.w), 1.0) * 1024.0;
    float sad = float(s.x) / n, diff = float(s.z) / n;
    return sad > 0.045 && sad > 0.30 * diff;
}
