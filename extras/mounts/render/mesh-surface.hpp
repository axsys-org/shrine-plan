#pragma once
#include "program.hpp"
#include <array>
using namespace scene;
struct Root {
    void *triangles,*letters,*finish,*paths;
    uint32 kind,width,height,radius,first,end,hover,count;
    std::array<uint32,5> view;
    uint32 pad[3]{};
};
static_assert(sizeof(Root)==96);

// Device-owned assets. Desktop views can supply their own depth targets.
struct MeshSurface {
    Residency cache;
    Device* device;
    Storage depth,texture,triangles;
    CommandPool* pool{};
    PSO* pso{};
    SamplerDescriptorHeap* sampler{};
    unsigned vertices=0,assetWrites=0;
    size_t assetBytes=0;
    explicit MeshSurface(Device* d):cache(d),device(d) {}
    ~MeshSurface() {
        if (pool) destroy_command_pool(pool);
        if (pso) destroy_pso(pso);
        if (sampler) destroy_sampler_descriptor_heap(sampler);
        depth.destroy(); texture.destroy(); triangles.destroy();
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
    void load(const char* mesh,const char* map,const char* pipeline,Format format,unsigned side=0) {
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
        if (side) {
            image(depth,{.extent={side,side,1},.format=Format::d32_float,.usage=TextureUsage::depth_stencil_attachment});
            depth.color=create_render_view(depth.texture);
            check(depth.color,"depth");
        }
        image(texture,{.extent={768,1024,1},.usage=TextureUsage::sampled|TextureUsage::transfer_destination});
        texture.sampled=create_texture_descriptor_heap(device,1);
        sampler=create_sampler_descriptor_heap(device,1);
        check(texture.sampled && sampler,"views");
        write_texture_descriptor(texture.sampled,0,texture.texture,TextureDescriptorType::sampled);
        write_sampler_descriptor(sampler,0,{.min_filter=Filter::linear,.mag_filter=Filter::linear});
        Storage staging;
        upload(staging,steel.data()+8,steel.size()-8);
        assetBytes+=steel.size()-8;
        auto cmd=begin_commands(pool);
        if (side) initialize_texture(cmd,depth.texture);
        initialize_texture(cmd,texture.texture);
        copy_memory_to_texture(cmd,gpu_range(staging.buffer),texture.texture);
        barrier(cmd,Stage::transfer,Access::transfer_write,Stage::fragment,Access::shader_read);
        cache.wait(cache.submit_one(cmd,{&texture,&depth,&staging}));
        staging.destroy();
        assetWrites++;
        pso=Program::load(device,pipeline,format);
        check(pso,"pipeline");
    }
};
