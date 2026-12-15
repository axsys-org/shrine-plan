#include <NoGraphicsAPI/shader.slang>
#include "terrain.h"

GPU_ROOT(Terrain, root);

struct Pixel {
    float4 clip : SV_Position;
    float3 world : TEXCOORD0;
    float weight : TEXCOORD1;
};

[shader("vertex")]
Pixel vertexMain(uint id : SV_VertexID) {
    bool active = id == root.active;
    float4 p = active ? root.preview : root.positions[id];
    Pixel o;
    o.clip = mul(root.transform, p);
    o.world = p.xyz;
    o.weight = active ? 1.0 : 0.0;
    return o;
}

[shader("fragment")]
float4 fragmentMain(Pixel p) : SV_Target0 {
    float3 n = normalize(cross(ddy(p.world), ddx(p.world)));
    if (n.y < 0) n = -n;
    float h = p.world.y;
    float3 shore = lerp(float3(.021,.16,.24), float3(.08,.59,.60), smoothstep(0,.024,h));
    float3 land = lerp(float3(.82,.73,.40), float3(.12,.53,.27), smoothstep(.035,.067,h));
    land = lerp(land, float3(.20,.12,.23), smoothstep(.08,.155,h));
    land = lerp(land, float3(1,.88,.79), smoothstep(.15,.191,h));
    float3 ink = lerp(shore, land, smoothstep(.018,.035,h));
    if (root.materialOrNormalOffset == 1)
        ink = lerp(float3(.22,.075,.055), float3(.95,.65,.44), smoothstep(.0,.20,h));
    ink *= .46 + .76 * saturate(dot(n, normalize(float3(-.6,.77,.29))));
    float contour = abs(frac(h * 36 + .5) - .5);
    ink *= 1 - .28 * (1 - smoothstep(0, max(fwidth(h)*25,.001), contour)) * smoothstep(.001,.02,h);
    return float4(lerp(ink, float3(1,.23,.065), smoothstep(0,.9,p.weight)), 1);
}
