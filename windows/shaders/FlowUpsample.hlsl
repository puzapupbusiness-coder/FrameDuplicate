// FrameBoost: optical flow is searched at half resolution (much cheaper); this spreads the half-resolution
// vectors onto the full-resolution 8x8 block grid (bilinear, vectors scaled to full-resolution pixels).

Texture2D<float4> Src : register(t0);   // flow on the finest searched level
RWTexture2D<float4> Dst : register(u0); // flow on the level-0 grid

cbuffer Params : register(b0) {
    float Scale;  // 2^level: vector and grid scale between the two levels
    float3 Pad;
};

[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID) {
    uint w, h, sw, sh;
    Dst.GetDimensions(w, h);
    Src.GetDimensions(sw, sh);
    if (any(id.xy >= uint2(w, h))) return;
    const int2 m = int2(sw, sh) - 1;
    // block centre of the destination, in source grid coordinates (source block centres at integers)
    const float2 g = (float2(id.xy) + 0.5) / Scale - 0.5;
    const int2 g0 = int2(floor(g));
    const float2 f = g - float2(g0);
    const float4 a = Src.Load(int3(clamp(g0, int2(0, 0), m), 0));
    const float4 b = Src.Load(int3(clamp(g0 + int2(1, 0), int2(0, 0), m), 0));
    const float4 c = Src.Load(int3(clamp(g0 + int2(0, 1), int2(0, 0), m), 0));
    const float4 d = Src.Load(int3(clamp(g0 + int2(1, 1), int2(0, 0), m), 0));
    const float2 v = lerp(lerp(a.xy, b.xy, f.x), lerp(c.xy, d.xy, f.x), f.y) * Scale;
    const float err = Src.Load(int3(clamp(int2(float2(id.xy) / Scale), int2(0, 0), m), 0)).z;
    Dst[id.xy] = float4(v, err, 0);
}
