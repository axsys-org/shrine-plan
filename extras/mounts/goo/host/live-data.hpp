#pragma once
#include <NoGraphicsAPI/NoGraphicsAPI.hpp>

namespace goo_live {
// Scoped to a device-thread poll. The actor never receives an address.
struct Write {
    gpu::uint32 group, node, offset;
    gpu::ByteSpan data;
};
struct Usage {
    gpu::uint64 records=0, root_bytes=0, nodes=0, node_bytes=0, heaps=0, reserved=0;
    gpu::uint64 writes=0, transferred=0, last_bytes=0, migrations=0;
};
struct Binding {
    void* context;
    bool (*write)(void*,const Write&);
    Usage (*usage)(void*);
};
}
