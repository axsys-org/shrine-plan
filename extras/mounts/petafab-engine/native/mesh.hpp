#pragma once
#include "../../goo/host/sculpt/indexed-view.hpp"
#include <dispatch/dispatch.h>
#include <fstream>

namespace goobase {
namespace kernel {
#include <local.h>
}

// One private, rooted Foil state per local binding. Only the exported bank,
// index and dirty pages are visible to a renderer.
struct Mesh : goo_plan::IndexedView {
    Plan vm;
    std::string projection="loading", binding, asset;
    bool loading=true, immutable=false;
    unsigned version=0;

    void open(const std::string &dir) {
        std::string bytes;
        if(!asset.empty()) {
            check(asset.size()<=64 && asset.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_")==std::string::npos,"Invalid mesh asset");
            std::ifstream file(dir+"/"+asset+".mesh",std::ios::binary|std::ios::ate);
            check(file.tellg()>0 && file.tellg()<=UINT32_MAX,"Mesh asset unavailable");
            bytes.resize(file.tellg());
            file.seekg(0);
            check(bool(file.read(bytes.data(),bytes.size())),"Incomplete mesh asset");
        }
        // A PFM1 drawing already contains positions, normals and indices.
        // Only editable bindings need a kernel and a private working heap.
        if(immutable) {
            uint32_t header[3];
            check(bytes.size()>=sizeof header,"Short model header");
            memcpy(header,bytes.data(),sizeof header);
            auto [magic,count,n]=header;
            check(magic==0x314d4650 && count && n && n%3==0 &&
                  sizeof header+32ull*count+4ull*n==bytes.size(),"Invalid model bank");
            points.resize(2*count);
            indices.resize(n);
            memcpy(points.data(),bytes.data()+sizeof header,32ull*count);
            memcpy(indices.data(),bytes.data()+sizeof header+32ull*count,4ull*n);
            for(auto index:indices) check(index<count,"Invalid model index");
            drawState.count=count;
            drawState.n=n;
            version=1;
            return;
        }
        vm.reset(goo_create());
        check(vm && !goo_kernel_open(vm.get(),kernel::bundle,sizeof kernel::bundle,kernel::hash,5),"Cannot open mesh kernel");
        update("open",0,unsigned(bytes.size()),bytes);
    }
    void update(std::string cmd,unsigned a,unsigned b,const std::string &bytes={}) {
        auto s=vm.get();
        for(int step=0;step<2;step++) {
            goo_begin(s,0);
            goo_str(s,cmd.data(),cmd.size());
            if(!bytes.empty() && !step) goo_str(s,bytes.data(),bytes.size());
            else goo_nat(s,a);
            goo_nat(s,b);
            goo_nat(s,drawState.scale);
            Value frame=goo_at(goo_run(s),0);
            check(frame && goo_count(frame)==9,"Invalid viewport response");
            drawState.args=arguments(frame);
            if(goo_count(goo_at(frame,0))) {
                check(points.empty(),"Unexpected topology change");
                load(frame);
                execute(drawState);
            }
            if(Value patch=goo_at(goo_at(frame,2),0)) {
                check(visit_positions(patch,drawState.count,[&](unsigned index,Value point) {
                    auto v=ticks(point);
                    auto &old=points[index];
                    if(v.x==old.x && v.y==old.y && v.z==old.z) return;
                    v.w=old.w;
                    old=v;
                    dirty.push_back(index);
                }),"Invalid mesh patch");
            }
            projection=goo_plan::text(goo_at(frame,5));
            cmd=goo_plan::text(goo_at(frame,6));
            goo_commit(s,0);
            ++version;
            if(cmd.empty()) return;
            a=b=0;
        }
        throw std::runtime_error("Unresolved viewport continuation");
    }
    void send(const goo_plan::Json &query) {
        auto cmd=query.value("command","");
        if(cmd.empty() || loading || points.empty()) return;
        unsigned a=goo_plan::integer(query.at("a")),b=goo_plan::integer(query.at("b"));
        if(query.value("query",false)) {
            auto hit=drawState;
            if(!hit.width) return;
            hit.query=1;
            hit.x=a; hit.y=b;
            execute(hit);
            a=hit.hit;
        }
        update(cmd,a,b);
    }
};
}
