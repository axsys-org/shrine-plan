#pragma once
#ifndef __SLANG__
#include <cstdint>
#endif

// Integer grid cells, 1024 ticks per unit. The native benchmark checks this
// preview directly against the committed Foil pages, including tie rounding.
static uint32_t brush_height(uint32_t old, int32_t lift, uint32_t square, uint32_t distance2, uint32_t limit = 768) {
    if (distance2 >= square) return old;
    uint32_t delta = lift < 0 ? -lift : lift;
    uint32_t amount = (delta * (square - distance2) + square / 2) / square;
    if (!amount) return old;
    if (lift < 0) return amount < old ? old - amount : 0;
    return old + amount > limit ? limit : old + amount;
}
