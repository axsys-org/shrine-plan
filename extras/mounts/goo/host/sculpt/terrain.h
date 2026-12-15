#pragma once
#include <NoGraphicsAPIUtility/shader_types.h>

struct Terrain {
    float4* positions;
    uint32 active;
    uint32 materialOrNormalOffset;
    float4 preview;
    float4x4 transform;
};
#ifndef __SLANG__
static_assert(sizeof(Terrain) == 96);
#endif
