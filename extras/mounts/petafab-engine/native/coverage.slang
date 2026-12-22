// One group per missing mask. Direct drawing and cached coverage share
// the exact same winding, curve bands and pixel footprint.
#include "atlas.slang"

struct Tile {
    uint4 rect;        // Includes a one-texel gutter on every side
    float4 transform;  // Path coordinate at tile origin, units per pixel
    float4 bands;
    uint first;
    uint page;
};
StructuredBuffer<Tile> tiles;
RWTexture2DArray<float> masks;

[shader("compute")]
[numthreads(8,8,1)]
void coverageMain(uint3 group : SV_GroupID, uint3 lane : SV_GroupThreadID) {
    Tile t = tiles[group.x];
    for (uint y = lane.y; y < t.rect.w; y += 8)
    for (uint x = lane.x; x < t.rect.z; x += 8) {
        float2 p = t.transform.xy + (float2(x,y) + 0.5) * t.transform.zw;
        float a = slugCoverage(t.first, t.bands, p, 1.0 / abs(t.transform.zw));
        masks[uint3(t.rect.xy + uint2(x,y), t.page)] = a;
    }
}
