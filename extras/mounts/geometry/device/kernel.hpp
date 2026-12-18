#pragma once
#include "camera.hpp"
#include <cstdio>
#include <optional>

namespace producer {
#include "program.h"
#include "record.h"
}
struct Simulation {
    Kernel kernel{producer::bundle,sizeof(producer::bundle),producer::hash};
    std::optional<Packet> request(const char* action,uint64 generation,uint64 tick,Value view=0,uint32 stride=0,bool staged=false) {
        const auto argument=view?goo_at(view,0):(stride?stride:producer::initial_stride);
        auto reply=kernel.step(0,action,generation,tick,argument,goo_at(view,2),staged);
        auto row=goo_at(reply,0);
        if (!row) return {};
        check(goo_count(row)==9,"invalid scene packet");
        auto word=[&](unsigned i) { return uint32(goo_at(row,i)); };
        Packet p{{text(goo_at(row,0)),goo_at(row,1),goo_at(row,2)},text(goo_at(row,3)),word(4),word(5),word(6),word(7),{}};
        auto args=goo_at(row,8);
        for (unsigned i=0;i<goo_count(args);++i) p.arguments.push_back(uint32(goo_at(args,i)));
        return p;
    }
};
