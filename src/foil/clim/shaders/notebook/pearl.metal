// Pearl. View-dependent color, with a moving grain.
float3 notebook_material(float3 p, float3 n, float3 v,
                         float roughness, float metallic, float time, float3 light) {
    float facing = pow(1.0 - max(dot(n, v), 0.0), 2.0);
    float grain = sin(p.x * 35.0 + sin(p.y * 15.0 + time)) * 0.04;
    float3 base = mix(float3(0.45, 0.65, 0.80),
                      float3(0.85, 0.25, 0.45), facing + grain);
    return studio_lighting(p, n, v, base, roughness, metallic, light);
}
