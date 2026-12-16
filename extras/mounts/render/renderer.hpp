#pragma once
#include "program.hpp"
#include "blocks.hpp"
#include "plan.hpp"
#include <array>
#include <algorithm>
#include <chrono>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include <cmath>
#include <NoGraphicsAPIUtility/bump_allocator.hpp>
#include "shrine/curve_path.hpp"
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
    Block effects;
    std::unique_ptr<GooRuntime,decltype(&goo_runtime_close)> app{nullptr,goo_runtime_close};
    std::unique_ptr<GooActor,decltype(&goo_actor_close)> actor{nullptr,goo_actor_close};
    Service() {
        auto bytes=Program::code("material.p6");
        app.reset(goo_runtime_open(reinterpret_cast<unsigned char*>(bytes.data()),bytes.size(),material::hash));
        check(bool(app),"runtime");
        actor.reset(goo_actor_open(app.get(),"/materials/steel",nullptr,nullptr));
        check(bool(actor),"material actor");
    }
    Packets read(const char* action="read",unsigned value=0,int visited=-1) {
        auto vm=goo_actor_begin(actor.get());
        goo_str(vm,action,strlen(action));
        goo_nat(vm,value);
        auto reply=goo_actor_send(actor.get(),2,nullptr);
        check(goo_at(reply,1)==200,"material command");
        effects.clear();
        auto fx=goo_at(reply,4);
        for (unsigned j=0;j<goo_count(fx);++j) effects.push_back(goo_at(fx,j));
        if (visited>=0) check(goo_at(reply,2)==unsigned(visited),"invalid wake set");
        Packets result;
        auto rows=goo_at(reply,3);
        check(goo_count(rows)==result.size(),"material consumers");
        for (unsigned i=0;i<result.size();++i) {
            auto r=goo_at(rows,i);
            for (unsigned j=0;j<goo_count(r);++j) {
                check(goo_at(r,j)<=UINT32_MAX,"material range");
                result[i].push_back(goo_at(r,j));
            }
        }
        return result;
    }
};

#include "shrine/curves.hpp"

// Same outline cache, band layout and analytical solver as Goo's atlas.
// Keep spaces in the run so the Foil selection indices stay aligned.
struct Letter {
    float4 bounds,bands;
    float2 origin;
    float size;
    uint32 first;
};
static_assert(sizeof(Letter)==48);
struct Root {
    void *triangles,*letters,*finish,*paths;
    uint32 kind,width,height,radius,first,end,hover,count;
    std::array<uint32,5> view;
};
struct Tile {
    Root args{};
    std::vector<float> stops;
    Storage letters,root;
    Storage* params{};
    std::vector<byte> pixels;
};

