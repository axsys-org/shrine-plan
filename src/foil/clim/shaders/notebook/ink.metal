// Ink contours. Try changing the band frequency.
float3 notebook_material(float3 p, float3 n, float3 v,
                         float roughness, float metallic, float time, float3 light) {
    float band = smoothstep(0.35, 0.55,
        0.5 + 0.5 * sin((p.y + p.x * 0.3) * 28.0 + time));
    float3 base = mix(float3(0.015, 0.025, 0.04),
                      float3(0.85, 0.65, 0.28), band);
    return studio_lighting(p, n, v, base, roughness, metallic, light);
}
