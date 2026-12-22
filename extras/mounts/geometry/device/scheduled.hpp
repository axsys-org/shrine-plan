#pragma once
#include "kernel.hpp"
#include "ticks.hpp"
#ifdef SCENE_PROVIDERS
#include "providers.hpp"
#endif
#include <functional>

namespace clock_program {
#include "ticker.h"
}

namespace scene {
using goo_plan::Ticks;
using Application = std::unique_ptr<GooRuntime,decltype(&goo_runtime_close)>;

inline Application open_runtime() {
    std::ifstream file("ticker.p6",std::ios::binary|std::ios::ate);
    check(file && file.tellg()>0,"missing ticker.p6");
    std::vector<unsigned char> bytes(file.tellg());
    file.seekg(0);
    check(bool(file.read(reinterpret_cast<char*>(bytes.data()),bytes.size())),"reading ticker.p6");
    Application app(goo_runtime_open(bytes.data(),bytes.size(),clock_program::hash),goo_runtime_close);
    check(bool(app),"opening Shrine clock runtime");
    return app;
}

// The producer advances independently of its views. Acknowledge submission,
// leaving GPU completion and storage lifetime to the device timeline.
struct Scheduled {
    Ticks clock;
    Simulation sim;
#ifdef SCENE_PROVIDERS
    Providers providers;
#endif
    Packet last{};
    std::unique_ptr<Program> gpu;

    uint64 clockGeneration=0;
    const bool mesh;
    Scheduled(GooRuntime* app, const char* binding, unsigned hz,bool use_mesh=false)
        : clock(app,binding,hz),
#ifdef SCENE_PROVIDERS
          providers(app),
#endif
          mesh(use_mesh) {}

    // A layout generation changes independently of the producer clock.
    template<class Host> bool update(Host& writer) {
        struct Context { Scheduled& stream; Host* reader; } ctx{*this,writer.reader};
        goo_live::Binding binding{&ctx,
            [](void* ptr,const goo_live::Write& edit) {
                auto& s=static_cast<Context*>(ptr)->stream;
                return s.gpu->write(s.last,edit);
            },
            [](void* ptr) {
                auto& s=static_cast<Context*>(ptr)->stream;
                return s.gpu->usage(s.last);
            }};
        writer.owner=&binding;
        writer.migrate=[](void* ptr,const typename Host::Transfer& tx) {
            auto& c=*static_cast<Context*>(static_cast<goo_live::Binding*>(ptr)->context);
            auto& s=c.stream;
            if (!c.reader) return false;
            // Stage the Foil generation until the device accepts the new packet.
            bool rebound=s.gpu->migrate(*c.reader,tx,s.last,[&](uint64 gen,uint64 tick,uint32 stride) {
                return s.sim.request("rebind",gen,tick,0,stride,true);
            });
            if (rebound) goo_commit(s.sim.kernel.plan.get(),0);
            return rebound;
        };
        auto old=last.version.generation;
        auto writes=gpu->write_count();
        gpu->update(writer);
        writer.owner=nullptr;
        return old!=last.version.generation || writes!=gpu->write_count();
    }

    void submit(Residency& cache, Ticks::Tick t, Format format=Format::rgba8_unorm) {
        const bool opening=t.generation!=clockGeneration;
        auto generation=last.version.generation;
        if (opening) {
            check(t.generation>clockGeneration && t.serial==1,"obsolete clock generation");
            clockGeneration=t.generation;
            generation=std::max(generation+1,t.generation);
            goo_release(sim.kernel.plan.get(),0);
            if (last.stride) check(bool(sim.request("rebind",generation,0,0,last.stride)),"restore layout");
        }
        auto packet=sim.request("tick",generation,t.serial);
        check(packet && packet->version.generation==generation &&
              packet->version.revision==t.serial,"invalid dispatch");
        if (!gpu) gpu=std::make_unique<Program>(cache,*packet,format,mesh);
        if (opening) gpu->open(*packet);
#ifdef SCENE_PROVIDERS
        if (opening) {
            providers.reset(*gpu);
            last=*packet;
            last.version.revision=0;
        }
        check(providers.issue(*gpu,last,*packet),"compute dispatch");
#else
        check(gpu->issue(*packet),"clock dispatch");
#endif
        last=std::move(*packet);
        check(clock.submitted(t).status==200,"clock acknowledgement");
    }

    void draw(Target& target, Camera view,std::optional<uint32> projection={}) {
        uint32 settings=projection.value_or(0);
#ifdef SCENE_PROVIDERS
        providers.flush(*gpu,last);
        settings=projection.value_or(providers.drawWord);
#endif
        const auto& v=last.version;
        auto packet=sim.request(mesh?"mesh":"draw",v.generation,v.revision,view,0,false,settings);
        check(packet && gpu->issue(*packet,&target),"scene draw");
    }
};

// Sample on the same thread that owns the queue. Eden receives only
// numbers and names, so keeping a report cannot extend a GPU lifetime.
struct DeviceProbe {
    Residency& cache;
    Scheduled& stream;
    const char* name;
    struct Views {
        unsigned count=0;
        StorageSummary images, layouts;
        void add(const Target& target) {
            images.add(target.surface);
            layouts.add(target.layout);
        }
    };
    std::function<Views()> views;

    static unsigned sample(void* context,PinSession* vm,Value request) {
        // Device residency can lag the active host revision until a draw.
        if (request != 1) return 0;
        return static_cast<DeviceProbe*>(context)->report(vm);
    }
    unsigned report(PinSession* vm) const {
        auto state=cache.deferred();
        auto attached=views();
        auto v=stream.last.version;
#ifdef SCENE_PROVIDERS
        if (stream.providers.local) v=stream.providers.resident.version;
#endif
        unsigned count=0;
        auto write=[&](const char* domain,StorageSummary storage,bool released=false,bool pending=false) {
            if (!storage.bytes) return;
            // Released heaps may span multiple generations. Charge them to
            // the queue until its completion value allows destruction.
            const char* owner=released ? "" : name;
            goo_str(vm,owner,std::strlen(owner));
            goo_str(vm,domain,std::strlen(domain));
            goo_nat(vm,released ? 0 : v.generation);
            goo_nat(vm,released ? 0 : v.revision);
            goo_nat(vm,storage.bytes);
            goo_nat(vm,released ? 0 : attached.count);
            goo_nat(vm,released);
            goo_nat(vm,pending || storage.last>state.completed);
            goo_wrap(vm,0,8);
            ++count;
        };
        if (auto bank=cache.resolve(v)) write("device",{bank->bytes(),bank->last});
        if (stream.gpu) write("frames",stream.gpu->frames());
        write("surfaces",attached.images);
        write("layers",attached.layouts);
        write("retired",{state.waiting.bytes,0},true,true);
        write("retired",{state.ready.bytes,0},true);
        return count;
    }
};
} // namespace scene
