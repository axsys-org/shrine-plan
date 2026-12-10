// Copper waves. Edit, then press Cmd+Enter.
float3 notebook_material(float3 p, float3 n, float3 v,
                         float roughness, float metallic, float time, float3 light) {
    float wave = 0.5 + 0.5 * sin(p.y * 14.0 + p.x * 5.0 + time);
    float3 copper = float3(0.70, 0.25, 0.09);
    float3 teal = float3(0.025, 0.20, 0.18);
    float3 base = mix(teal, copper, smoothstep(0.2, 0.8, wave));
    return studio_lighting(p, n, v, base, roughness, metallic, light);
}
