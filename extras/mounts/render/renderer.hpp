#pragma once
#include "glyphs.hpp"
#include "blocks.hpp"
#include "plan.hpp"
#include <array>
#include <algorithm>
#include <chrono>
#include <span>
namespace material {
#include "material.h"
}
namespace projection {
#include "projection.h"
}
using namespace scene;

static std::string text(Value v) {
    std::string s(goo_text(v,nullptr),0);
    goo_text(v,s.data());
    return s;
}
using Block=std::vector<uint32>;
using Packets=std::array<Block,4>;

struct Service {
    std::unique_ptr<GooRuntime,decltype(&goo_runtime_close)> app{nullptr,goo_runtime_close};
    std::unique_ptr<GooActor,decltype(&goo_actor_close)> actor{nullptr,goo_actor_close};
    Service() {
        auto bytes=Program::code("material.p6");
        app.reset(goo_runtime_open(reinterpret_cast<unsigned char*>(bytes.data()),bytes.size(),material::hash));
        check(bool(app),"runtime");
        actor.reset(goo_actor_open(app.get(),"/materials/steel",nullptr,nullptr));
        check(bool(actor),"material actor");
    }
    bool changed() {
        if(!goo_actor_next(actor.get(),false)) return false;
        while(goo_actor_next(actor.get(),false)) {}
        return true;
    }
    void project(const char* action,unsigned value,bool compose,std::span<Block> result,int visited=-1) {
        auto vm=goo_actor_begin(actor.get());
        goo_str(vm,action,strlen(action));
        goo_nat(vm,value);
        goo_nat(vm,compose);
        auto reply=goo_actor_send(actor.get(),3,nullptr);
        check(goo_at(reply,1)==200,"material command");
        if (visited>=0) check(goo_at(reply,2)==unsigned(visited),"invalid wake set");
        auto rows=goo_at(reply,3);
        check(goo_count(rows)==result.size(),"material consumers");
        for (unsigned i=0;i<result.size();++i) {
            auto r=goo_at(rows,i);
            result[i].resize(goo_count(r));
            for (unsigned j=0;j<result[i].size();++j) {
                check(goo_at(r,j)<=UINT32_MAX,"material range");
                result[i][j]=goo_at(r,j);
            }
        }
    }
    Packets read(const char* action="read",unsigned value=0,int visited=-1) {
        Packets result;
        project(action,value,false,result,visited);
        return result;
    }
};

struct Tile {
    Root args{};
    std::vector<float> stops;
    Storage letters,root;
    Storage* params{};
    std::vector<byte> pixels;
};

struct Renderer : SlugSurface {
    using SlugSurface::SlugSurface;
    Blocks blocks{cache};
    Plan plan{goo_create()};
    Storage readback;
    Tile tiles[4]{};
    bool visible=true,moving=false;
    unsigned draws=0;
    ~Renderer() {
        wait_idle(device);
        for (auto& t:tiles) { t.letters.destroy(); t.root.destroy(); }
        readback.destroy();
    }
    void setup(const char* mesh,const char* map,const char* font,Format format=Format::rgba8_unorm,unsigned side=512) {
        load(mesh,map,"surface.vertex",format,side);
        check(plan && !goo_kernel_open(plan.get(),projection::bundle,sizeof(projection::bundle),projection::hash,6),"projection pin");
        openFont(font);
        project();
    }
    Value layout(const char* cmd,uint64_t a=0,uint64_t b=0,unsigned slot=0) {
        auto vm=plan.get();
        goo_begin(vm,slot);
        goo_str(vm,cmd,strlen(cmd));
        goo_nat(vm,512); goo_nat(vm,a); goo_nat(vm,b); goo_nat(vm,0);
        auto frame=goo_run(vm);
        check(goo_count(frame)==5,"projected frame");
        auto packets=goo_at(frame,0), words=goo_at(frame,1);
        check(goo_count(words)==tiles[0].args.view.size(),"view ABI");
        for (auto& t:tiles)
            for (unsigned j=0;j<t.args.view.size();j++) t.args.view[j]=goo_at(words,j);
        tiles[0].args.kind=goo_at(frame,2);
        visible=goo_at(frame,3);
        moving=goo_at(frame,4);
        goo_commit(vm,slot);
        return packets;
    }
    void typeset(Tile& tile,const std::string& label,float em, float centerX=256) {
        auto run=shape(label,em,tile.stops,centerX);
        if (tile.letters.buffer.owner && tile.letters.buffer.range.size<run.size()*sizeof(Letter))
            cache.retire(tile.letters);
        upload(tile.letters,run.data(),run.size()*sizeof(Letter));
    }
    void project(const char* cmd="layout") {
        auto packets=layout(cmd);
        check(goo_count(packets)==4,"projected scene");
        for (unsigned i=0;i<4;i++) {
            if (i!=1 && !strcmp(cmd,"activate")) continue;
            auto packet=goo_at(packets,i);
            auto field=[&](int j){return uint32(goo_at(packet,j));};
            auto& tile=tiles[i];
            check(field(0)==i && text(goo_at(packet,7))=="pbr-steel","surface binding");
            auto label=text(goo_at(packet,1));
            if (!label.empty()) {
                check(text(goo_at(packet,2))=="goo-Sans750","font binding");
                typeset(tile,label,field(3));
            }
            printf("projected %u %s %ux%u\n",i,label.c_str(),field(4),field(5));
            tile.args={triangles.buffer.range.gpu,tile.letters.buffer.range.gpu,nullptr,paths.bands.gpu,field(0),field(4),field(5),field(6),0,0,0,uint32(label.size()),tile.args.view};
        }
        printf("Slug paths=%u curves=%u\n",paths.paths,paths.used);
    }
};
