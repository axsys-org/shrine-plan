#pragma once
#include "../../goo/host/document.hpp"
#include <string_view>

namespace goobase {
namespace gesture_kernel {
#include <gesture.h>
}

// The kernel keeps contacts in its rooted PLAN state. No contact or pane
// pointer crosses a scene update. The view consumes one small reply.
struct Gestures {
    struct Panes { std::string left, right, up, down; };
    struct Reply {
        std::string action, target;
        int dx, dy;
        bool horizontal;
        unsigned pressure, elapsed;
        std::string pressed;
    };
    Plan vm;
    void open() {
        vm.reset(goo_create());
        goo_plan::require(vm && !goo_kernel_open(vm.get(),gesture_kernel::bundle,
            sizeof gesture_kernel::bundle,gesture_kernel::hash,2),"Cannot open gesture kernel");
    }
    void reset() { if(vm) goo_release(vm.get(),0); }

    Reply send(std::string_view op, uint64_t pointer, std::string_view device, int x, int y,
               unsigned pressure, uint64_t time, std::string_view hit = "", std::string_view role = "",
               const Panes &panes = {}) {
        auto s=vm.get();
        auto str=[&](std::string_view field){goo_str(s,field.data(),field.size());};
        x=std::max(x,0);
        y=std::max(y,0);
        goo_begin(s,0);
        str(op); str(std::to_string(pointer)); str(device);
        goo_nat(s,x); goo_nat(s,y); goo_nat(s,pressure); goo_nat(s,time);
        str(hit); str(role);
        str(panes.left); str(panes.right); str(panes.up); str(panes.down);
        goo_wrap(s,0,13);
        auto result=goo_run(s);
        goo_plan::require(result && goo_count(result)==8,"Invalid gesture reply");
        auto field=[&](unsigned i){return goo_at(result,i);};
        Reply reply{goo_plan::text(field(0)),goo_plan::text(field(1)),x-int(field(2)),y-int(field(3)),
                    bool(field(4)),unsigned(field(5)),unsigned(field(6)),goo_plan::text(field(7))};
        goo_commit(s,0);
        return reply;
    }
};
}
