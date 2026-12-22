#pragma once
// Keep the renderer namespace distinct from Enki's goo_text C symbol.
#define goo_text goo_atlas_text
#include "atlas.hpp"
#undef goo_text
#include "document.hpp"

namespace goo_plan {
using goo_scene::Item;
#include "borrow.hpp"

// The same prepared PLAN items, display list and atlas as a gallery window.
// The producer owns the sampled texture and the queue's completion clock.
struct Drawing {
    AtlasSurface native{};
    SceneWindow window;
    std::string source;
    const char *key{};
    gpu::Texture *bound{};
    uint64 used[scene_slots]{};
    uint32 slot=0;
    explicit Drawing(Device *device) : window{device,nullptr,native,{device}} {
        window.view.background=0x0c0d11;
    }
    void prepare(Value items,Value rect) {
        auto &v=window.view;
        v.width=goo_at(rect,2);
        v.height=goo_at(rect,3);
        v.items.clear();
        v.items.reserve(goo_count(items));
        for (unsigned i=0;i<goo_count(items);++i) {
            Borrow item{goo_at(items,i)};
            item.keys=goo_keys(item.payload());
            require(goo_scene::decode_item(item,v.items.emplace_back()),"invalid prepared Goo item");
        }
        ++v.drawing_epoch;
        v.compile_display();
    }
    void bind(const std::string &address,Texture *image,TimelineSemaphore *clock) {
        auto &frames=window.frames;
        if (!bound) {
            source=address;
            key=source.c_str();
            auto &fonts=window.fonts;
            require(!FT_Init_FreeType(&fonts.library),"Goo font library");
            auto face=fonts.face("goo-Sans400");
            require(face && frames.open(face,true,{&key,1}),"Goo atlas");
        }
        require(source==address,"surface address changed");
        if (bound==image) return;
        if (bound) wait_timeline({clock,window.submitted});
        write_texture_descriptor(frames.descriptors,SceneImages::first,image,TextureDescriptorType::sampled);
        bound=image;
    }
    bool encode(SceneBanks &banks,CommandBuffer *cmd,const SwapchainFrame &target,TimelinePoint next,PSO *pso,SamplerDescriptorHeap *samplers) {
        auto &w=window;
        // Other views and compute passes advance the same GPU clock.
        // Rotate local storage independently of that clock.
        if (used[slot]) wait_timeline({next.semaphore,used[slot]});
        used[slot]=next.value;
        float density=float(target.extent.x)/w.view.width;
        if (w.fonts.glyph_density!=density) w.fonts.reset_atlas(density);
        BumpAllocator data(w.frames.slots[slot],get_device_caps(w.device).root_alignment);
        Recording recording{cmd,data};
        ScenePainter paint{banks,w.uses,next,w.view,w.fonts,w.shaped_lines,*w.frames.atlas,
                           recording,nullptr,{},density,target.extent.x,target.extent.y,{}};
        barrier(cmd,Stage::color_output,Access::color_write,Stage::fragment,Access::shader_read);
        bool ok=w.encode(cmd,data,slot,target,paint,pso,samplers);
        slot=(slot+1)%scene_slots;
        w.submitted=next.value;
        return ok;
    }
};
}
