#pragma once
#include "camera.hpp"
#include <cstdio>
#include <optional>

namespace producer {
#include "program.h"
#include "record.h"
}
struct Camera {
    uint64 yaw, selection;
    Camera(Value v):yaw(goo_at(v,0)),selection(goo_at(v,2)) {}
};
struct Simulation {
    Kernel kernel{producer::bundle,sizeof(producer::bundle),producer::hash,7};
    std::optional<Packet> request(const char* action,uint64 generation,uint64 tick,std::optional<Camera> view={},
                                  uint32 stride=0,bool staged=false,uint32 settings=0) {
        const auto argument=stride?stride:(view?view->yaw:producer::initial_stride);
        auto reply=kernel.step(0,action,generation,tick,argument,view?view->selection:0,staged,settings);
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
