#pragma once
#include <NoGraphicsAPIUtility/shader_types.h>

struct Terrain {
    float4* positions;
    uint32 active;
    uint32 materialOrNormalOffset;
    uint32 side, radius, highlight;
    int32 lift;
    float4x4 transform;
};
#ifdef __SLANG__
float3 localPoint(float4 ticks, float units) {
    return ticks.xyz / units - float3(.5, 0, .5);
}
#else
static_assert(sizeof(Terrain) == 96);
#endif
