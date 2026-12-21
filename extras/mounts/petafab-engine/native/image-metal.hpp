#pragma once
#include <fstream>
#include <list>

// Bundle paths identify immutable RGBA assets. One bank per Metal queue.
// The 16 MiB limit counts cached pixels, excluding active page bindings,
// staging bytes, driver overhead and resources still held by submitted work.
struct ImageBank {
    static constexpr size_t budget=16u<<20;
    struct Image {
        std::string path;
        id<MTLTexture> texture;
        size_t bytes;
    };
    struct Copy {
        id<MTLBuffer> source;
        id<MTLTexture> texture;
        unsigned width, height, pitch;
    };
    std::list<Image> recent;
    std::vector<Copy> pending;
    size_t used=0, uploaded=0, hits=0;

    void clear() {
        recent.clear();
        pending.clear();
        used=uploaded=hits=0;
    }
    id<MTLTexture> load(id<MTLDevice> gpu,const std::string &path,bool material) {
        for(auto it=recent.begin();it!=recent.end();++it) {
            if(it->path!=path) continue;
            recent.splice(recent.begin(),recent,it);
            ++hits;
            return it->texture;
        }
        std::ifstream src(path,std::ios::binary);
        uint32_t dims[2];
        if(!src.read((char*)dims,sizeof dims)) return nil;
        auto [w,h]=dims;
        if(!w || !h || w>4096 || h>4096 || (material && (w!=768 || h!=1024))) return nil;
        unsigned pitch=(w*4+255)&~255u;
        auto staging=[gpu newBufferWithLength:pitch*h options:MTLResourceStorageModeShared];
        check(staging,nil);
        auto data=(char*)staging.contents;
        if(pitch==w*4) {
            if(!src.read(data,pitch*h)) return nil;
        } else {
            for(unsigned y=0;y<h;++y) if(!src.read(data+y*pitch,w*4)) return nil;
        }
        auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:w height:h mipmapped:NO];
        d.storageMode=MTLStorageModePrivate;
        d.usage=MTLTextureUsageShaderRead;
        auto texture=[gpu newTextureWithDescriptor:d];
        check(texture,nil);
        pending.push_back({staging,texture,w,h,pitch});
        size_t bytes=w*h*4;
        if(bytes<=budget) {
            while(used+bytes>budget || recent.size()>=128) {
                used-=recent.back().bytes;
                recent.pop_back();
            }
            recent.push_front({path,texture,bytes});
            used+=bytes;
        }
        return texture;
    }
    // Encode before sampling, on the same queue. Metal retains the sources
    // through completion even if the owning page has already been replaced.
    void upload(id<MTLCommandBuffer> cmd) {
        uploaded=0;
        if(pending.empty()) return;
        auto blit=[cmd blitCommandEncoder];
        check(blit,nil);
        for(auto &p:pending) {
            [blit copyFromBuffer:p.source sourceOffset:0 sourceBytesPerRow:p.pitch sourceBytesPerImage:0
                      sourceSize:MTLSizeMake(p.width,p.height,1) toTexture:p.texture
                destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
            uploaded+=p.width*p.height*4;
        }
        [blit endEncoding];
        pending.clear();
    }
};
