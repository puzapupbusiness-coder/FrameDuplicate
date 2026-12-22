// FrameBoost: global (camera) motion between two frames, for fast turns that exceed the block search range.
// One group per candidate shift on a 1/8 luma level; cost = mean abs difference over a fixed grid of sample
// points. The best candidate wins an InterlockedMin on (cost << 13 | index).

Texture2D<float> From : register(t0);
Texture2D<float> To : register(t1);
RWByteAddressBuffer Best : register(u0);

static const int RX = 48, RY = 24;          // search range in level pixels (x8 at full resolution)
static const int NX = 2 * RX + 1, NY = 2 * RY + 1;
static const int SX = 48, SY = 27;          // sample grid

// Split one shift across 64 lanes, then reduce locally. All lanes reach every barrier.
groupshared float sums[64];
groupshared uint counts[64];
[numthreads(64, 1, 1)]
void CSMain(uint3 group : SV_GroupID, uint lane : SV_GroupIndex) {
    const uint idx = group.x;
    const int2 delta = int2(idx % NX, idx / NX) - int2(RX, RY);
    uint w, h;
    From.GetDimensions(w, h);
    float sum = 0;
    uint n = 0;
    [loop] for (uint k = lane; k < SX * SY; k += 64) {
        const float2 grid = float2(k % SX, k / SX);
        const int2 p = int2(float2(w,h) * (0.05 + 0.9 * (grid + 0.5) / float2(SX,SY)));
        const int2 q = p + delta;
        if (all(uint2(q) < uint2(w,h))) {
            sum += abs(From.Load(int3(p,0)) - To.Load(int3(q,0)));
            ++n;
        }
    }
    sums[lane] = sum;
    counts[lane] = n;
    GroupMemoryBarrierWithGroupSync();
    [unroll] for (uint stride = 32; stride > 0; stride >>= 1) {
        if (lane < stride) {
            sums[lane] += sums[lane + stride];
            counts[lane] += counts[lane + stride];
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (lane != 0 || counts[0] < 300) return;
    const float cost = sums[0] / counts[0] + 0.0001 * length(float2(delta)) / RX;
    const uint packed = (uint(saturate(cost / 2.0) * 524287.0) << 13) | idx;
    uint prev;
    Best.InterlockedMin(0, packed, prev);
}
