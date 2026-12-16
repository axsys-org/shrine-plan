// Compiled by Slang for the host. A single invocation prepares the draw
// or answers a synchronous point query without a GPU round trip.
#include "indexed.h"

float4x4 camera(float angle, float zoom, float aspect, bool grid) {
    float extent = zoom * max(1., (grid ? 1.35 : 1.) / aspect);
    float center = grid ? .05 : .75;
    float2 arm = float2(2., grid ? 1.4 : .28);
    float2 pitch = normalize(arm);
    float c = cos(angle), s = sin(angle);
    float4 right = float4(c, 0, s, 0);
    float4 up = float4(0, 1, 0, -center);
    float4 back = float4(-s, 0, c, 0);
    return float4x4(right / (extent * aspect), (pitch.y * back - pitch.x * up) / extent,
        (float4(0,0,0,length(arm) - .1) - pitch.y * up - pitch.x * back) / 5.9, float4(0,0,0,1));
}

float3 projectPoint(float4x4 m, float4 v, float units) {
    return mul(m, float4(units == 0 ? v.xyz : localPoint(v, units), 1)).xyz;
}

uint hit(float4* points, uint* indices, uint count, uint n, float4x4 m, float units,
         bool grid, float2 size, float2 xy) {
    uint picked = 0; // one-based, zero is a miss
    if (grid) {
        float nearest = 28*28;
        for (uint i = 0; i < count; ++i) {
            float2 delta = (projectPoint(m, points[i], units).xy + 1) * size * .5 - xy;
            float d2 = dot(delta,delta);
            if (d2 < nearest) { nearest = d2; picked = i + 1; }
        }
        return picked;
    }
    float depth = 1;
    float2 cursor = 2 * xy / size - 1;
    for (uint k = 0; k < n; k += 3) {
        float3 a = projectPoint(m, points[indices[k]], units);
        float3 u = projectPoint(m, points[indices[k+1]], units) - a;
        float3 v = projectPoint(m, points[indices[k+2]], units) - a;
        float det = u.x*v.y-u.y*v.x;
        if (abs(det) < 1e-12) continue;
        float2 d = cursor - a.xy;
        float b = (d.x*v.y-d.y*v.x)/det;
        if (b<0 || b>1) continue;
        float c = (u.x*d.y-u.y*d.x)/det;
        if (c<0 || b+c>1) continue;
        float z = a.z + b*u.z + c*v.z;
        if (z<0 || z>=depth) continue;
        depth = z;
        picked = indices[k + (1-b-c >= max(b,c) ? 0 : b>=c ? 1 : 2)] + 1;
    }
    return picked;
}

[shader("compute")]
[numthreads(1,1,1)]
void indexedFrame(uniform IndexedFrame* f) {
    uint count = f->count, n = f->n;
    float4* points = f->points;
    uint* indices = f->indices;
    if (f->width == 0) {
        // Build immutable one-ring links once, in the tail of the vertex allocation.
        // Each corner keeps its two oriented neighbours and the previous link.
        if (f->args.side == 0 && f->extra == n)
            for (uint k = 0; k < n; k += 3)
                for (uint j = 0; j < 3; ++j) {
                    uint id = indices[k+j], link = count+k+j;
                    points[link] = float4(indices[k+(j+1)%3], indices[k+(j+2)%3], points[id].w, 0);
                    points[id].w = float(link);
                }
        return;
    }
    float2 size = float2(f->width,f->height);
    bool grid = f->args.side != 0;
    float4x4 m = camera(f->args.yaw*1e-6, f->args.zoom*1e-6, size.x / size.y, grid);
    f->root.active = f->args.active;
    f->root.materialOrNormalOffset = f->args.material;
    f->root.side = f->args.side;
    f->root.radius = f->args.radius;
    f->root.highlight = f->args.highlight;
    f->root.lift = asint(f->args.lift);
    f->root.transform = m;
    f->scale = uint(round((-2e6 * f->args.units) / (m[1].y * size.y)));
    if (f->query != 0)
        f->hit = hit(points,indices,count,n,m,f->args.units,grid,size,float2(f->x,f->y));
}
