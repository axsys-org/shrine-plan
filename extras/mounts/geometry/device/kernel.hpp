#pragma once
#include "program.hpp"
#include "plan.hpp"
#include <cstdio>
#include <optional>

namespace producer {
#include "program.h"
}
namespace camera {
#include "scene.h"
}
using namespace scene;

static std::string text(Value v) {
    std::string s(goo_text(v,nullptr),0);
    goo_text(v,s.data());
    return s;
}

struct Kernel {
    Plan plan{goo_create()};
    Kernel(const unsigned char* data,size_t n,const unsigned char* hash) {
        check(plan && !goo_kernel_open(plan.get(),data,n,hash,6),"Foil pin");
    }
    Value step(unsigned slot,const char* action,uint64 a=0,uint64 b=0,uint64 c=0,uint64 d=0) {
        auto vm=plan.get();
        goo_begin(vm,slot);
        goo_str(vm,action,strlen(action));
        for (auto x : {a,b,c,d}) goo_nat(vm,x);
        auto reply=goo_run(vm);
        if (!reply && *goo_error(vm)) throw std::runtime_error(goo_error(vm));
        goo_commit(vm,slot);
        return reply;
    }
};

struct Simulation {
    Kernel kernel{producer::bundle,sizeof(producer::bundle),producer::hash};
    std::optional<Packet> request(const char* action,uint64 generation,uint64 tick,Value view=0) {
        auto reply=kernel.step(0,action,generation,tick,goo_at(view,0),goo_at(view,2));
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
