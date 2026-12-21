#pragma once
// Shared indexed Slug encoder for live and offscreen Apple surfaces.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <bit>
#include "paint.hpp"

using goo_plan::require;

static void check(id result, NSError *error) {
    if (!result) throw std::runtime_error(error ? error.localizedDescription.UTF8String : "Metal allocation failed");
}

#include "image-metal.hpp"

struct Atlas {
    ImageBank images;
    id<MTLDevice> gpu = MTLCreateSystemDefaultDevice();
    id<MTLCommandQueue> queue = [gpu newCommandQueue];
    id<MTLRenderPipelineState> pipeline;
    id<MTLComputePipelineState> coverage;
    id<MTLTexture> paths;
    id<MTLTexture> image, pages;
    id<MTLSamplerState> sampler;
    unsigned published = 0;
    // A frame may start with an offscreen surface. Its consumers follow on
    // the same command buffer, without a CPU fence or a second submission.
    id<MTLCommandBuffer> pending;
    id<MTLCommandBuffer> commands() {
        if(!pending) pending=[queue commandBuffer];
        check(pending,nil);
        return pending;
    }

    static id<MTLFunction> shader(id<MTLDevice> gpu,NSString *dir, NSString *name) {
        auto path = [dir stringByAppendingPathComponent:name];
        NSError *error = nil;
        auto text = [NSString stringWithContentsOfFile:[path stringByAppendingString:@".metal"]
                                              encoding:NSUTF8StringEncoding error:&error];
        check(text, error);
        auto opts = [MTLCompileOptions new];
        opts.languageVersion = MTLLanguageVersion3_1;
        auto lib = [gpu newLibraryWithSource:text options:opts error:&error];
        check(lib, error);
        auto fn = [lib newFunctionWithName:[name.lastPathComponent stringByAppendingString:@"Main"]];
        require(fn != nil, "Missing atlas entry point");
        return fn;
    }

