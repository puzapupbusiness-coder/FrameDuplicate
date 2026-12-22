// Shared by select.glsl and median.glsl
float matchCost(sampler2D a, sampler2D b, vec2 p, vec2 v, vec2 inv) {
    vec2 pa = p - 0.5 * v, pb = p + 0.5 * v;
    float c = 0.0;
    for (int j = -1; j <= 1; ++j)
        for (int i = -1; i <= 1; ++i) {
            vec2 d = vec2(float(i), float(j)) * 2.0;
            c += abs(textureLod(a, (pa + d) * inv, 0.0).x - textureLod(b, (pb + d) * inv, 0.0).x);
        }
    return c * (5.0 / 9.0);
}
