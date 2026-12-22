#pragma once
#include "indexed.h"
#include "patch.hpp"
#include <cstring>
#include <stdexcept>
#include <vector>

// The published Foil frame is identical for a resident kernel and an actor.
namespace goo_plan {
struct IndexedView {
    std::vector<float4> points;
    std::vector<unsigned> indices, dirty;
    IndexedFrame drawState{};

    static void check(bool ok,const char *why) {
        if(!ok) throw std::runtime_error(why);
    }
    static float4 ticks(Value point) {
        auto axis = [point](unsigned i) {
            const Value v = goo_at(goo_at(point, i), 0);
            return (v & 1) ? -float(v/2+1) : float(v/2);
        };
        return {axis(0),axis(1),axis(2),0};
    }
    void load(Value frame) {
        auto pages = [](Value bank, auto append) {
            for (unsigned p=0; p<goo_count(bank); ++p) {
                Value page = goo_unpin(goo_at(bank,p));
                for (unsigned i=0; i<goo_count(page); ++i) append(goo_at(page,i));
            }
        };
        pages(goo_at(frame,0), [&](Value p) { points.push_back(ticks(p)); });
        const unsigned count = unsigned(points.size());
        pages(goo_at(frame,1), [&](Value face) {
            for (unsigned i=0; i<3; ++i) {
                const Value id = goo_at(face,i);
                check(id < count, "Invalid mesh index");
                indices.push_back(unsigned(id));
            }
        });
        const Value extra = goo_at(frame,4);
        check(count && !indices.empty() && extra <= indices.size(), "Invalid mesh storage");
        points.resize(count + extra);
        drawState.points = points.data();
        drawState.indices = indices.data();
        drawState.count = count;
        drawState.n = unsigned(indices.size());
        drawState.extra = unsigned(extra);
    }


    static IndexedArgs arguments(Value frame) {
        IndexedArgs output{};
        const Value args = goo_at(frame,3);
        uint32 words[sizeof(IndexedArgs) / sizeof(uint32)];
        static_assert(sizeof(words) == sizeof(IndexedArgs));
        check(goo_count(args) == std::size(words), "Invalid mesh projection");
        for (unsigned i = 0; i < std::size(words); ++i) {
            const Value word = goo_at(args,i);
            check(word <= UINT32_MAX, "Invalid shader word");
            words[i] = uint32(word);
        }
        std::memcpy(&output, words, sizeof words);
        return output;
    }
};
}
