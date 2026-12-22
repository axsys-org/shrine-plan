#pragma once
#include <NoGraphicsAPI/NoGraphicsAPI.hpp>
#include <NoGraphicsAPIUtility/heap_allocator.hpp>
#include <list>
#include <map>
#include <string>
#include <vector>
#include <stdexcept>
#include <utility>

namespace scene {
using namespace gpu;

inline void check(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}

struct Version {
    std::string address;
    uint64 generation, revision;
};

// Stable page addresses. A range is returned only when its owning Storage
// retires, including draws submitted before a graph was replaced.
struct Page {
    GpuHeap heap;
    HeapAllocator allocator;
    size_t live=0;
    static constexpr uint64 size=64*1024;
    explicit Page(GpuHeap h):heap(h),allocator(h.range,size/HeapAllocator::alignment) {}
    ~Page() { destroy_gpu_heap(heap); }
};
struct Region {
    GpuCpuRange<byte> range{};
    const GpuHeapOwner* owner=nullptr;
    Page* page=nullptr;
    uint32 token=0;
    void destroy() {
        if (page) {
            page->allocator.free(HeapAllocation<byte>{range,token});
            --page->live;
        } else if (owner) destroy_gpu_heap({range,owner});
    }
};

struct Storage {
    GpuHeap buffer{};
    TextureHeap textures{};
    Texture* texture = nullptr;
    RenderView* color = nullptr;
    TextureDescriptorHeap* sampled = nullptr;
    uint64 last = 0;

    // A generation owns the whole allocation set. Recursive GPU links are
    // borrows, so submitting just the root protects every reachable heap.
    std::vector<Region> owned{};
    uint64 bytes() const {
        uint64 total=buffer.range.size+textures.size;
        for (const auto& heap:owned) total+=heap.range.size;
        return total;
    }

    void destroy() {
        for (auto& part:owned) part.destroy();
        if (sampled) destroy_texture_descriptor_heap(sampled);
        if (color) destroy_render_view(color);
        if (texture) destroy_texture(texture);
        if (textures.owner) destroy_texture_heap(textures);
        if (buffer.owner) destroy_gpu_heap(buffer);
        *this = {};
    }
};

// One externally serialized general queue. Every submission signals the
// same clock, so the maximum submitted serial covers all prior consumers.
class Residency {
    struct Binding {
        uint64 generation = 0, revision = 0, published = 0;
        Storage storage;
    };
    std::map<std::string,Binding> bindings;
    std::vector<Storage> retired;
    std::list<Page> pages;
    uint64 submitted = 0;
public:
    Device* const device;
    TimelineSemaphore* const clock;
    explicit Residency(Device* d) : device(d), clock(create_timeline_semaphore(d)) {
        check(clock, "timeline allocation");
    }
    Residency(const Residency&) = delete;
    ~Residency() {
        wait(submitted);
        for (auto& [key,b] : bindings) b.storage.destroy();
        for (auto& item : retired) item.destroy();
        destroy_timeline_semaphore(clock);
    }

    Region allocate_node(uint64 bytes) {
        auto take=[&](Page& page) -> Region {
            auto block=page.allocator.allocate(bytes);
            if (!block.range.size) return {};
            ++page.live;
            return {block.range,page.heap.owner,&page,block.token};
        };
        for (auto& page:pages)
            if (auto region=take(page); region.owner) return region;
        constexpr auto mask=HeapAllocator::alignment-1;
        auto heap=create_gpu_heap(device,std::max(Page::size,(bytes+mask)&~mask));
        if (!heap.owner) return {};
        return take(pages.emplace_back(heap));
    }
    uint64 reserved() const {
        uint64 bytes=0;
        for (auto& page:pages) bytes+=page.heap.range.size;
        return bytes;
    }
    size_t page_count() const { return pages.size(); }
    TimelinePoint next_use() const { return {clock,submitted+1}; }
    void wait(uint64 serial) const {
        if (serial) wait_timeline({clock,serial});
    }
    uint64 submit_one(CommandBuffer* cmd, std::initializer_list<Storage*> used, TimelinePoint gate = {}, bool present=false) {
        end_commands(cmd);
        const auto serial = ++submitted;
        for (auto* item : used) item->last = serial;
        if (present) submit_and_present(device,{.commands={cmd},.completion={clock,serial}});
        else submit(device,{.commands={cmd}, .waits={&gate,gate.semaphore ? 1u : 0u}, .completion={clock,serial}});
        return serial;
    }
    void retire(Storage& storage) {
        if (storage.last) retired.push_back(std::exchange(storage,{}));
        else storage.destroy();
    }
    // Owner-thread observation only. No device wait, allocation or collection.
    struct Pending {
        uint64 bytes=0, count=0;
    };
    struct Deferred {
        uint64 completed;
        Pending waiting, ready;
    };
    Deferred deferred() const {
        Deferred result{timeline_completed_value(clock),{},{}};
        for (const auto& item : retired) {
            auto& bucket=item.last>result.completed ? result.waiting : result.ready;
            bucket.bytes+=item.bytes();
            ++bucket.count;
        }
        return result;
    }
    size_t collect() {
        const auto complete = timeline_completed_value(clock);
        for (size_t i=0; i<retired.size();) {
            if (retired[i].last > complete) { ++i; continue; }
            retired[i].destroy();
            if (i+1<retired.size()) retired[i] = std::move(retired.back());
            retired.pop_back();
        }
        pages.remove_if([](const Page& page){return !page.live;});
        return retired.size();
    }

    // Keep a tombstone after release. A delayed publication cannot
    // reinstall an obsolete generation even after its GPU memory is gone.
    bool mount(const Version& id, uint64 bytes) {
        if (id.address.empty() || !id.generation || id.revision || !bytes) return false;
        auto& b = bindings[id.address];
        if (id.generation <= b.generation) return false;
        auto heap = create_gpu_heap(device,bytes,MemoryType::gpu_only);
        check(heap.owner,"device bank allocation");
        retire(b.storage);
        b = {.generation=id.generation,.storage={.buffer=heap}};
        return true;
    }
    Storage* resolve(const Version& id) {
        const auto it = bindings.find(id.address);
        if (it == bindings.end()) return nullptr;
        auto& b = it->second;
        if (b.generation != id.generation || b.revision != id.revision || !b.storage.buffer.owner) return nullptr;
        return &b.storage;
    }
    // A device dispatch commits one tick. A host producer may return a
    // batch of completed ticks in one upload.
    bool publish(const Version& id, uint64 serial, uint64 ticks=1) {
        auto it = bindings.find(id.address);
        if (it == bindings.end()) return false;
        auto& b = it->second;
        if (b.generation != id.generation || !b.storage.buffer.owner ||
            id.revision <= b.revision || id.revision-b.revision != ticks ||
            serial != b.storage.last || serial <= b.published) return false;
        b.published = serial;
        b.revision = id.revision;
        return true;
    }
    // Swap storage only after enqueueing migration on the owning queue.
    // Both allocations are marked by that submission, including the old read.
    void replace(const Version& prior,const Version& next,Storage& fresh) {
        auto* old=resolve(prior);
        check(old && next.address==prior.address && next.generation==prior.generation+1 &&
              next.revision==prior.revision && fresh.last==submitted && old->last==fresh.last,
              "stale storage transition");
        retire(*old);
        auto& binding=bindings.at(prior.address);
        binding={next.generation,next.revision,submitted,std::exchange(fresh,{})};
    }
    bool release(const Version& id) {
        auto* storage = resolve(id);
        if (storage) retire(*storage);
        return storage;
    }
};
}
