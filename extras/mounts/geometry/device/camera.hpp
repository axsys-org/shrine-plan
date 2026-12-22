#pragma once
#include "program.hpp"
#include "plan.hpp"
#include <optional>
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
    Kernel(const unsigned char* data,size_t n,const unsigned char* hash,unsigned arity=6) {
        check(plan && !goo_kernel_open(plan.get(),data,n,hash,arity),"Foil pin");
    }
    Value step(unsigned slot,const char* action,uint64 a=0,uint64 b=0,uint64 c=0,uint64 d=0,
               bool staged=false,std::optional<uint32> settings={}) {
        auto vm=plan.get();
        goo_begin(vm,slot);
        goo_str(vm,action,strlen(action));
        for (auto x : {a,b,c,d}) goo_nat(vm,x);
        if (settings) goo_nat(vm,*settings);
        auto reply=goo_run(vm);
        if (!reply && *goo_error(vm)) throw std::runtime_error(goo_error(vm));
        if (!staged) goo_commit(vm,slot);
        return reply;
    }
};
