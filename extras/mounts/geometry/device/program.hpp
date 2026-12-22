#pragma once
#include "residency.hpp"
#include "live-data.hpp"
#include "petafab/pipeline.h"
#include <filesystem>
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
    std::string address;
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
    uint64 last_dispatch = 0, last_draw = 0;
    bool mesh;
    struct Slot {
        CommandPool* pool;
        Storage root;
        PSO* transient=nullptr;
    };
    Slot slots[8]{};
    unsigned cursor = 0;
    struct Block {
        uint32 previous;
        struct Fixup { uint32 offset,target,addend; };
        std::vector<byte> bytes;
        std::vector<Fixup> pointers;
    };
    struct Allocation {
        uint32 offset,stride;
        size_t first;
        std::vector<Block> blocks{};
    };
    std::vector<Allocation> layout;
    goo_live::Usage traffic;
    Storage staging;

    // Host snapshots contain only flat records. Device addresses in a
    // graph cannot be transferred independently of the heaps they name.
    Storage* flat_bank(const Packet& p) {
        auto* bank=cache.resolve(p.version);
        if (!bank || !bank->owned.empty() || p.shader!=shader || p.width!=threads ||
            uint64(p.count)*p.stride!=bank->buffer.range.size) return nullptr;
        return bank;
    }

    void copy_to_bank(CommandBuffer* cmd,GpuRange src,GpuRange dst) {
        auto stages=(mesh?Stage::mesh:Stage::vertex)|Stage::fragment|Stage::compute|Stage::transfer;
        auto access=Access::shader_read|Access::shader_write|Access::transfer_read|Access::transfer_write;
        barrier(cmd,stages,access,Stage::transfer,Access::transfer_write);
        copy_memory(cmd,src,dst);
        barrier(cmd,Stage::transfer,Access::transfer_write,stages,access);
    }

    uint64 upload_bank(Storage& bank,Storage& upload,TimelinePoint gate={}) {
        auto& slot=acquire();
        auto cmd=begin_commands(slot.pool);
        copy_to_bank(cmd,gpu_range(upload.buffer),gpu_range(bank.buffer));
        return cache.submit_one(cmd,{&bank,&slot.root,&upload},gate);
    }

    // Allocate all destinations before wiring any edge. Reused heaps
    // change owners only after the transaction is certain to submit.
    bool allocate(Storage& storage,uint32 count,const std::vector<Allocation>& fields,Storage* old=nullptr) {
        for (const auto& field:fields) {
            if (field.blocks.empty()) {
                auto heap=create_gpu_heap(device,uint64(count)*field.stride,MemoryType::gpu_only);
                if (!heap.owner) { storage.destroy(); return false; }
                storage.owned.push_back({heap.range,heap.owner});
            }
            for (const auto& block:field.blocks) {
                if (old && block.previous) { storage.owned.emplace_back(); continue; }
                auto heap=cache.allocate_node(block.bytes.size());
                if (!heap.owner) { storage.destroy(); return false; }
                storage.owned.push_back(heap);
            }
        }
        for (const auto& field:fields) {
            for (size_t i=0;i<field.blocks.size();++i) {
                const auto& block=field.blocks[i];
                if (old && block.previous)
                    storage.owned[field.first+i]=std::exchange(old->owned[block.previous-1],{});
            }
            for (size_t i=0;i<field.blocks.size();++i) {
                const auto& block=field.blocks[i];
                if (old && block.previous) continue;
                auto range=storage.owned[field.first+i].range;
                memcpy(range.cpu,block.bytes.data(),block.bytes.size());
                for (auto p:block.pointers) {
                    auto target=storage.owned[field.first+p.target].range.gpu;
                    auto address=reinterpret_cast<uintptr_t>(target)+p.addend;
                    memcpy(range.cpu+p.offset,&address,sizeof address);
                }
            }
        }
        return true;
    }

