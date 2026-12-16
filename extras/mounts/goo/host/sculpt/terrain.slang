#include <NoGraphicsAPI/shader.slang>
#include "terrain.h"
#include "brush.h"

GPU_ROOT(Terrain, root);

struct Pixel {
    float4 clip : SV_Position;
    float3 world : TEXCOORD0;
    float3 brush : TEXCOORD1;
    float3 normal : TEXCOORD2;
};

float3 position(uint id) {
#ifdef GOO_INDEXED
    return localPoint(root.positions[id], root.side ? 1024.0 : 4096.0);
#else
    return root.positions[id].xyz;
#endif
}

float3 deform(uint id, out float3 brush) {
    float3 p = position(id);
    brush = 0;
    if (root.active == 0xffffffffu) return p;
    if (root.radius == 0) {
        if (id == root.active) { p.y += root.lift / (root.side ? 1024.0 : 4096.0); brush.x = 1; }
    } else if (root.side == 0) {
        int3 d = int3((p - position(root.active)) * 4096.0);
        uint radius = root.radius * 12;
        uint d2 = uint(d.x*d.x + d.y*d.y + d.z*d.z);
        p.y = brush_height(uint(p.y*4096), root.lift, radius*radius, d2, 6144) / 4096.0;
        brush = float3(d) / radius;
    } else {
        int dx = int(id % root.side) - int(root.active % root.side);
        int dz = int(id / root.side) - int(root.active / root.side);
        uint d2 = dx * dx + dz * dz;
        uint square = root.radius * root.radius;
        p.y = brush_height(uint(p.y * 1024), root.lift, square, d2) / 1024.0;
        brush = float3(dx, dz, 0) / root.radius;
    }
    return p;
}

// The same surface normal in preview, commit and undo. No normal stream
// needs to be regenerated or patched by the window driver.
float3 smoothNormal(uint id, float3 p) {
    float3 n = 0, unused;
    for (uint i = uint(root.positions[id].w); i != 0; ) {
        float3 link = root.positions[i].xyz;
        float3 a = deform(uint(link.x), unused);
        float3 b = deform(uint(link.y), unused);
        n += cross(a - p, b - p);
        i = uint(link.z);
    }
    return dot(n,n) > 0 ? normalize(n) : float3(0,1,0);
}

[shader("vertex")]
Pixel vertexMain(uint id : SV_VertexID) {
    Pixel o;
    o.world = deform(id, o.brush);
    o.clip = mul(root.transform, float4(o.world,1));
    o.normal = 0;
#ifdef GOO_INDEXED
    if (root.side == 0) o.normal = smoothNormal(id, o.world);
#endif
    return o;
}

float3 chocolate(Pixel p) {
    float3 n = p.normal;
    float3x3 basis = float3x3(normalize(root.transform[0].xyz),
                              -normalize(root.transform[1].xyz),
                              -normalize(root.transform[2].xyz));
    n = normalize(mul(basis,n));
    if (n.z < 0) n = -n;
    float3 r = reflect(float3(0,0,-1),n);
    float diffuse = .16 + .14*saturate(n.y+.42)
        + 1.03*saturate(dot(n,normalize(float3(-.62,.83,.64))))
        + .54*saturate(dot(n,normalize(float3(.85,.48,-.50))));
    float gloss = pow(saturate(dot(r,normalize(float3(-.48,.72,.51)))),14);
    float rim = pow(saturate(dot(r,normalize(float3(.87,.3,-.36)))),9);
    float edge = pow(1-saturate(n.z),4);
    bool clay = root.materialOrNormalOffset == 1;
    float3 base = clay ? float3(.56,.25,.12) : float3(.164,.046,.018);
    float3 light = float3(1,.84,.66) * (.115*gloss + .19*rim + .29*edge);
    return (base*diffuse + light*(clay ? .22 : 1)) * (.53 + .47*smoothstep(.25,.325,p.world.y));
}

[shader("fragment")]
float4 fragmentMain(Pixel p) : SV_Target0 {
    float3 n = normalize(cross(ddy(p.world), ddx(p.world)));
    float3 ink;
    if (!root.side) ink = chocolate(p);
    else {
        if (n.y < 0) n = -n;
        float h = p.world.y;
        float3 shore = lerp(float3(.021,.16,.24), float3(.08,.59,.60), smoothstep(0,.024,h));
        float3 land = lerp(float3(.82,.73,.40), float3(.12,.53,.27), smoothstep(.035,.067,h));
        land = lerp(land, float3(.20,.12,.23), smoothstep(.08,.155,h));
        land = lerp(land, float3(1,.88,.79), smoothstep(.15,.191,h));
        ink = lerp(shore, land, smoothstep(.018,.035,h));
        if (root.materialOrNormalOffset == 1)
            ink = lerp(float3(.22,.075,.055), float3(.95,.65,.44), smoothstep(.0,.20,h));
        ink *= .46 + .76 * saturate(dot(n, normalize(float3(-.6,.77,.29))));
        float contour = abs(frac(h * 36 + .5) - .5);
        ink *= 1 - .28 * (1 - smoothstep(0, max(fwidth(h)*25,.001), contour)) * smoothstep(.001,.02,h);
    }
    if (root.highlight) {
        float accent = smoothstep(0,.9,p.brush.x);
        if (root.radius) {
            float r = length(p.brush);
            float px = clamp(fwidth(r), .0001, .7 / root.radius);
            float ring = 1 - smoothstep(.45, 1.4, abs(r - 1) / px);
            float tip = 1 - smoothstep(2, 3, r / px);
            accent = max(max(ring, tip), .19 * saturate(1 - r*r));
        }
        ink = lerp(ink, float3(1,.23,.065), accent);
    }
#ifdef GOO_INDEXED
    // Goobase composites into a UNORM canvas in sRGB space.
    ink = 1.055 * pow(saturate(ink), 1.0 / 2.4) - .055;
#endif
    return float4(ink, 1);
}
