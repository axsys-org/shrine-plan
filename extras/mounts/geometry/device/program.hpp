#pragma once
#include "residency.hpp"
#include <cstring>
#include <fstream>

namespace scene {
struct Packet {
    Version version;
    std::string shader;
    uint32 count, stride, width, multiplicity;
    std::vector<uint32> arguments;
};

struct StorageSummary {
    uint64 bytes=0, last=0;
    void add(const Storage& storage) {
        bytes+=storage.bytes();
        if (storage.last>last) last=storage.last;
    }
};

struct Target {
    Residency& cache;
    Storage surface;
    Storage layout;
    uint32x2 extent{};
    uint32 layers=0;
    uint32 side;
    bool initialized = false;
    Swapchain* chain = nullptr;
    float zoom = 1;
    Target(Residency& owner, Swapchain* swap) : cache(owner), side(0), chain(swap) { check(chain,"swapchain"); }
    explicit Target(Residency& owner, uint32 size=512) : cache(owner), side(size) {
        auto* device = owner.device;
        TextureDesc desc{.extent={side,side,1},.usage=TextureUsage::color_attachment|TextureUsage::transfer_source|TextureUsage::sampled};
        surface.textures = create_texture_heap(device,get_texture_size_align(device,desc).size);
        check(surface.textures.owner,"texture heap");
        surface.texture = create_texture(device,desc,surface.textures,0);
        if (surface.texture) surface.color = create_render_view(surface.texture);
        if (!surface.color) {
            surface.destroy();
            throw std::runtime_error("color attachment");
        }
    }
    Target(const Target&) = delete;
    SwapchainFrame begin(CommandBuffer* cmd) {
        if (chain) return acquire_swapchain(cmd,chain);
        if (!initialized) initialize_texture(cmd,surface.texture);
        else barrier(cmd,Stage::color_output|Stage::transfer|Stage::fragment,
                     Access::color_write|Access::transfer_read|Access::shader_read,
                     Stage::color_output,Access::color_write);
        initialized=true;
        return {.render_view=surface.color,.extent={side,side}};
    }
    ~Target() { cache.retire(layout); cache.retire(surface); }
};

class Program {
    Residency& cache;
    Device* device;
    std::string shader;
    uint32 threads;
    PSO *compute, *graphics;
    struct Slot {
        CommandPool* pool;
        Storage root;
    };
    Slot slots[8]{};
    unsigned cursor = 0;

public:
    static std::vector<char> code(const char* name) {
        std::ifstream file(name,std::ios::binary | std::ios::ate);
        check(file && file.tellg()>0,"shader package");
        std::vector<char> bytes(size_t(file.tellg()));
        file.seekg(0);
        check(bool(file.read(bytes.data(),bytes.size())),"shader read");
        return bytes;
    }

    Program(Residency& owner, const Packet& first, Format format=Format::rgba8_unorm)
        : cache(owner), device(cache.device), shader(first.shader), threads(first.width) {
        auto c = code("program.compute"), v = code("program.vertex"), f = code("program.fragment");
        compute = create_compute_pso(device,{.code={c.data(),c.size()},.entry_point="computeMain",.threadgroup_size={threads,1,1}});
        graphics = create_graphics_pso(device,{
            .vertex={.code={v.data(),v.size()},.entry_point="vertexMain"},
            .fragment={.code={f.data(),f.size()},.entry_point="fragmentMain"},
            .color_targets={{.format=format}}});
        check(compute && graphics,"pipelines");
        for (auto& slot : slots) {
            slot.pool = create_command_pool(device);
            slot.root.buffer = create_gpu_heap(device,256);
            check(slot.pool && slot.root.buffer.owner,"frame slot");
        }
    }
    Program(const Program&) = delete;
    ~Program() {
        for (auto& slot : slots) {
            cache.wait(slot.root.last);
            slot.root.destroy();
            destroy_command_pool(slot.pool);
        }
        destroy_pso(graphics);
        destroy_pso(compute);
    }

    StorageSummary frames() const {
        StorageSummary result;
        for (const auto& slot : slots) result.add(slot.root);
        return result;
    }

    Slot& acquire() {
        Slot& slot = slots[cursor++ % std::size(slots)];
        cache.wait(slot.root.last);
        reset_command_pool(slot.pool);
        return slot;
    }

