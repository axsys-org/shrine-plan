#pragma once
#include "kernel.hpp"
#ifdef SCENE_PROVIDERS
#include "providers.hpp"
#include "drawing.hpp"
#endif

namespace paint_pin {
#include "composite.h"
}

namespace scene {
// Immutable descriptors follow their texture. Layout buffers follow the
// destination and survive camera motion, replacement and producer ticks.
class Compositor {
    Residency& cache;
#ifdef SCENE_PROVIDERS
    Kernel paint{paint_pin::bundle,sizeof(paint_pin::bundle),paint_pin::hash,8};
    SceneBanks banks;
    Providers& bindings;
public:
    struct View {
        uint64 revision=UINT64_MAX;
        Camera camera{0};
        uint32 settings=0;
        goo_plan::Drawing drawing;
        explicit View(Device* device):drawing(device) {}
        unsigned status=0;
    };
private:
    std::map<unsigned,View> views;
#else
    Kernel paint{paint_pin::bundle,sizeof(paint_pin::bundle),paint_pin::hash};
#endif
    PSO* pipeline=nullptr;
    SamplerDescriptorHeap* sampler=nullptr;
    uint64 last=0;

#ifndef SCENE_PROVIDERS
    void arrange(Target& dst,uint32x2 size,Value layers) {
        auto count=goo_count(layers);
        check(count && count<=65535,"layer count");
        constexpr size_t stride=12;
        std::vector<uint32> words;
        words.reserve(count*stride);
        for (unsigned i=0;i<count;++i) {
            auto row=goo_at(layers,i);
            check(goo_count(row)==stride,"surface ABI");
            for (unsigned j=0;j<stride;++j) {
                auto word=goo_at(row,j);
                check(word<=UINT32_MAX,"surface word");
                words.push_back(uint32(word));
            }
        }
        auto bytes=words.size()*sizeof(uint32);
        auto heap=create_gpu_heap(cache.device,16+bytes);
        check(heap.owner,"surface layout");
        auto pointer=static_cast<byte*>(heap.range.gpu)+16;
        static_assert(sizeof(pointer)==8 && sizeof(size)==8);
        std::memcpy(heap.range.cpu,&pointer,8);
        std::memcpy(heap.range.cpu+8,&size,8);
        std::memcpy(heap.range.cpu+16,words.data(),bytes);
        cache.retire(dst.layout);
        dst.layout.buffer=heap;
        dst.extent=size;
        dst.layers=count;
    }
#endif
public:
    template<class Host> bool update(Host& host) {
        return host.poll(pipeline,{cache.clock,last});
    }
#ifdef SCENE_PROVIDERS
    static constexpr bool controls_view=true;
    Compositor(Residency& owner,Format format,Providers& source) : cache(owner),bindings(source) {
#else
    static constexpr bool controls_view=false;
    Compositor(Residency& owner,Format format) : cache(owner) {
#endif
#ifdef SCENE_PROVIDERS
        if (!SDL_getenv("PETAFAB_FONT_DIR")) SDL_setenv_unsafe("PETAFAB_FONT_DIR",".",0);
        canvas_format=format;
        pipeline=::pipeline(cache.device,nullptr);
#else
        pipeline=Program::load(cache.device,"composite.vertex",format);
#endif
        check(pipeline,"surface pipeline");
        sampler=create_sampler_descriptor_heap(cache.device,controls_view?2:1);
        if (!sampler) { destroy_pso(pipeline); throw std::runtime_error("surface sampler"); }
        if (controls_view) write_sampler_descriptor(sampler,0,{.min_filter=Filter::nearest,.mag_filter=Filter::nearest,
            .address_u=AddressMode::clamp_to_edge,.address_v=AddressMode::clamp_to_edge});
        write_sampler_descriptor(sampler,controls_view?1:0,{.min_filter=Filter::linear,.mag_filter=Filter::linear,
            .address_u=AddressMode::clamp_to_edge,.address_v=AddressMode::clamp_to_edge});
    }
    Compositor(const Compositor&)=delete;
    ~Compositor() {
        cache.wait(last);
        destroy_sampler_descriptor_heap(sampler);
        destroy_pso(pipeline);
    }

#ifdef SCENE_PROVIDERS
    // Only consume a fresh display list when Foil publishes one.
    bool input(Target& dst,unsigned view,const char* action,unsigned x=0,unsigned y=0) {
        auto size=dst.extent;
        if (!size.x || !size.y) return false;
        auto& current=views.try_emplace(view,cache.device).first->second;
        auto vm=paint.plan.get();
        goo_begin(vm,view);
        goo_str(vm,action,std::strlen(action));
        for (auto n:{size.x,size.y,x,y,view}) goo_nat(vm,n);
        goo_nat(vm,bindings.selected);
        goo_nat(vm,bindings.drawWord);
        goo_nat(vm,bindings.revision);
        for (auto n:bindings.choices) goo_nat(vm,n);
        goo_wrap(vm,0,bindings.choices.size());
        goo_wrap(vm,0,4);
        auto frame=goo_run(vm);
        check(goo_count(frame)==5,"invalid Goo projection");
        goo_commit(vm,view);
        auto items=goo_at(frame,4);
        if (goo_count(items)) current.drawing.prepare(items,goo_at(frame,2));
        auto pose=Camera(goo_at(frame,0));
        auto look=goo_at(frame,1);
        bool changed=current.settings!=look || current.camera.yaw!=pose.yaw || current.camera.selection!=pose.selection;
        current.camera=pose;
        current.settings=look;
        if (goo_count(items)) current.revision=bindings.revision;
        auto edit=goo_at(frame,3);
        if (goo_count(edit)) current.status=bindings.edit(edit);
        return changed || goo_count(items) || goo_count(edit);
    }
    const View& project(Target& dst,unsigned view,uint32x2 size) {
        auto& v=views.try_emplace(view,cache.device).first->second;
        if (v.revision!=bindings.revision || dst.extent.x!=size.x || dst.extent.y!=size.y) {
            dst.extent=size;
            input(dst,view,v.revision==UINT64_MAX?"mount":"layout");
        }
        return v;
    }
    void detach(unsigned view) {
        if (auto v=views.find(view);v!=views.end()) {
            cache.wait(v->second.drawing.window.submitted);
            views.erase(v);
        }
        goo_release(paint.plan.get(),view);
    }
#else
    // The view slot belongs to the mount. Foil returns no layers for
    // unhandled events, leaving both the parent gesture and upload alone.
    bool input(Target& dst,unsigned view,const char* action,unsigned x=0,unsigned y=0) {
        auto size=dst.extent;
        if (!size.x || !size.y) return false;
        auto layers=paint.step(view,action,size.x,size.y,x,y);
        if (!goo_count(layers)) return false;
        arrange(dst,size,layers);
        return true;
    }

    void detach(unsigned view) { goo_release(paint.plan.get(),view); }

#endif
    void draw(Program& gpu,Target& src,Target& dst,unsigned view=0) {
        auto& image=src.surface;
        check(&src!=&dst && &src.cache==&cache && &dst.cache==&cache && src.initialized && image.texture,"surface source");
#ifndef SCENE_PROVIDERS
        if (!image.sampled) {
            image.sampled=create_texture_descriptor_heap(cache.device,1);
            check(image.sampled,"surface descriptor");
            write_texture_descriptor(image.sampled,0,image.texture,TextureDescriptorType::sampled);
        }
#endif
        auto& slot=gpu.acquire();
        auto cmd=begin_commands(slot.pool);
        auto frame=dst.begin(cmd);
        if (!frame.render_view) { end_commands(cmd); return; }
        auto size=frame.extent;
#ifdef SCENE_PROVIDERS
        project(dst,view,size);
        auto& drawing=views.at(view).drawing;
        drawing.bind(src.address,image.texture,cache.clock);
        bool ok=drawing.encode(banks,cmd,frame,cache.next_use(),pipeline,sampler);
        last=cache.submit_one(cmd,{&image,&dst.surface,&slot.root},{},dst.chain!=nullptr);
        check(ok,"Goo display list");
#else
        if (dst.extent.x!=size.x || dst.extent.y!=size.y)
            arrange(dst,size,paint.step(view,"layout",size.x,size.y));
        auto root=dst.layout.buffer.range.gpu;
        barrier(cmd,Stage::color_output,Access::color_write,Stage::fragment,Access::shader_read);
        set_texture_descriptor_heap(cmd,image.sampled);
        set_sampler_descriptor_heap(cmd,sampler);
        begin_render_pass(cmd,{.colors={{.render_view=frame.render_view,.load=LoadOp::clear}}});
        bind_pso(cmd,pipeline);
        gpu::draw(cmd,root,6,dst.layers);
        end_render_pass(cmd);
        last=cache.submit_one(cmd,{&image,&dst.surface,&dst.layout,&slot.root},{},dst.chain!=nullptr);
#endif
    }
};
}
