#pragma once
#include "kernel.hpp"

namespace paint_pin {
#include "composite.h"
}

namespace scene {
// Immutable descriptors follow their texture. Layout buffers follow the
// destination and survive camera motion, replacement and producer ticks.
class Compositor {
    Residency& cache;
    Kernel paint{paint_pin::bundle,sizeof(paint_pin::bundle),paint_pin::hash};
    PSO* pipeline=nullptr;
    SamplerDescriptorHeap* sampler=nullptr;
    uint64 last=0;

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
public:
    Compositor(Residency& owner,Format format) : cache(owner) {
        auto v=Program::code("composite.vertex"),f=Program::code("composite.fragment");
        const BlendComponentState blend{.source=BlendFactor::one,.destination=BlendFactor::one_minus_source_alpha};
        pipeline=create_graphics_pso(cache.device,{
            .vertex={.code={v.data(),v.size()},.entry_point="vertexMain"},
            .fragment={.code={f.data(),f.size()},.entry_point="fragmentMain"},
            .color_targets={{.format=format,.blend={.enabled=true,.color=blend,.alpha=blend}}}});
        check(pipeline,"surface pipeline");
        sampler=create_sampler_descriptor_heap(cache.device,1);
        if (!sampler) { destroy_pso(pipeline); throw std::runtime_error("surface sampler"); }
        write_sampler_descriptor(sampler,0,{.min_filter=Filter::linear,.mag_filter=Filter::linear,
            .address_u=AddressMode::clamp_to_edge,.address_v=AddressMode::clamp_to_edge});
    }
    Compositor(const Compositor&)=delete;
    ~Compositor() {
        cache.wait(last);
        destroy_sampler_descriptor_heap(sampler);
        destroy_pso(pipeline);
    }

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

    void draw(Program& gpu,Target& src,Target& dst,unsigned view=0) {
        auto& image=src.surface;
        check(&src!=&dst && &src.cache==&cache && &dst.cache==&cache && src.initialized && image.texture,"surface source");
        if (!image.sampled) {
            image.sampled=create_texture_descriptor_heap(cache.device,1);
            check(image.sampled,"surface descriptor");
            write_texture_descriptor(image.sampled,0,image.texture,TextureDescriptorType::sampled);
        }
        auto& slot=gpu.acquire();
        auto cmd=begin_commands(slot.pool);
        auto frame=dst.begin(cmd);
        if (!frame.render_view) { end_commands(cmd); return; }
        auto size=frame.extent;
        if (dst.extent.x!=size.x || dst.extent.y!=size.y)
            arrange(dst,size,paint.step(view,"layout",size.x,size.y));
        barrier(cmd,Stage::color_output,Access::color_write,Stage::fragment,Access::shader_read);
        set_texture_descriptor_heap(cmd,image.sampled);
        set_sampler_descriptor_heap(cmd,sampler);
        begin_render_pass(cmd,{.colors={{.render_view=frame.render_view,.load=LoadOp::clear}}});
        bind_pso(cmd,pipeline);
        gpu::draw(cmd,dst.layout.buffer.range.gpu,6,dst.layers);
        end_render_pass(cmd);
        last=cache.submit_one(cmd,{&image,&dst.surface,&dst.layout,&slot.root},{},dst.chain!=nullptr);
    }
};
}
