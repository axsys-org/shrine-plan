#pragma once
// An indexed surface is an ordinary atlas image. The queue orders geometry
// patches, the depth pass and sampling by the enclosing display list.
#include "shrine/model.h"
#include <mutex>

// UIKit prepares each admitted program with its mesh on the loading
// queue. Concurrent mounts share compilation, never a view or a camera.
struct MeshProgram {
    std::once_flag ready;
    id<MTLRenderPipelineState> pipeline;
    id<MTLDepthStencilState> depth;

    void prepare(id<MTLDevice> gpu,NSString *dir,bool immutable) {
        std::call_once(ready,[&]{ compile(gpu,dir,immutable); });
    }
    void compile(id<MTLDevice> gpu,NSString *dir,bool immutable) {
        auto d=[MTLRenderPipelineDescriptor new];
        d.vertexFunction=Atlas::shader(gpu,dir,immutable?@"model/vertex":@"mesh/vertex");
        d.fragmentFunction=Atlas::shader(gpu,dir,immutable?@"model/fragment":@"mesh/fragment");
        d.colorAttachments[0].pixelFormat=MTLPixelFormatBGRA8Unorm;
        d.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;
        NSError *e=nil;
        pipeline=[gpu newRenderPipelineStateWithDescriptor:d error:&e];
        check(pipeline,e);
        auto z=[MTLDepthStencilDescriptor new];
        z.depthCompareFunction=MTLCompareFunctionLess;
        z.depthWriteEnabled=YES;
        depth=[gpu newDepthStencilStateWithDescriptor:z];
        check(depth,nil);
    }
};

// Program and geometry belong to the renderer. Each viewport owns only
// its target and pose. All views of a binding see the same patches.
struct MeshBank {
    struct Buffers { id<MTLBuffer> vertices,indices; };
    using Key=std::weak_ptr<goobase::Mesh>;
    std::map<Key,Buffers,std::owner_less<Key>> banks;
    std::array<std::shared_ptr<MeshProgram>,2> programs{std::make_shared<MeshProgram>(),std::make_shared<MeshProgram>()};
    size_t uploaded=0,draws=0,builds=0;
    uint64_t buildTime=0;

    auto loader(id<MTLDevice> gpu,NSString *dir) const {
        return [slots=programs,gpu,dir](bool immutable){slots[immutable]->prepare(gpu,dir,immutable);};
    }
    void collect() {
        std::erase_if(banks,[](const auto &entry){return entry.first.expired();});
    }
};

struct MeshSurface {
    ModelRoot pose{};
    MeshBank::Key source;
    id<MTLTexture> image,depth;
    unsigned version=0;

