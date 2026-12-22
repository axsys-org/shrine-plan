#pragma once
#include "../plan.hpp"

// A point edit borrows one position. A disk borrows sorted pins for just
// the affected pages. Consume them before the next Enki call.
template<class Write>
bool visit_positions(Value patch, size_t count, Write write) {
    const Value tiles = goo_at(patch, 3);
    const size_t n = goo_count(tiles);
    if (!n) {
        const Value id = goo_at(patch, 0);
        if (id >= count || goo_at(patch, 2)) return false;
        write(unsigned(id), goo_at(patch, 1));
        return true;
    }
    size_t end = 0;
    for (unsigned i = 0; i < n; ++i) {
        const Value tile = goo_at(tiles, i);
        const Value first = goo_at(tile, 0);
        const Value points = goo_unpin(goo_at(tile, 1));
        const size_t size = goo_count(points);
        if (first < end || first >= count || !size || size > count - first) return false;
        for (unsigned j = 0; j < size; ++j) write(unsigned(first)+j, goo_at(points, j));
        end = first + size;
    }
    return true;
}