struct Renderer {
    Residency cache;
    Device* device;
    Blocks blocks{cache};
    Plan plan{goo_create()};
    Storage depth,texture,triangles,readback,curves;
    PathStore paths{};
    FontPaths outlines{};
    FT_Library library{};
    FT_Face face{};
    CommandPool* pool{};
    PSO* pso{};
    SamplerDescriptorHeap* sampler{};
    Tile tiles[4]{};
    bool visible=true,moving=false;
    unsigned vertices=0,draws=0,assetWrites=0;
    size_t assetBytes=0;
    explicit Renderer(Device* d):cache(d),device(d) {}
    ~Renderer() {
        wait_idle(device);
        for (auto& t:tiles) { t.letters.destroy(); t.root.destroy(); }
        if (pool) destroy_command_pool(pool);
        if (pso) destroy_pso(pso);
        if (sampler) destroy_sampler_descriptor_heap(sampler);
        curves.destroy();
        if (face) FT_Done_Face(face);
        if (library) FT_Done_FreeType(library);
        depth.destroy(); texture.destroy(); triangles.destroy(); readback.destroy();
    }
    void upload(Storage& s,const void* data,size_t n) {
        if (!s.buffer.owner) s.buffer=create_gpu_heap(device,n);
        check(s.buffer.owner && n<=s.buffer.range.size,"GPU block");
        std::memcpy(s.buffer.range.cpu,data,n);
    }
    void image(Storage& s,TextureDesc desc) {
        s.textures=create_texture_heap(device,get_texture_size_align(device,desc).size);
        check(s.textures.owner,"texture memory");
        s.texture=create_texture(device,desc,s.textures,0);
        check(s.texture,"texture");
    }
    void setup(const char* mesh,const char* map,const char* font,Format format=Format::rgba8_unorm,unsigned side=512) {
        auto stl=Program::code(mesh),steel=Program::code(map);
        constexpr uint32 dims[]={768,1024};
        check(stl.size()>=84 && steel.size()==8+768*1024*4 &&
              !std::memcmp(steel.data(),dims,sizeof(dims)),"asset size");
        uint32 count;
        std::memcpy(&count,stl.data()+80,4);
        check(count && count<=(UINT32_MAX-84)/50 && 84+50ull*count==stl.size(),"binary STL");
        vertices=count*3;
        stl.resize(stl.size()+4);
        upload(triangles,stl.data(),stl.size());
        assetBytes+=stl.size();
        assetWrites++;
        pool=create_command_pool(device);
        check(pool,"command pool");
        image(depth,{.extent={side,side,1},.format=Format::d32_float,.usage=TextureUsage::depth_stencil_attachment});
        depth.color=create_render_view(depth.texture);
        image(texture,{.extent={768,1024,1},.usage=TextureUsage::sampled|TextureUsage::transfer_destination});
        texture.sampled=create_texture_descriptor_heap(device,1);
        sampler=create_sampler_descriptor_heap(device,1);
        check(depth.color && texture.sampled && sampler,"views");
        write_texture_descriptor(texture.sampled,0,texture.texture,TextureDescriptorType::sampled);
        write_sampler_descriptor(sampler,0,{.min_filter=Filter::linear,.mag_filter=Filter::linear});
        Storage staging;
        upload(staging,steel.data()+8,steel.size()-8);
        assetBytes+=steel.size()-8;
        auto cmd=begin_commands(pool);
        initialize_texture(cmd,depth.texture);
        initialize_texture(cmd,texture.texture);
        copy_memory_to_texture(cmd,gpu_range(staging.buffer),texture.texture);
        barrier(cmd,Stage::transfer,Access::transfer_write,Stage::fragment,Access::shader_read);
        cache.wait(cache.submit_one(cmd,{&texture,&depth,&staging}));
        staging.destroy();
        assetWrites++;
        auto v=Program::code("surface.vertex"),f=Program::code("surface.fragment");
        pso=create_graphics_pso(device,{
            .vertex={.code={v.data(),v.size()},.entry_point="vertexMain"},
            .fragment={.code={f.data(),f.size()},.entry_point="fragmentMain"},
            .color_targets={{.format=format}},.depth_format=Format::d32_float});
        check(pso,"pipeline");
        check(plan && !goo_kernel_open(plan.get(),projection::bundle,sizeof(projection::bundle),projection::hash,6),"projection pin");
        curves.buffer=create_gpu_heap(device,PathStore::storage);
        check(curves.buffer.owner,"path storage");
        BumpAllocator memory(curves.buffer.range);
        paths.init(memory);
        check(paths.bands.cpu && paths.curves.cpu,"outline allocation");
        check(!FT_Init_FreeType(&library) && !FT_New_Face(library,font,0,&face),"Goo font");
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
        std::vector<Letter> run;
        tile.stops={0};
        for (unsigned char c:label) {
            auto id=FT_Get_Char_Index(face,c);
            auto* path=outlines.get(paths,face,id);
            check(path && id && !FT_Load_Glyph(face,id,FT_LOAD_NO_SCALE|FT_LOAD_NO_BITMAP),"expected a quadratic outline");
            auto b=path->bounds;
            float sx=b.z>b.x?pathBands/(b.z-b.x):0,sy=b.w>b.y?pathBands/(b.w-b.y):0;
            float x=tile.stops.back(),y=.36f*em;
            Letter letter{{x+b.x*em,y-b.w*em,x+b.z*em,y-b.y*em},
                          {sx,sy,-b.x*sx,-b.y*sy},{x,y},em,path->first};
            if (!sx || !sy) letter.bounds={1e6f,1e6f,1e6f,1e6f};
            run.push_back(letter);
            tile.stops.push_back(x+em*face->glyph->metrics.horiAdvance/face->units_per_EM);
        }
        float center=tile.stops.back()*.5f;
        for (auto& x:tile.stops) x+=centerX-center;
        for (auto& g:run) { g.bounds.x-=center; g.bounds.z-=center; g.origin.x-=center; }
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