    // Only the producer creates or advances a generation. Views never allocate
    // a simulation buffer and never replay ticks missed between renders.
    void open(const Packet& p, TimelinePoint gate={}) {
        Version base = p.version;
        base.revision = 0;
        const uint64 size = uint64(p.count)*p.stride;
        check(p.version.revision==1 && cache.mount(base,size),"stale generation");
        auto* bank = cache.resolve(base);
        Storage upload{.buffer=create_gpu_heap(device,size)};
        check(upload.buffer.owner,"initial upload");
        std::memset(upload.buffer.range.cpu,0,size);
        auto& slot = acquire();
        auto cmd = begin_commands(slot.pool);
        copy_memory(cmd,gpu_range(upload.buffer),gpu_range(bank->buffer));
        barrier(cmd,Stage::transfer,Access::transfer_write,Stage::compute,Access::shader_read|Access::shader_write);
        cache.submit_one(cmd,{bank,&slot.root,&upload},gate);
        cache.retire(upload);
    }

    bool issue(const Packet& p, Target* view=nullptr) {
        auto required = p.version;
        if (!required.revision) return false;
        if (!view) --required.revision;
        auto* bank = cache.resolve(required);
        if (!bank || p.shader!=shader || (!view && (threads!=p.width || uint64(p.count)*p.stride!=bank->buffer.range.size))) return false;
        if (view && (&view->cache!=&cache || (!view->chain && !view->surface.color) || p.stride)) return false;
        auto& slot = acquire();
        const auto root = slot.root.buffer.range;
        auto pointer = bank->buffer.range.gpu;
        const size_t bytes = p.arguments.size()*sizeof(uint32);
        check(sizeof pointer + bytes <= root.size,"root overflow");
        std::memcpy(root.cpu,&pointer,sizeof pointer);
        std::memcpy(root.cpu+sizeof pointer,p.arguments.data(),bytes);
        auto cmd = begin_commands(slot.pool);
        if (!view) {
            barrier(cmd,Stage::vertex|Stage::compute|Stage::transfer,Access::shader_read|Access::shader_write|Access::transfer_read,
                    Stage::compute,Access::shader_read|Access::shader_write);
            bind_pso(cmd,compute);
            dispatch(cmd,root.gpu,{p.multiplicity,1,1});
            barrier(cmd,Stage::compute,Access::shader_write,Stage::vertex|Stage::transfer,Access::shader_read|Access::transfer_read);
            auto serial = cache.submit_one(cmd,{bank,&slot.root});
            check(cache.publish(p.version,serial),"publish after dispatch");
        } else {
            auto& surface = view->surface;
            auto frame=view->begin(cmd);
            if (!frame.render_view) { end_commands(cmd); return true; }
            begin_render_pass(cmd,{.colors={{.render_view=frame.render_view,.load=LoadOp::clear}}});
            if (view->chain || view->zoom!=1) {
                float w=frame.extent.x, h=frame.extent.y, side=std::min(w,h)*view->zoom;
                set_viewport(cmd,{.x=(w-side)*.5f,.y=(h-side)*.5f,.width=side,.height=side});
            }
            bind_pso(cmd,graphics);
            draw(cmd,root.gpu,p.width,p.multiplicity);
            end_render_pass(cmd);
            cache.submit_one(cmd,{bank,&slot.root,&surface},{},view->chain!=nullptr);
        }
        return true;
    }

    std::vector<byte> read(Storage& storage, uint64 size) {
        auto& slot = acquire();
        auto dst = create_gpu_heap(device,size,MemoryType::readback);
        check(dst.owner,"readback");
        auto cmd = begin_commands(slot.pool);
        if (storage.texture) {
            barrier(cmd,Stage::color_output,Access::color_write,Stage::transfer,Access::transfer_read);
            copy_texture_to_memory(cmd,storage.texture,gpu_range(dst));
        } else copy_memory(cmd,gpu_range(storage.buffer),gpu_range(dst));
        barrier(cmd,Stage::transfer,Access::transfer_write,Stage::host,Access::host_read);
        cache.wait(cache.submit_one(cmd,{&storage,&slot.root}));
        std::vector<byte> bytes(dst.range.cpu,dst.range.cpu+size);
        destroy_gpu_heap(dst);
        return bytes;
    }
};
}