    explicit Atlas(NSString *dir = @".") {
        require(queue != nil, "No Metal command queue");
        auto desc = [MTLRenderPipelineDescriptor new];
        desc.vertexFunction = shader(gpu,dir, @"vertex");
        desc.fragmentFunction = shader(gpu,dir, @"fragment");
        auto color = desc.colorAttachments[0];
        color.pixelFormat = MTLPixelFormatBGRA8Unorm;
        color.blendingEnabled = YES;
        color.sourceRGBBlendFactor = color.sourceAlphaBlendFactor = MTLBlendFactorOne;
        color.destinationRGBBlendFactor = color.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        NSError *error = nil;
        pipeline = [gpu newRenderPipelineStateWithDescriptor:desc error:&error];
        check(pipeline, error);
        if ([[NSFileManager defaultManager] fileExistsAtPath:[dir stringByAppendingPathComponent:@"coverage.metal"]]) {
            coverage=[gpu newComputePipelineStateWithFunction:shader(gpu,dir,@"coverage") error:&error];
            check(coverage,error);
        }
        // The shared atlas entry also declares bitmap bindings. Vector mounts
        // never sample these, but the Metal pipeline still requires valid slots.
        auto pixel = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                       width:1 height:1 mipmapped:NO];
        image = [gpu newTextureWithDescriptor:pixel];
        pixel.textureType = MTLTextureType2DArray;
        pages = [gpu newTextureWithDescriptor:pixel];
        sampler = [gpu newSamplerStateWithDescriptor:[MTLSamplerDescriptor new]];
        require(image && pages && sampler, "Missing atlas bindings");
        printf("Metal %s\n", gpu.name.UTF8String);
    }

    // A serial producer can reuse a slot as soon as Metal finishes reading it.
    // Never wait on a busy slot. The command buffer retains overflow allocations.
    struct Upload {
        id<MTLCommandBuffer> reader;
        id<MTLBuffer> quads, masks, words;

        static void *reserve(id<MTLDevice> gpu,id<MTLBuffer> __strong &buffer,size_t bytes) {
            if (buffer.length < bytes) {
                buffer = [gpu newBufferWithLength:std::bit_ceil(bytes) options:MTLResourceStorageModeShared];
                check(buffer, nil);
            }
            return buffer.contents;
        }
        static void write(id<MTLDevice> gpu,id<MTLBuffer> __strong &buffer,const void *src,size_t bytes) {
            memcpy(reserve(gpu,buffer,bytes),src,bytes);
        }
    } uploads[3]{};

    // Fixed offsets let compute and fragment readers address exactly the
    // same immutable words. Never overwrite bytes in a live generation.
    unsigned curves=0;
    size_t written=0;
    void invalidate() {
        // A new generation starts empty. Reuse storage on the serial queue.
        tiles.clear();
        published=curves=0;
    }
    void publish(const PathStore &s,id<MTLCommandBuffer> cmd,Upload &slot) {
        constexpr unsigned stride=2*pathBands, base=PathStore::capacity*stride;
        if(!paths) {
            constexpr unsigned rows=(base+2*PathStore::curve_capacity+1023)/1024;
            auto desc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA32Uint
                                                                         width:1024 height:rows mipmapped:NO];
            desc.usage=MTLTextureUsageShaderRead;
            desc.storageMode=MTLStorageModePrivate;
            paths=[gpu newTextureWithDescriptor:desc];
            check(paths,nil);
            curves=published=0;
        }
        written=0;
        require(published<=s.paths && curves<=s.used,"Slug bank reset without invalidation");
        if(published==s.paths) return;
        unsigned begin=published*stride;
        size_t bands=(s.paths*stride-begin)*16, bytes=(s.used-curves)*32;
        auto words=static_cast<float*>(Upload::reserve(gpu,slot.words,bands+bytes));
        for(unsigned i=begin;i<s.paths*stride;++i) {
            const auto &b=s.bands.cpu[i];
            words[4*(i-begin)]=base+2*(b.curves-s.curves.gpu);
            words[4*(i-begin)+1]=b.count;
        }
        static_assert(sizeof(PathCurve)==6*sizeof(float) && sizeof(Quad)==80);
        for(unsigned i=curves;i<s.used;++i)
            memcpy(words+bands/4+8*(i-curves),s.curves.cpu+i,sizeof(PathCurve));
        auto copy=[cmd blitCommandEncoder];
        check(copy,nil);
        // Split at most twice at the 1024-word texture row boundaries.
        auto append=[&](size_t offset,unsigned dst,size_t size) {
            while(size) {
                unsigned x=dst%1024;
                size_t w=std::min(size/16,size_t(1024-x));
                size_t h=x ? 1 : std::max(size/16384,size_t(1));
                [copy copyFromBuffer:slot.words sourceOffset:offset sourceBytesPerRow:16384 sourceBytesPerImage:0
                         sourceSize:MTLSizeMake(w,h,1) toTexture:paths destinationSlice:0 destinationLevel:0
                  destinationOrigin:MTLOriginMake(x,dst/1024,0)];
                offset+=16*w*h;
                size-=16*w*h;
                dst+=w*h;
            }
        };
        append(0,begin,bands);
        append(bands,base+2*curves,bytes);
        [copy endEncoding];
        written=bands+bytes;
        curves=s.used;
        published=s.paths;
    }

    // Tile allocations never overlap. Queue order protects old readers when
    // a shelf is recycled. Metal orders compute writes before the sample pass.
    static constexpr unsigned side=512, layers=8;
    struct Tile {
        uint32 x,y,w,h;
        float4 transform,bands;
        uint32 first,page;
    };
    static_assert(sizeof(Tile)==56);
    std::vector<Tile> tiles;
    void rasterize(id<MTLCommandBuffer> cmd,Upload &slot) {
        if(tiles.empty()) return;
        require(coverage!=nil,"Missing Slug coverage kernel");
        if(pages.width!=side) {
            auto desc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatR8Unorm width:side height:side mipmapped:NO];
            desc.textureType=MTLTextureType2DArray;
            desc.arrayLength=layers;
            desc.storageMode=MTLStorageModePrivate;
            desc.usage=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite;
            pages=[gpu newTextureWithDescriptor:desc];
            check(pages,nil);
        }
        Upload::write(gpu,slot.masks,tiles.data(),tiles.size()*sizeof(Tile));
        auto enc=[cmd computeCommandEncoder];
        check(enc,nil);
        [enc setComputePipelineState:coverage];
        [enc setBuffer:slot.masks offset:0 atIndex:2];
        [enc setTexture:paths atIndex:2];
        [enc setTexture:pages atIndex:3];
        [enc dispatchThreadgroups:MTLSizeMake(tiles.size(),1,1) threadsPerThreadgroup:MTLSizeMake(8,8,1)];
        [enc endEncoding];
        tiles.clear();
    }

    struct Run {
        MTLScissorRect clip;
        size_t first, count;
        id<MTLTexture> bitmap;
        bool snapshot=false;
    };
    id<MTLTexture> backdrop;
    id<MTLCommandBuffer> encode(const Paint &paint, id<MTLTexture> target, int width, int height,
                                const std::vector<Run> &runs = {}) {
        auto pass = [MTLRenderPassDescriptor new];
        pass.colorAttachments[0].texture = target;
        pass.colorAttachments[0].loadAction = MTLLoadActionClear;
        pass.colorAttachments[0].storeAction = MTLStoreActionStore;
        auto cmd = commands();
        pending=nil;
        Upload overflow{};
        auto *slot = &overflow;
        for (auto &s : uploads) {
            if (!s.reader || s.reader.status >= MTLCommandBufferStatusCompleted) {
                slot = &s;
                break;
            }
        }
        images.upload(cmd);
        publish(paint.store,cmd,*slot);
        rasterize(cmd,*slot);
        float root[4] = {2.f/width, 2.f/height};
        if (!paint.quads.empty())
            Upload::write(gpu, slot->quads, paint.quads.data(), paint.quads.size()*sizeof(Quad));
        auto quads = paint.quads.empty() ? nil : slot->quads;
        auto begin=[&]() {
            auto enc=[cmd renderCommandEncoderWithDescriptor:pass];
            require(enc != nil,"No render encoder");
            [enc setRenderPipelineState:pipeline];
            [enc setViewport:(MTLViewport){0,0,double(target.width),double(target.height),0,1}];
            [enc setVertexBytes:root length:sizeof(root) atIndex:0];
            [enc setFragmentBytes:root length:sizeof(root) atIndex:0];
            [enc setVertexBuffer:quads offset:0 atIndex:1];
            [enc setFragmentBuffer:quads offset:0 atIndex:1];
            [enc setFragmentTexture:pages atIndex:0];
            [enc setFragmentTexture:image atIndex:1];
            [enc setFragmentSamplerState:sampler atIndex:0];
            [enc setFragmentSamplerState:sampler atIndex:1];
            [enc setFragmentTexture:paths atIndex:2];
            return enc;
        };
        auto enc=begin();
        if(runs.empty() && quads)
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6 instanceCount:paint.quads.size()];
        for (const auto &run : runs) {
            if(run.snapshot) {
                [enc endEncoding];
                if(backdrop.width!=target.width || backdrop.height!=target.height) {
                    auto d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:target.pixelFormat
                                            width:target.width height:target.height mipmapped:NO];
                    d.storageMode=MTLStorageModePrivate;
                    d.usage=MTLTextureUsageShaderRead;
                    backdrop=[gpu newTextureWithDescriptor:d];
                    check(backdrop,nil);
                }
                auto copy=[cmd blitCommandEncoder];
                check(copy,nil);
                [copy copyFromTexture:target sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                           sourceSize:MTLSizeMake(target.width,target.height,1) toTexture:backdrop
                     destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
                [copy endEncoding];
                pass.colorAttachments[0].loadAction=MTLLoadActionLoad;
                enc=begin();
            }
            [enc setScissorRect:run.clip];
            [enc setFragmentTexture:run.snapshot ? backdrop : (run.bitmap ?: image) atIndex:1];
            [enc setVertexBuffer:quads offset:run.first*sizeof(Quad) atIndex:1];
            [enc setFragmentBuffer:quads offset:run.first*sizeof(Quad) atIndex:1];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:6 instanceCount:run.count];
        }
        [enc endEncoding];
        slot->reader = cmd;
        return cmd;
    }
};
