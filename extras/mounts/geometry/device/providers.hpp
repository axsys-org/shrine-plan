#pragma once
#include "camera.hpp"
#include <atomic>

namespace compute_pin {
#include "compute.h"
}

namespace scene {
// One owner for a flat bank. The control actor publishes desired bindings.
// Only the application thread touches either VM or submits device commands.
struct Providers {
    std::atomic<bool> dirty{false};
    std::unique_ptr<GooActor,decltype(&goo_actor_close)> control;
    Kernel host{compute_pin::bundle,sizeof(compute_pin::bundle),compute_pin::hash};
    unsigned selected=1;
    uint32 drawWord=0;
    uint64 revision=0;
    std::vector<uint32> choices;
    uint64 downloads=0, uploads=0;
    Packet resident{};
    Value output=0;
    bool local=false;

    explicit Providers(GooRuntime* app)
        : control(goo_actor_open(app,"compute",this,[](void* ctx,Value) {
            static_cast<Providers*>(ctx)->dirty.store(true);
        }),goo_actor_close) {
        check(bool(control),"compute endpoint");
        goo_nat(goo_actor_begin(control.get()),3);
        bind(goo_actor_send(control.get(),1,nullptr));
    }

    void bind(Value publication) {
        check(goo_count(publication)==4,"missing compute binding");
        if (goo_at(publication,2)<revision) return;
        revision=goo_at(publication,2);
        auto fields=goo_at(publication,3);
        choices.clear();
        for (unsigned i=0;i<goo_count(fields);++i) choices.push_back(goo_at(fields,i));
        auto choice=goo_at(publication,0);
        check(choice==1 || choice==2,"no compatible compute provider");
        selected=unsigned(choice);
        drawWord=uint32(goo_at(publication,1));
    }

    unsigned edit(Value patch) {
        check(goo_count(patch)==3,"expected revision, property and choice");
        auto key=text(goo_at(patch,1)), value=text(goo_at(patch,2));
        auto vm=goo_actor_begin(control.get());
        goo_nat(vm,goo_at(patch,0));
        goo_str(vm,key.data(),key.size());
        goo_str(vm,value.data(),value.size());
        auto result=goo_actor_send(control.get(),3,nullptr);
        check(goo_count(result)==2,"missing edit receipt");
        bind(goo_at(result,1));
        return goo_at(result,0);
    }

    // Latch once before the pair of views, even when the clock is paused.
    bool poll() {
        if (!dirty.load() || !dirty.exchange(false)) return false;
        auto prior=revision;
        while (auto next=goo_actor_next(control.get(),false)) bind(next);
        return prior!=revision;
    }

    void reset(Program& gpu) {
        gpu.release_upload();
        goo_release(host.plan.get(),0);
        output=0;
        local=false;
    }

    // Materialize only when a view or a device operation needs these bytes.
    void flush(Program& gpu,const Packet& current) {
        if (!local || current.version.revision==resident.version.revision) return;
        auto n=goo_text(output,nullptr);
        check(n<=size_t(current.count)*current.stride,"oversize host result");
        check(gpu.import_state(resident,current,[&](char* dst,size_t size) {
            goo_text(output,dst);
            memset(dst+n,0,size-n);
        }),"stale device handoff");
        resident=current;
        ++uploads;
    }

    bool issue(Program& gpu,const Packet& prior,const Packet& next) {
        poll();
        if (selected==1) {
            if (local) {
                flush(gpu,prior);
                reset(gpu);
            }
            return gpu.issue(next);
        }
        std::vector<byte> initial;
        if (!local) {
            initial=gpu.export_state(prior);
            check(!initial.empty(),"unavailable device snapshot");
            ++downloads;
        }
        auto vm=host.plan.get();
        goo_begin(vm,0);
        if (local) goo_nat(vm,0);
        else goo_str(vm,reinterpret_cast<const char*>(initial.data()),initial.size());
        goo_nat(vm,next.count);
        goo_nat(vm,next.stride);
        goo_nat(vm,prior.version.revision);
        goo_nat(vm,next.version.revision);
        auto reply=goo_run(vm);
        check(goo_count(reply)==1,"host transition rejected");
        goo_commit(vm,0);
        output=goo_at(reply,0);
        if (!local) resident=prior;
        local=true;
        return true;
    }
};
}
