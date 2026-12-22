#pragma once
#include "terrain.h"
#include <indexed-args.h>

// Shared one-thread Slang dispatch. The program writes the draw root, a
// one-based optional hit and the local vertical scale. Width zero builds links.
struct IndexedFrame {
    float4* points;
    uint32* indices;
    Terrain root;
    IndexedArgs args;
    uint32 count, n, extra, width, height, query;
    float x, y;
    uint32 hit, scale;
};

#ifndef __SLANG__
extern "C" void indexedFrame_Thread(void*, void*, void*);
inline void execute(IndexedFrame& frame) {
    IndexedFrame* input = &frame;
    indexedFrame_Thread(nullptr, &input, nullptr);
}
#endif
