#pragma once
#include "residency.hpp"
#include <cstring>

namespace scene {
// Immutable, ABI-local parameter blocks. Mark all active uses (including
// retained draws), then sweep once per publication on the device thread.
class Blocks {
    Residency& cache;
    struct Entry { Storage storage; bool live=false; };
    std::map<std::vector<uint32>,Entry> entries;
    uint64 written=0;
public:
    explicit Blocks(Residency& owner):cache(owner) {}
    Blocks(const Blocks&)=delete;
    ~Blocks() { for (auto& [_,e]:entries) cache.retire(e.storage); }

    Storage& use(const std::vector<uint32>& words) {
        check(!words.empty(),"empty parameter block");
        auto& e=entries[words];
        if (!e.storage.buffer.owner) {
            auto bytes=words.size()*sizeof(uint32);
            e.storage.buffer=create_gpu_heap(cache.device,bytes);
            check(e.storage.buffer.owner,"parameter allocation");
            std::memcpy(e.storage.buffer.range.cpu,words.data(),bytes);
            written+=bytes;
        }
        e.live=true;
        return e.storage;
    }
    void sweep() {
        for (auto it=entries.begin();it!=entries.end();) {
            if (std::exchange(it->second.live,false)) { ++it; continue; }
            cache.retire(it->second.storage);
            it=entries.erase(it);
        }
    }
    uint64 bytes_written() const { return written; }
    size_t size() const { return entries.size(); }
};
}
