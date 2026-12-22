layout(local_size_x = 8, local_size_y = 8) in;
layout(binding = 0) uniform sampler2D lumaA;
layout(binding = 1) uniform sampler2D lumaB;
layout(binding = 2) uniform sampler2D flowAB;
layout(binding = 3) uniform sampler2D flowBA;
layout(binding = 4) uniform usampler2D pin;
layout(binding = 0, rgba16f) writeonly uniform image2D outV;
layout(std140, binding = 0) uniform StatsRead { uvec4 stats; uint camera; };
uniform vec2 inSize;        // analysis pixels
uniform vec2 gridSize;      // blocks on level 0
uniform float cell;         // analysis pixels per vector cell
uniform float cameraScale;  // camera shift on the search level -> analysis pixels

const float BORDER = 0.1;   // cost of a border vector taken from further inside
vec2 best;
float bestCost;

bool outside(vec2 q) { return q.x < 0.5 || q.y < 0.5 || q.x > inSize.x - 0.5 || q.y > inSize.y - 0.5; }

bool pinned(vec2 q) {
    if (q.x < 0.0 || q.y < 0.0 || q.x >= inSize.x || q.y >= inSize.y) return false;
    return (texelFetch(pin, ivec2(q), 0).x & 1u) != 0u;
}

void attempt(vec2 p, vec2 v) {
    if (bestCost <= 0.002) return;
    if (bestCost < 1e8 && abs(v.x - best.x) < 0.01 && abs(v.y - best.y) < 0.01) return;
    float c = matchCost(lumaA, lumaB, p, v, 1.0 / inSize);
    bool oa = outside(p - 0.5 * v), ob = outside(p + 0.5 * v);
    if (oa && ob) c += 1.0;
    else if (oa || ob) c = 0.55;           // cannot be checked: better than a bad match, worse than a good one
    if (c >= bestCost) return;
    if (pinned(p - 0.5 * v) && pinned(p + 0.5 * v)) c += 1.0;
    if (c < bestCost) {
        best = v;
        bestCost = c;
    }
}

vec2 ab(vec2 uv) { return textureLod(flowAB, uv, 0.0).xy; }
vec2 ba(vec2 uv) { return -textureLod(flowBA, uv, 0.0).xy; }

void main() {
    ivec2 id = ivec2(gl_GlobalInvocationID.xy), sz = imageSize(outV);
    if (id.x >= sz.x || id.y >= sz.y) return;
    vec2 p = (vec2(id) + 0.5) * cell;
    vec2 inv = 1.0 / (gridSize * float(BS));
    best = vec2(0.0);
    bestCost = 1e9;
    attempt(p, ab(p * inv));
    attempt(p, ba(p * inv));
    if (bestCost > 0.002) {
        if (bestCost > 0.015 && dot(best, best) > 16.0) {   // fast motion: look where the vector points
            vec2 s = best;
            attempt(p, ab((p - 0.5 * s) * inv));
            attempt(p, ba((p + 0.5 * s) * inv));
        }
        vec2 g = 1.0 / gridSize;
        vec2 c0 = floor(p / float(BS)) + 0.5;               // block centres: sampling there reads one block
        for (int j = -1; j <= 1; ++j)
            for (int i = -1; i <= 1; ++i) {
                vec2 uv = (c0 + vec2(float(i), float(j))) * g;
                attempt(p, ab(uv));
                attempt(p, ba(uv));
            }
    }
    // A fast turn: near the border use the motion found further inside, where both frames still show the picture
    if (bestCost > 0.03 && camera != 0xFFFFFFFFu) {
        uint g = camera & 0x1FFFu;
        vec2 turn = abs(vec2(float(int(g % 97u) - GX), float(int(g / 97u) - GY))) * cameraScale;
        vec2 margin = min(turn + 1.5 * float(BS), inSize * 0.5);
        vec2 q = clamp(p, margin, inSize - margin);
        if (max(turn.x, turn.y) > 4.0 && q != p) {
            vec2 uv = (floor(q / float(BS)) + 0.5) / gridSize;
            for (int k = 0; k < 2; ++k) {
                vec2 v = k == 0 ? ab(uv) : ba(uv);
                bool oa = outside(p - 0.5 * v), ob = outside(p + 0.5 * v);
                if (oa != ob && bestCost > BORDER) {
                    best = v;
                    bestCost = BORDER;
                } else if (!oa && !ob) attempt(p, v);
            }
        }
    }
    imageStore(outV, id, vec4(best, min(bestCost, 100.0), 0.0));
}