public:
    template<class Host> bool update(Host& host) {
        return host.poll(compute,{cache.clock,last_dispatch});
    }
    template<class Host> bool update_draw(Host& host) {
        return host.poll(graphics,{cache.clock,last_draw});
    }
    static std::vector<char> code(const char* name) {
        std::ifstream file(name,std::ios::binary | std::ios::ate);
        check(file && file.tellg()>0,"shader package");
        std::vector<char> bytes(size_t(file.tellg()));
        file.seekg(0);
        check(bool(file.read(bytes.data(),bytes.size())),"shader read");
        return bytes;
    }

    static PSO* load(Device* device, const char* asset, Format format=Format::undefined) {
        static constexpr petafab::PipelineBinding bindings[]={
#include "live-bindings.h"
        };
        for (auto& b:bindings) if (!strcmp(asset,b.asset)) {
            auto v=code(asset);
            std::vector<char> f;
            ShaderStage pixel{};
            if (*b.pixel) {
                f=code(std::filesystem::path(asset).replace_extension(".fragment").c_str());
                pixel={.code={f.data(),f.size()},.entry_point=b.pixel};
            }
            return b.pipeline.create(device,{.code={v.data(),v.size()},.entry_point=b.entry,
                .threadgroup_size={b.pipeline.width,1,1}},pixel,format);
        }
        throw std::runtime_error("unpublished pipeline");
    }

    Program(Residency& owner, const Packet& first, Format format=Format::rgba8_unorm,bool use_mesh=false)
        : cache(owner), device(cache.device), shader(first.shader), threads(first.width),mesh(use_mesh) {
        compute=load(device,"program.compute");
        graphics=load(device,mesh?"program.mesh":"program.vertex",format);
        check(compute && graphics,"pipelines");
        for (auto& slot : slots) {
            slot.pool = create_command_pool(device);
            slot.root.buffer = create_gpu_heap(device,256);
            check(slot.pool && slot.root.buffer.owner,"frame slot");
        }
    }
    Program(const Program&) = delete;
    ~Program() {
        cache.retire(staging);
        for (auto& slot : slots) {
            cache.wait(slot.root.last);
            if (slot.transient) destroy_pso(slot.transient);
            slot.root.destroy();
            destroy_command_pool(slot.pool);
        }
        destroy_pso(graphics);
        destroy_pso(compute);
    }

    StorageSummary frames() const {
        StorageSummary result;
        result.add(staging);
        for (const auto& slot : slots) result.add(slot.root);
        return result;
    }

    Slot& acquire() {
        Slot& slot = slots[cursor++ % std::size(slots)];
        cache.wait(slot.root.last);
        if (slot.transient) destroy_pso(std::exchange(slot.transient,nullptr));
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
        check(allocate(*bank,p.count,layout),"device graph allocation");
        Storage upload{.buffer=create_gpu_heap(device,size)};
        check(upload.buffer.owner,"initial upload");
        std::memset(upload.buffer.range.cpu,0,size);
        // A new clock starts without a migration source. Seed only the
        // owning pointers in the initial upload. The kernel wires its edges.
        for (const auto& field:layout) {
            auto offset=field.offset;
            auto stride=field.blocks.empty()?field.stride:0;
            auto address=reinterpret_cast<uintptr_t>(bank->owned[field.first].range.gpu);
            for (size_t i=0;i<p.count;++i,address+=stride)
                memcpy(upload.buffer.range.cpu+i*p.stride+offset,&address,sizeof address);
        }
        upload_bank(*bank,upload,gate);
        cache.retire(upload);
    }

    void release_upload() { cache.retire(staging); }

    std::vector<byte> export_state(const Packet& p) {
        auto* bank=flat_bank(p);
        if (!bank) return {};
        return read(*bank,bank->buffer.range.size);
    }

    // Queue one copy after previous readers. The next draw or dispatch
    // uses the same allocation, without waiting on the host for completion.
    template<class Write>
    bool import_state(const Packet& prior,const Packet& next,Write write) {
        auto* bank=flat_bank(prior);
        const auto& from=prior.version;
        const auto& to=next.version;
        if (!bank || from.address!=to.address || from.generation!=to.generation || from.revision>=to.revision ||
            prior.count!=next.count || prior.stride!=next.stride ||
            prior.shader!=next.shader || prior.width!=next.width) return false;
        auto size=bank->buffer.range.size;
        // A slow reader must never make us overwrite an in-flight upload.
        if (staging.buffer.owner && (staging.buffer.range.size!=size ||
            staging.last>timeline_completed_value(cache.clock))) release_upload();
        if (!staging.buffer.owner) staging.buffer=create_gpu_heap(device,size);
        if (!staging.buffer.owner) return false;
        write(reinterpret_cast<char*>(staging.buffer.range.cpu),size);
        auto serial=upload_bank(*bank,staging);
        check(cache.publish(to,serial,to.revision-from.revision),"publish after import");
        return true;
    }

    template<class Host,class Transfer,class Rebind>
    bool migrate(Host& consumer,const Transfer& tx,Packet& active,Rebind rebind) {
        auto* old=cache.resolve(active.version);
        if (!old || active.version.address!=tx.address || active.stride!=tx.before ||
            !active.count || !tx.threads || !tx.after || (!tx.reader && tx.before!=tx.after) || !tx.kernel ||
            old->buffer.range.size!=uint64(active.count)*tx.before) return false;
        struct TransferRoot { void *src,*dst; uint32 count,pad[3]; };
        static_assert(sizeof(TransferRoot)==32);
        if (tx.images.size!=tx.owned.size) return false;
        size_t total=0;
        std::vector<bool> reused(old->owned.size());
        std::vector<Allocation> fields;
        fields.reserve(tx.owned.size);
        for (size_t i=0;i<tx.owned.size;++i) {
            auto [offset,stride]=tx.owned.data[i];
            if (!stride || offset+sizeof(void*)>tx.after) return false;
            const auto& image=tx.images.data[i];
            if (image.source>layout.size()) return false;
            auto& field=fields.emplace_back(Allocation{offset,stride,total});
            total+=std::max<size_t>(1,image.blocks.size);
            field.blocks.reserve(image.blocks.size);
            for (size_t j=0;j<image.blocks.size;++j) {
                const auto& block=image.blocks.data[j];
                Block item{};
                if (block.previous) {
                    if (!image.source) return false;
                    const auto& prior=layout[image.source-1];
                    if (block.previous>prior.blocks.size()) return false;
                    auto index=prior.first+block.previous-1;
                    if (reused[index]) return false;
                    reused[index]=true;
                    item.previous=uint32(index+1);
                }
                if (!block.bytes.size) return false;
                item.bytes.assign(block.bytes.data,block.bytes.data+block.bytes.size);
                for (size_t k=0;k<block.pointers.size;++k) {
                    auto p=block.pointers.data[k];
                    if (size_t(p.offset)+sizeof(void*)>block.bytes.size || p.target>=image.blocks.size ||
                        p.addend>image.blocks.data[p.target].bytes.size) return false;
                    item.pointers.push_back({p.offset,p.target,p.addend});
                }
                // A retained pointer is valid only if its target kept the same allocation.
                if (block.previous) {
                    const auto& was=layout[image.source-1].blocks[block.previous-1];
                    if (was.bytes!=item.bytes || was.pointers.size()!=item.pointers.size()) return false;
                    for (size_t k=0;k<item.pointers.size();++k) {
                        auto a=was.pointers[k],b=item.pointers[k];
                        if (a.offset!=b.offset || a.addend!=b.addend ||
                            image.blocks.data[b.target].previous!=a.target+1) return false;
                    }
                }
                field.blocks.push_back(std::move(item));
            }
        }
        auto next=rebind(active.version.generation+1,active.version.revision,tx.after);
        if (!next || next->count!=active.count || next->stride!=tx.after || next->shader!=shader ||
            next->version.address!=active.version.address || next->version.generation!=active.version.generation+1 ||
            next->version.revision!=active.version.revision) return false;

        auto& slot=acquire();
        auto required=sizeof(TransferRoot)+sizeof(void*)*fields.size();
        if (required>slot.root.buffer.range.size) {
            auto buffer=create_gpu_heap(device,required);
            if (!buffer.owner) return false;
            slot.root.destroy();
            slot.root.buffer=buffer;
        }
        Storage fresh{.buffer=create_gpu_heap(device,uint64(active.count)*tx.after,MemoryType::gpu_only)};
        fresh.owned.reserve(total);
        if (!fresh.buffer.owner || !allocate(fresh,active.count,fields,old)) return false;
        const TransferRoot args{old->buffer.range.gpu,fresh.buffer.range.gpu,active.count,{}};
        auto root=slot.root.buffer.range;
        memcpy(root.cpu,&args,sizeof args);
        for (size_t i=0;i<fields.size();++i)
            memcpy(root.cpu+sizeof args+i*sizeof(void*),&fresh.owned[fields[i].first].range.gpu,sizeof(void*));
        auto cmd=begin_commands(slot.pool);
        auto readers=mesh?Stage::mesh:Stage::vertex;
        barrier(cmd,readers|Stage::compute|Stage::transfer,Access::shader_read|Access::shader_write|Access::transfer_read,
                Stage::compute,Access::shader_read|Access::shader_write);
        bind_pso(cmd,tx.kernel);
        dispatch(cmd,root.gpu,{1+(args.count-1)/tx.threads,1,1});
        barrier(cmd,Stage::compute,Access::shader_write,readers|Stage::compute|Stage::transfer,
                Access::shader_read|Access::shader_write|Access::transfer_read);
        slot.transient=tx.kernel;
        cache.submit_one(cmd,{old,&fresh,&slot.root});
        cache.replace(active.version,next->version,fresh);
        layout=std::move(fields);
        active=std::move(*next);
        traffic.nodes=traffic.node_bytes=0;
        for (const auto& field:layout)
            for (const auto& block:field.blocks) { ++traffic.nodes; traffic.node_bytes+=block.bytes.size(); }
        ++traffic.migrations;
        traffic.last_bytes=0;
        if (tx.reader) consumer.adopt(graphics,tx.reader,{cache.clock,last_draw});
        return true;
    }

    uint64 write_count() const { return traffic.writes; }
    goo_live::Usage usage(const Packet& p) const {
        auto u=traffic;
        u.records=p.count;
        u.root_bytes=uint64(p.count)*p.stride;
        u.heaps=cache.page_count();
        u.reserved=cache.reserved();
        return u;
    }

    // Queue the copy after earlier readers, including other cameras. The
    // staging slot and destination share the same submission timeline.
    bool write(const Packet& p,const goo_live::Write& edit) {
        auto* bank=cache.resolve(p.version);
        if (!bank || edit.group>=layout.size()) return false;
        auto& field=layout[edit.group];
        if (edit.node>=field.blocks.size()) return false;
        auto& block=field.blocks[edit.node];
        const size_t at=edit.offset, bytes=edit.data.size;
        if (!bytes || (at|bytes)%4 || at>block.bytes.size() || bytes>block.bytes.size()-at) return false;
        for (auto fix:block.pointers)
            if (at<fix.offset+sizeof(void*) && fix.offset<at+bytes) return false;
        auto dst=bank->owned[field.first+edit.node].range;
        auto& slot=acquire();
        auto src=slot.root.buffer.range;
        if (bytes>src.size) return false;
        memcpy(src.cpu,edit.data.data,bytes);
        auto cmd=begin_commands(slot.pool);
        copy_to_bank(cmd,{src.gpu,bytes},{dst.gpu+at,bytes});
        cache.submit_one(cmd,{bank,&slot.root});
        // Reopening the producer seeds the most recently committed value.
        memcpy(block.bytes.data()+at,edit.data.data,bytes);
        ++traffic.writes;
        traffic.transferred+=bytes;
        traffic.last_bytes=bytes;
        return true;
    }

    bool issue(const Packet& p, Target* view=nullptr,TimelinePoint gate={}) {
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
            const auto reader=mesh ? Stage::mesh : Stage::vertex;
            barrier(cmd,reader|Stage::compute|Stage::transfer,Access::shader_read|Access::shader_write|Access::transfer_read,
                    Stage::compute,Access::shader_read|Access::shader_write);
            bind_pso(cmd,compute);
            dispatch(cmd,root.gpu,{p.multiplicity,1,1});
            barrier(cmd,Stage::compute,Access::shader_write,reader|Stage::transfer,Access::shader_read|Access::transfer_read);
            auto serial = cache.submit_one(cmd,{bank,&slot.root});
            last_dispatch=serial;
            check(cache.publish(p.version,serial),"publish after dispatch");
        } else {
            auto& surface = view->surface;
            auto frame=view->begin(cmd);
            if (!frame.render_view) { end_commands(cmd); return true; }
            view->address=p.shader;
            begin_render_pass(cmd,{.colors={{.render_view=frame.render_view,.load=LoadOp::clear,.clear={0,0,0,view->chain?1.f:0.f}}}});
            if (view->chain || view->zoom!=1) {
                float w=frame.extent.x, h=frame.extent.y, side=std::min(w,h)*view->zoom;
                set_viewport(cmd,{.x=(w-side)*.5f,.y=(h-side)*.5f,.width=side,.height=side});
            }
            bind_pso(cmd,graphics);
            if (mesh) draw_meshlets(cmd,root.gpu,{p.width,p.multiplicity,1});
            else draw(cmd,root.gpu,p.width,p.multiplicity);
            end_render_pass(cmd);
            last_draw=cache.submit_one(cmd,{bank,&slot.root,&surface},gate,view->chain!=nullptr);
        }
        return true;
    }

    std::vector<byte> read(Storage& storage, uint64 size,const Region* part=nullptr) {
        auto& slot = acquire();
        auto dst = create_gpu_heap(device,size,MemoryType::readback);
        check(dst.owner,"readback");
        auto cmd = begin_commands(slot.pool);
        if (storage.texture) {
            barrier(cmd,Stage::color_output,Access::color_write,Stage::transfer,Access::transfer_read);
            copy_texture_to_memory(cmd,storage.texture,gpu_range(dst));
        } else copy_memory(cmd,gpu_range(part?part->range:storage.buffer.range),gpu_range(dst));
        barrier(cmd,Stage::transfer,Access::transfer_write,Stage::host,Access::host_read);
        cache.wait(cache.submit_one(cmd,{&storage,&slot.root}));
        std::vector<byte> bytes(dst.range.cpu,dst.range.cpu+size);
        destroy_gpu_heap(dst);
        return bytes;
    }
};
}
