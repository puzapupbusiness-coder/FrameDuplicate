// Picture page: sharpening, brighter dark areas, contrast and vibrance on the finished picture.
// Full-screen triangle from Blend.hlsl. Runs only when at least one value is above zero.
// Sharpening follows the idea of AMD CAS (less where the contrast is already high), written for this project.

Texture2D<float4> Picture : register(t0);

cbuffer Params : register(b0) {
    float Sharpness;  // all 0..1
    float Vibrance;
    float Contrast;
    float Shadows;
};

float Luma(float3 c) { return dot(c, float3(0.2126, 0.7152, 0.0722)); }

float4 PSMain(float4 pos : SV_Position) : SV_Target {
    int w, h;
    Picture.GetDimensions(w, h);
    const int2 p = int2(pos.xy), m = int2(w, h) - 1;
    const float4 e = Picture.Load(int3(p, 0));
    float3 c = e.rgb;
    [branch] if (Sharpness > 0) {
        const float3 up = Picture.Load(int3(p.x, max(p.y - 1, 0), 0)).rgb;
        const float3 left = Picture.Load(int3(max(p.x - 1, 0), p.y, 0)).rgb;
        const float3 right = Picture.Load(int3(min(p.x + 1, m.x), p.y, 0)).rgb;
        const float3 down = Picture.Load(int3(p.x, min(p.y + 1, m.y), 0)).rgb;
        const float3 mn = min(c, min(min(up, left), min(right, down)));
        const float3 mx = max(c, max(max(up, left), max(right, down)));
        const float3 weight = -0.2 * Sharpness * sqrt(saturate(min(mn, 1 - mx) / max(mx, 1.0 / 255)));
        c = saturate((c + weight * (up + left + right + down)) / (1 + 4 * weight));
    }
    [branch] if (Shadows > 0) {
        const float y = Luma(c), y1 = max(y, 1.0 / 255);
        c = saturate(c * min(pow(y1, 1 - 0.45 * Shadows * (1 - y) * (1 - y)) / y1, 4));
    }
    c = lerp(c, c * c * (3 - 2 * c), 0.6 * Contrast);
    const float l = Luma(c), s = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b));
    c = saturate(l + (c - l) * (1 + 0.9 * Vibrance * (1 - s)));
    return float4(c, e.a);
}
