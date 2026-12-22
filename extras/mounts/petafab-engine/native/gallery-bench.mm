// Run the same physical viewport on macOS and iOS Simulator.
// CSV timings are microseconds. Every sampled frame waits for Metal completion.
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <CoreGraphics/CoreGraphics.h>
#define float16_t AtlasHalfBits
#include <NoGraphicsAPIUtility/shader_types.h>
#undef float16_t
#include "atlas-metal.hpp"
#include "gallery-paint.hpp"
#include "gesture-input.hpp"

int main(int argc,char **argv) { @autoreleasepool {
    try {
        require(argc>=3,"usage: gallery-bench BUNDLE ROUTES [samples]");
        int samples=argc>3?atoi(argv[3]):32;
        require(samples>0,"expected positive sample count");
        std::ifstream routes(argv[2]);
        std::string page;
        Atlas atlas([NSString stringWithUTF8String:argv[1]]);
        auto desc=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:1206 height:2334 mipmapped:NO];
        desc.usage=MTLTextureUsageRenderTarget;
        desc.storageMode=MTLStorageModeShared;
        auto target=[atlas.gpu newTextureWithDescriptor:desc];
        check(target,nil);
        goobase::Scene scene;
        scene.open(argv[1]);
        goobase::Gestures gestures;
        gestures.open();
        const bool trace=getenv("GOO_TRACE_METAL")!=nullptr;
        printf("route,mode,event,frame,prepare,paint,encode,complete,total,tiles,masks,curves,offset%s\n",
               trace ? ",commit,gpu,quads,runs,pathBytes,bankBytes,imageBytes,residentImages,meshBytes,sceneRenders,pipelineBuilds,mount,pipeline" : "");
        const bool verify=getenv("GOO_VERIFY_RENDER")!=nullptr;
        const bool resident=getenv("GOO_RESIDENT")!=nullptr;
        std::unique_ptr<GalleryPaint> renderer;
        int pages=0;
        while(routes>>page) {
            for(int cycle=0;cycle<(resident?1:3);++cycle) { @autoreleasepool {
                // Normally rotate policies with empty caches. Navigation
                // measures one automatic renderer across successive mounts.
                unsigned mode=resident?0:(pages+cycle)%3;
                if(!renderer || !resident) {
                    renderer=std::make_unique<GalleryPaint>(argv[1]);
                    atlas.invalidate();
                    atlas.images.clear();
                    scene.resident.reset();
                }
                auto &paint=*renderer;
                paint.overrideMode=mode;
                auto mounting=goobase::ns();
                scene.gallery=std::make_unique<goobase::Gallery>(scene.vm.get(),page.c_str());
                scene.resize(402,778);
                auto mounted=goobase::ns()-mounting;
                require(goobase::str(scene.meta.at("page"))=="catalog/"+page,"unexpected page");
                std::string pane;
                bool horizontal=false;
                int limit=0,initial=0;
                for(auto &p:scene.panes) if(!p.horizontal && p.maximum>limit) {
                    pane=p.id; limit=p.maximum; initial=p.offset;
                }
                if(!limit) for(auto &p:scene.panes) if(p.maximum>limit) {
                    pane=p.id; limit=p.maximum; initial=p.offset; horizontal=p.horizontal;
                }
                int travel=std::min(384,limit);
                int offset=initial;
                // Warm the normal five-point capture threshold. Keep the same
                // scroll positions as the original direct-offset benchmark.
                gestures.reset();
                int x=512,y=512;
                if (travel) {
                    gestures.send("down",1,"touch",x+5*horizontal,y+5*!horizontal,500,0,
                                  pane,"surface",{pane,pane,pane,pane});
                    auto press=gestures.send("move",1,"touch",x,y,500,8);
                    require(press.action=="scroll" && press.target==pane,"Scroll capture failed");
                }
                for(int j=-2;j<samples;j++) { @autoreleasepool {
                    auto t0=goobase::ns();
                    if(j>=0 && travel) {
                        int dist=std::max(1,std::min(12,travel/12));
                        int phase=(initial+(j+1)*dist)%(2*travel);
                        int expected=std::clamp(initial-travel/2,0,limit-travel)+std::min(phase,2*travel-phase);
                        (horizontal ? x : y) += offset-expected;
                        auto move=gestures.send("move",1,"touch",x,y,500,(j+2)*1000/120);
                        require(move.action=="scroll" && move.target==pane && move.horizontal==horizontal,
                                "Lost gesture capture");
                        offset-=move.horizontal ? move.dx : move.dy;
                        require(offset==expected,"Wrong gesture delta");
                        scene.send({{"type","scroll"},{"id",move.target},{"offset",offset}});
                        bool applied=false;
                        for(auto &p:scene.panes) if(p.id==pane && p.offset==offset) applied=true;
                        require(applied,"Scroll not applied");
                    }
                    auto t1=goobase::ns();
                    paint.emit(scene,atlas,CGSizeMake(1206,2334),"","");
                    auto t2=goobase::ns();
                    auto tiles=atlas.tiles.size();
                    auto cmd=atlas.encode(paint,target,402,778,paint.runs);
                    auto submit=trace ? goobase::ns() : 0;
                    [cmd commit];
                    auto t3=goobase::ns();
                    [cmd waitUntilCompleted];
                    auto t4=goobase::ns();
                    require(cmd.status==MTLCommandBufferStatusCompleted,"Metal completion failed");
                    int masks=0,curves=0;
                    for(auto &q:paint.quads) { masks+=q.textured==atlasGlyph; curves+=q.textured==atlasPath; }
                    printf("%s,%s,%s,%d,%.2f,%.2f,%.2f,%.2f,%.2f,%zu,%d,%d,%d",page.c_str(),
                           mode==0?"auto":mode==1?"bitmap":"slug",limit?"scroll":"redraw",j,
                           (t1-t0)*.001,(t2-t1)*.001,(t3-t2)*.001,(t4-t3)*.001,(t4-t0)*.001,tiles,masks,curves,offset);
                    if(trace) {
                        const double start=cmd.GPUStartTime, end=cmd.GPUEndTime;
                        printf(",%.2f,%.2f,%zu,%zu,%zu,%lu",(t3-submit)*.001,
                               start>0 && end>start ? (end-start)*1e6 : -1.,paint.quads.size(),paint.runs.size(),
                               atlas.written,(unsigned long)(atlas.paths.height*16384));
                        printf(",%zu,%zu,%zu,%zu,%zu,%.2f,%.2f",atlas.images.uploaded,atlas.images.used,
                               paint.meshes.uploaded,paint.meshes.draws,paint.meshes.builds,j==-2?mounted*.001:0.,
                               paint.meshes.buildTime*.001);
                    }
                    putchar('\n');
                    if(j==-2 && verify) {
                        for(const auto &r:scene.gallery->capabilities) {
                            fprintf(stderr,"%s %s\n",page.c_str(),r.dump().c_str());
                            if(r.at("contract")!="memory")
                                require(r.at("status")=="active","Unserved render requirement");
                        }
                        for(auto &[key,view]:paint.surfaces)
                            require(view.image && view.version,"Unrendered model");
                    }
                    if(j==-2 && getenv("GOO_CAPTURE")) {
                        std::vector<unsigned> pixels(1206*2334);
                        [target getBytes:pixels.data() bytesPerRow:1206*4 fromRegion:MTLRegionMake2D(0,0,1206,2334) mipmapLevel:0];
                        std::ofstream(std::string(getenv("GOO_CAPTURE"))+std::to_string(mode)+".bgra",std::ios::binary)
                            .write((char*)pixels.data(),pixels.size()*4);
                    }
                }}
                fflush(stdout);
            }}
            ++pages;
        }
        require(pages>0,"empty routes file");
        fprintf(stderr,"completed %d routes\n",pages);
    } catch(const std::exception &e) { fprintf(stderr,"%s\n",e.what());return 1; }
}}
