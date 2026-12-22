#import <IOSurface/IOSurfaceRef.h>
#include "atlas-metal.hpp"

static void capture(Atlas &atlas, const Paint &paint, unsigned w, unsigned h, unsigned frame) {
    auto surface = IOSurfaceCreate((__bridge CFDictionaryRef)@{
        (id)kIOSurfaceWidth:@(w), (id)kIOSurfaceHeight:@(h),
        (id)kIOSurfaceBytesPerElement:@4, (id)kIOSurfacePixelFormat:@((int)'BGRA')});
    require(surface != nullptr, "No IOSurface");
    auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                  width:w height:h mipmapped:NO];
    desc.usage = MTLTextureUsageRenderTarget;
    desc.storageMode = MTLStorageModeShared;
    id<MTLTexture> __attribute__((objc_precise_lifetime)) target = [atlas.gpu newTextureWithDescriptor:desc iosurface:surface plane:0];
    CFRelease(surface); // The texture retains its backing surface.
    check(target, nil);
    auto cmd = atlas.encode(paint,target,w,h);
    [cmd commit];
    [cmd waitUntilCompleted];
    if (cmd.status != MTLCommandBufferStatusCompleted) check(nil, cmd.error);
    size_t stride = IOSurfaceGetBytesPerRow(surface);
    auto pixels = [NSMutableData dataWithLength:size_t(w)*h*4];
    require(stride >= w*4 && IOSurfaceLock(surface, kIOSurfaceLockReadOnly, nullptr)==0, "IOSurface read failed");
    for (unsigned y=0; y<h; ++y) {
        auto row = static_cast<const uint8_t *>(IOSurfaceGetBaseAddress(surface)) + y*stride;
        auto dst = static_cast<uint8_t *>(pixels.mutableBytes) + y*w*4;
        for (unsigned i=0; i<w*4; i+=4) {
            dst[i]=row[i+2]; dst[i+1]=row[i+1]; dst[i+2]=row[i]; dst[i+3]=row[i+3];
        }
    }
    IOSurfaceUnlock(surface, kIOSurfaceLockReadOnly, nullptr);
    NSString *name = [NSString stringWithFormat:@"frame-%u.rgba",frame];
    require([pixels writeToFile:name atomically:YES], "Cannot write frame");
    printf("%s %ux%u stride=%zu quads=%zu paths=%u\n",name.UTF8String,w,h,stride,paint.quads.size(),atlas.published);
}

int main(int argc,char **argv) { @autoreleasepool {
    try {
        setbuf(stdout, nullptr);
#if TARGET_OS_SIMULATOR
        NSString *folder = NSProcessInfo.processInfo.environment[@"PETAFAB_PROBE"] ?: @"mondo";
        require(chdir([NSHomeDirectory() stringByAppendingPathComponent:folder].fileSystemRepresentation)==0,
                "Missing simulator probe directory");
#endif
        require(argc >= 3, "Usage: mount SITE WIDTHxHEIGHT [key=KEY | event=[op,x,y,key,attrs] | WIDTHxHEIGHT | site=SITE]...");
        Atlas atlas;
        FoilStage stage;
        Paint paint;
        std::vector<byte> storage(PathStore::storage);
        unsigned frame = 0;
        for (int i=1; i<argc; ++i) { @autoreleasepool {
            std::string arg(argv[i]);
            if (i==1 || arg.starts_with("site=")) {
                const char *dir = argv[i] + (i==1 ? 0 : 5);
                stage.open(dir,"/io/render/metal|/io/text/outlines/bundle|"
                               "/io/input/pointer/single|/io/input/pointer/multi");
                paint = Paint{};
                paint.open({{storage.data(),storage.data(),storage.size()}}, dir);
                atlas.invalidate();
                continue;
            }
            if (arg.starts_with("key=")) {
                require(stage.send("key",0,0,arg.substr(4)), "Key did not update the stage");
            } else if (arg.starts_with("event=")) {
                const auto e = FoilStage::Json::parse(arg.substr(6));
                require(e.is_array() && e.size()==5, "Expected [op,x,y,key,attrs]");
                stage.send(e.at(0),e.at(1),e.at(2),e.at(3),e.at(4));
            } else {
                unsigned w,h;
                char extra;
                require(sscanf(argv[i],"%ux%u%c",&w,&h,&extra)==2 && w && h && w<=8192 && h<=8192, "Invalid size");
                stage.send("resize",w,h);
            }
            paint.prepare(stage,[&] { atlas.invalidate(); });
            capture(atlas,paint,stage.width,stage.height,frame++);
        }}
        require(frame>0, "Missing frame");
    } catch (const std::exception &e) { fprintf(stderr,"%s\n",e.what()); return 1; }
    return 0;
}}
