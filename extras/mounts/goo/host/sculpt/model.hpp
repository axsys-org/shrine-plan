#pragma once
#include "session.hpp"
#include <NoGraphicsAPIUtility/math.hpp>
#include <SDL3/SDL.h>
#include <vector>


namespace model {
#include "stl.h"

// Foil owns the pinned geometry and camera. Borrow only until the next step.
inline Value send(PinSession *vm, unsigned op, int dx=0, int dy=0, const char* path=nullptr) {
    if (path && goo_kernel_open(vm, bundle, sizeof(bundle), hash, 4)) return 0;
    goo_begin(vm, 0);
    goo_nat(vm, op);
    if (path) {
        size_t bytes = 0;
        void* data = SDL_LoadFile(path,&bytes);
        if (!data) return 0;
        goo_str(vm, static_cast<const char*>(data),bytes);
        SDL_free(data);
        goo_nat(vm, bytes);
    } else {
        auto zig = [](int64_t d) -> Value { return d < 0 ? -2*d-1 : 2*d; };
        goo_nat(vm, zig(dx));
        goo_nat(vm, zig(dy));
    }
    Value reply = goo_at(path ? goo_run_snapshot(vm) : goo_run(vm), 0);
    if (reply) goo_commit(vm, 0);
    return reply;
}

// Convert the pinned geometry/shape into packed, centered GPU coordinates.
// Accumulate area-weighted normals once across the welded indices.
inline bool unpack(Value reply, std::vector<float4>& points, std::vector<uint32>& indices, std::vector<float4>& normals) {
    Value shape = goo_unpin(goo_at(goo_at(goo_at(reply,1),0),0));
    Value vertices = goo_unpin(goo_at(shape,2)), faces = goo_at(goo_unpin(goo_at(shape,3)),0);
    if (!goo_count(vertices) || !goo_count(faces)) return false;
    points.resize(goo_count(vertices));
    float4 lo{}, hi{};
    for (unsigned i=0; i<points.size(); ++i) {
        float4& p = points[i];
        for (int axis=0; axis<3; ++axis) {
            Value n = goo_at(goo_at(goo_at(vertices,i),axis),0);
            p[axis] = n&1 ? -float(n/2+1) : float(n/2);
            lo[axis] = i ? fminf(lo[axis],p[axis]) : p[axis];
            hi[axis] = i ? fmaxf(hi[axis],p[axis]) : p[axis];
        }
    }
    float4 span = hi-lo;
    float scale = fmaxf(span.x,fmaxf(span.y,span.z));
    if (!(scale>0)) return false;
    for (auto& p : points) {
        p = (p-(lo+hi)*.5f)*(1.f/scale);
        p.w = 1;
    }
    normals.resize(points.size());
    indices.reserve(3*goo_count(faces));
    for (unsigned i=0; i<goo_count(faces); ++i) {
        Value face = goo_at(faces,i);
        uint32 ids[3];
        for (unsigned j=0; j<3; ++j) {
            Value id = goo_at(face,j);
            if (id>=points.size()) return false;
            indices.push_back(ids[j]=uint32(id));
        }
        float4 a=points[ids[1]]-points[ids[0]], b=points[ids[2]]-points[ids[0]];
        float3 n=math::cross({a.x,a.y,a.z},{b.x,b.y,b.z});
        for (uint32 id : ids) normals[id]=normals[id]+float4{n.x,n.y,n.z,0};
    }
    for (auto& n : normals)
        n = math::dot(n,n)>0 ? math::normalize(n) : float4{0,1,0,0};
    return true;
}
}