    id<MTLTexture> render(Atlas &atlas,MeshBank &bank,NSString *dir,const std::shared_ptr<goobase::Mesh> &mesh,
                          const goo_scene::Item &item,float scale,float turns) {
        auto &m=*mesh;
        if(m.loading || m.points.empty()) return nil;
        auto &program=*bank.programs[m.immutable];
        // Headless callers can omit background preparation. Their cold
        // measurement must include compilation, even on the first draw.
        if(!program.depth) {
            auto start=goobase::ns();
            program.prepare(atlas.gpu,dir,m.immutable);
            bank.buildTime+=goobase::ns()-start;
            ++bank.builds;
        }
        auto &f=m.drawState;
        unsigned w=std::max(1L,lround(item.w*scale)),h=std::max(1L,lround(item.h*scale));
        if(source.lock()!=mesh) {
            bank.collect();
            source=mesh;
            version=0;
        }
        auto &[vertices,indices]=bank.banks[source];
        if(!vertices) {
            vertices=[atlas.gpu newBufferWithBytes:m.points.data() length:m.points.size()*sizeof(float4) options:MTLResourceStorageModeShared];
            indices=[atlas.gpu newBufferWithBytes:m.indices.data() length:m.indices.size()*sizeof(unsigned) options:MTLResourceStorageModeShared];
            check(vertices,nil); check(indices,nil);
            bank.uploaded+=vertices.length+indices.length;
            m.dirty.clear();
        }
        if(image.width!=w || image.height!=h) {
            auto tex=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:w height:h mipmapped:NO];
            tex.storageMode=MTLStorageModePrivate;
            tex.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;
            image=[atlas.gpu newTextureWithDescriptor:tex];
            tex.pixelFormat=MTLPixelFormatDepth32Float;
            tex.usage=MTLTextureUsageRenderTarget;
            depth=[atlas.gpu newTextureWithDescriptor:tex];
            check(image,nil); check(depth,nil);
            version=0;
        }
        auto positions=reinterpret_cast<float4 *>(vertices.gpuAddress);
        if(m.immutable) {
            auto linear=[](unsigned c) {
                float x=(c&255)/255.f;
                return x<=.04045f?x/12.92f:powf((x+.055f)/1.055f,2.4f);
            };
            unsigned rgb=item.ink;
            ModelRoot next{positions,f.count,turns*6.2831853f,item.model_pitch*.017453293f,
                item.model_scale,float(w)/h,1,{linear(rgb>>16),linear(rgb>>8),linear(rgb),item.model_film}};
            if(version==m.version && !memcmp(&pose,&next,sizeof pose)) return image;
            pose=next;
        } else {
            if(version==m.version) return image;
            f.width=std::max(1L,lround(item.w)); f.height=std::max(1L,lround(item.h));
            execute(f);
        }
        auto root=f.root;
        root.positions=positions;
        const void *bytes=m.immutable?(const void *)&pose:(const void *)&root;
        size_t length=m.immutable?sizeof pose:sizeof root;
        auto cmd=atlas.commands();
        ++bank.draws;
        if(!m.dirty.empty()) {
            auto blit=[cmd blitCommandEncoder];
            check(blit,nil);
            std::sort(m.dirty.begin(),m.dirty.end());
            for(size_t j=0;j<m.dirty.size();) {
                unsigned first=m.dirty[j],end=first+1;
                while(++j<m.dirty.size() && m.dirty[j]<=end) end=m.dirty[j]+1;
                size_t bytes=(end-first)*sizeof(float4);
                bank.uploaded+=bytes;
                auto patch=[atlas.gpu newBufferWithBytes:m.points.data()+first length:bytes options:MTLResourceStorageModeShared];
                check(patch,nil);
                [blit copyFromBuffer:patch sourceOffset:0 toBuffer:vertices destinationOffset:first*sizeof(float4) size:bytes];
            }
            [blit endEncoding];
            m.dirty.clear();
        }
        auto pass=[MTLRenderPassDescriptor new];
        pass.colorAttachments[0].texture=image;
        pass.colorAttachments[0].loadAction=MTLLoadActionClear;
        pass.colorAttachments[0].clearColor=MTLClearColorMake(0,0,0,0);
        pass.colorAttachments[0].storeAction=MTLStoreActionStore;
        pass.depthAttachment.texture=depth;
        pass.depthAttachment.loadAction=MTLLoadActionClear;
        pass.depthAttachment.clearDepth=1;
        pass.depthAttachment.storeAction=MTLStoreActionDontCare;
        auto enc=[cmd renderCommandEncoderWithDescriptor:pass];
        check(enc,nil);
        [enc setViewport:(MTLViewport){0,0,double(w),double(h),0,1}];
        [enc setRenderPipelineState:program.pipeline];
        [enc setDepthStencilState:program.depth];
        [enc useResource:vertices usage:MTLResourceUsageRead stages:MTLRenderStageVertex];
        [enc setVertexBytes:bytes length:length atIndex:0];
        [enc setFragmentBytes:bytes length:length atIndex:0];
        [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle indexCount:f.n indexType:MTLIndexTypeUInt32 indexBuffer:indices indexBufferOffset:0];
        [enc endEncoding];
        version=m.version;
        return image;
    }
};
