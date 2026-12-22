// FrameBoost: 3x3 vector median of the full-resolution flow (one vector per 8x8 block).
// Picks, among the 9 neighbouring vectors, the one closest (sum of L1 distances) to all others.
// Removes isolated wrong vectors that show up as torn blocks in the generated frame.

Texture2D<float4> Src : register(t0);
RWTexture2D<float4> Dst : register(u0);

[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID) {
    uint w, h;
    Dst.GetDimensions(w, h);
    if (any(id.xy >= uint2(w, h))) return;
    const int2 m = int2(w, h) - 1;
    float4 v[9];
    [unroll] for (int i = 0; i < 9; ++i)
        v[i] = Src.Load(int3(clamp(int2(id.xy) + int2(i % 3 - 1, i / 3 - 1), int2(0, 0), m), 0));
    int best = 4;
    float bestD = 1e30;
    [unroll] for (int a = 0; a < 9; ++a) {
        float d = 0;
        [unroll] for (int b = 0; b < 9; ++b) d += abs(v[a].x - v[b].x) + abs(v[a].y - v[b].y);
        if (d < bestD) {
            bestD = d;
            best = a;
        }
    }
    Dst[id.xy] = v[best];
}
