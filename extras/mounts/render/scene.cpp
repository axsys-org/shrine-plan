#include "glyphs.hpp"
#include "camera.hpp"
#include <SDL3/SDL.h>
#include "sdl3_linux.hpp"
#include <algorithm>
#include <cmath>
#include <csignal>
#include <netinet/in.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <unistd.h>

// Give Shrine a loopback-only listener. Enki's Listen binds all interfaces.
extern "C" size_t ax_fd_add(int fd);
extern "C" int ax_fd_close(size_t handle);

namespace published {
#include "bunny.h"
#include "finish-layout.h"
}

namespace {
constexpr auto format=Format::bgra8_unorm;
using Words=std::vector<uint32>;
struct Window {
    SDL_Window* handle{};
    LinuxWindow native{};
};

struct Loopback {
    size_t handle=SIZE_MAX;
    unsigned port=0;
    std::string token;
    ~Loopback() { if (handle!=SIZE_MAX) ax_fd_close(handle); }
    void open() {
        unsigned char bytes[20];
        check(getrandom(bytes,sizeof(bytes),0)==sizeof(bytes),"private mount token");
        for (auto b:bytes) {
            constexpr char hex[]="0123456789abcdef";
            token+=hex[b>>4];
            token+=hex[b&15];
        }
        std::signal(SIGPIPE,SIG_IGN);
        int fd=socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC,0);
        check(fd>=0,"loopback socket");
        handle=ax_fd_add(fd);
        if (handle==SIZE_MAX) close(fd);
        check(handle!=SIZE_MAX,"Enki descriptor table");
        sockaddr_in address{};
        address.sin_family=AF_INET;
        address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
        socklen_t length=sizeof(address);
        auto addr=reinterpret_cast<sockaddr*>(&address);
        check(!bind(fd,addr,length) && !listen(fd,32) && !getsockname(fd,addr,&length),"loopback listener");
        port=ntohs(address.sin_port);
    }
};

struct Scene : SlugSurface {
    std::unique_ptr<GooRuntime,decltype(&goo_runtime_close)> app{nullptr,goo_runtime_close};
    std::unique_ptr<GooActor,decltype(&goo_actor_close)> actor{nullptr,goo_actor_close};
    Kernel cameras{camera::bundle,sizeof(camera::bundle),camera::hash};
    Storage finish,stage,controls,labels,panel;
    PSO* ink{};
    uint32 instances{};
    std::string title;
    Words prior,scratch;
    std::vector<std::pair<size_t,size_t>> patches;
    uint64 revision=0,bytes=0,writes=0,roots=0;

    using SlugSurface::SlugSurface;
    ~Scene() {
        wait_idle(device);
        if (ink) destroy_pso(ink);
        panel.destroy();
        labels.destroy();
        controls.destroy();
        finish.destroy();
        stage.destroy();
    }
    // Immutable instanced Goo quads and analytical text share one material
    // allocation with the mesh. Only the viewport varies between windows.
    void prepare(Value display,const std::string& pipeline) {
        openFont("panel.ttf");
        Root packet{};
        packet.width=goo_at(display,0);
        packet.height=goo_at(display,1);
        auto groups=goo_at(display,3);
        std::vector<uint32> data;
        std::vector<Letter> glyphs;
        std::vector<float> advances;
        for (unsigned g=0;g<goo_count(groups);g++) {
            auto group=goo_at(groups,g),layers=goo_at(group,3);
            uint32 word=goo_at(group,0),maximum=goo_at(group,1),scale=goo_at(group,2);
            check(word<prior.size() && maximum,"control binding");
            for (unsigned i=0;i<goo_count(layers);i++) {
                auto layer=goo_at(layers,i),bounds=goo_at(layer,0);
                check(goo_count(layer)==8 && goo_count(bounds)==4,"control layer");
                for (unsigned j=0;j<4;j++) data.push_back(goo_at(bounds,j));
                for (unsigned j=1;j<=5;j++) data.push_back(goo_at(layer,j));
                auto run=shape(text(goo_at(layer,6)),float(goo_at(layer,7)),advances);
                data.insert(data.end(),{uint32(glyphs.size()),uint32(run.size()),word,maximum,scale});
                glyphs.insert(glyphs.end(),run.begin(),run.end());
                ++instances;
            }
        }
        check(instances && !glyphs.empty(),"empty inspector");
        upload(controls,data.data(),data.size()*sizeof(uint32));
        upload(labels,glyphs.data(),glyphs.size()*sizeof(Letter));
        packet.triangles=controls.buffer.range.gpu;
        packet.letters=labels.buffer.range.gpu;
        packet.paths=paths.bands.gpu;
        packet.finish=finish.buffer.range.gpu;
        upload(panel,&packet,sizeof(packet));
        ink=Program::load(device,pipeline.c_str(),format);
        check(ink,"panel pipeline");
    }
    void open(const std::map<std::string,const char*>& assets,const Loopback& ui) {
        auto code=Program::code("bunny.p6");
        app.reset(goo_runtime_open(reinterpret_cast<unsigned char*>(code.data()),code.size(),published::hash));
        check(bool(app),"scene runtime");
        actor.reset(goo_actor_open(app.get(),"/scene/bunny",nullptr,[](void*,Value) {
            SDL_Event ready{};
            ready.type=SDL_EVENT_USER;
            SDL_PushEvent(&ready);
        }));
        check(bool(actor),"scene actor");
        auto input=goo_actor_begin(actor.get());
        goo_nat(input,1);
        published::push_layout(input);
        if (ui.port) {
            goo_nat(input,ui.handle);
            goo_nat(input,ui.port);
            goo_str(input,ui.token.data(),ui.token.size());
        }
        auto boot=goo_actor_send(actor.get(),ui.port?5:2,nullptr);
        check(goo_count(boot)==3,"incompatible material reflection");
        auto shared=goo_at(goo_at(boot,0),0);
        check(goo_count(shared)==4,"missing or inconsistent scene mounts");
        title=text(goo_at(shared,0));
        load(assets.at(text(goo_at(shared,1))),assets.at(text(goo_at(shared,2))),
             text(goo_at(shared,3)).c_str(),format);
        auto count=goo_at(goo_at(boot,2),2);
        check(count && count<=UINT32_MAX/sizeof(uint32),"reflected stride");
        prior.resize(count);
        scratch.resize(count);
        finish.buffer=create_gpu_heap(device,count*sizeof(uint32),MemoryType::gpu_only);
        stage.buffer=create_gpu_heap(device,count*sizeof(uint32));
        check(finish.buffer.owner && stage.buffer.owner,"material memory");
        prepare(goo_at(boot,2),text(goo_at(boot,1)));
        refresh(true);
    }
    bool refresh(bool first=false) {
        if (!first) {
            if (!goo_actor_next(actor.get(),false)) return false;
            while (goo_actor_next(actor.get(),false)) {}
        }
        goo_nat(goo_actor_begin(actor.get()),0);
        auto frame=goo_actor_send(actor.get(),1,nullptr);
        check(goo_count(frame)==3,"scene frame");
        auto next=goo_at(frame,0),a=goo_at(frame,1),b=goo_at(frame,2);
        check(next>=revision && goo_count(a)==prior.size() && goo_count(b)==prior.size(),"mounted material");
        auto& words=scratch;
        patches.clear();
        for (size_t i=0;i<words.size();++i) {
            check(goo_at(a,i)==goo_at(b,i) && goo_at(a,i)<=UINT32_MAX,"mounts disagree");
            words[i]=uint32(goo_at(a,i));
        }
        check(first || next!=revision || words==prior,"inconsistent revision");
        revision=next;
        if (!first && words==prior) return false;

        // The device owns one stable destination. Only wait to recycle the
        // upload slot. Queue barriers protect all readers of the destination.
        cache.wait(stage.last);
        reset_command_pool(pool);
        auto cmd=begin_commands(pool);
        auto src=stage.buffer.range,dst=finish.buffer.range;
        barrier(cmd,Stage::vertex|Stage::fragment|Stage::transfer,Access::shader_read|Access::transfer_write,
                Stage::transfer,Access::transfer_write);
        auto before=bytes;
        for (size_t i=0;i<words.size();) {
            if (!first && words[i]==prior[i]) { ++i; continue; }
            const auto start=i++;
            while (i<words.size() && (first || words[i]!=prior[i])) ++i;
            const size_t offset=start*sizeof(uint32),n=(i-start)*sizeof(uint32);
            memcpy(src.cpu+offset,words.data()+start,n);
            copy_memory(cmd,{src.gpu+offset,n},{dst.gpu+offset,n});
            patches.emplace_back(offset,n);
            bytes+=n;
            ++writes;
        }
        barrier(cmd,Stage::transfer,Access::transfer_write,Stage::vertex|Stage::fragment,Access::shader_read);
        cache.submit_one(cmd,{&stage,&finish});
        prior.swap(scratch);
        std::string values;
        for (auto value:prior) {
            if (!values.empty()) values+=' ';
            values+=std::to_string(value);
        }
        SDL_Log("Grove revision %llu   both mounts [%s]   GPU %llu bytes",
                (unsigned long long)revision,values.c_str(),(unsigned long long)(bytes-before));
        return true;
    }
};

struct View {
    Scene& s;
    unsigned index;
    Swapchain* chain;
    CommandPool* pool;
    Storage depth,root;
    uint32x2 extent{};
    Root drawRoot{};
    float zoom=1;
    uint32 rect[4]{};
    SDL_Window* window;
    int width{},height{};
    uint64 seen{};
    bool grabbed=false;

    bool input(const char* op,float x=0,float y=0) {
        auto vm=goo_actor_begin(s.actor.get());
        goo_nat(vm,2);
        goo_nat(vm,index);
        goo_str(vm,op,strlen(op));
        goo_nat(vm,uint32(std::max(0.f,x)));
        goo_nat(vm,uint32(std::max(0.f,y)));
        goo_nat(vm,width);
        goo_nat(vm,height);
        goo_nat(vm,seen);
        auto reply=goo_actor_send(s.actor.get(),8,nullptr);
        check(goo_count(reply)==2,"control event");
        return goo_at(reply,0)!=0;
    }

    View(Scene& scene,unsigned id,SDL_Window* w,Swapchain* swap):
        s(scene),index(id),chain(swap),pool(create_command_pool(s.device)),window(w) {
        check(chain && pool,"camera resources");
        drawRoot.triangles=s.triangles.buffer.range.gpu;
        drawRoot.finish=s.finish.buffer.range.gpu;
        move("mount",id);
    }
    ~View() {
        // Draw completion alone does not release the presentation contexts.
        wait_idle(s.device);
        depth.destroy();
        root.destroy();
        destroy_command_pool(pool);
        destroy_swapchain(chain);
    }
    bool move(const char* cmd,uint32 x=0,uint32 y=0) {
        auto camera=s.cameras.step(index,cmd,x,y);
        check(goo_count(camera)==5,"camera packet");
        auto yaw=uint32(goo_at(camera,0));
        float scale=float(goo_at(camera,3))*1e-6f;
        bool changed=zoom!=scale;
        zoom=scale;
        if (root.buffer.owner && yaw==drawRoot.view[0]) return changed;
        s.cache.wait(root.last);
        drawRoot.view[0]=yaw;
        s.upload(root,&drawRoot,sizeof(drawRoot));
        ++s.roots;
        return true;
    }

    // The check draws the identical root and pipeline into a readable target
    // as well. Window-system images need no transfer usage or screencopy.
    bool drawFrame(Storage* target=nullptr,Storage* pixels=nullptr) {
        s.cache.wait(root.last);
        reset_command_pool(pool);
        auto cmd=begin_commands(pool);
        SwapchainFrame f{};
        if (target) {
            initialize_texture(cmd,target->texture);
            f={.render_view=target->color,.extent={512,512}};
        } else f=acquire_swapchain(cmd,chain);
        if (!f.render_view) { end_commands(cmd); return false; }
        // Goo receives the same logical coordinates as SDL pointer events.
        // Only the final viewports convert into physical framebuffer pixels.
        int w=int(f.extent.x),h=int(f.extent.y);
        if (!target) SDL_GetWindowSize(window,&w,&h);
        if (width!=w || height!=h) {
            width=std::max(w,1);
            height=std::max(h,1);
            auto vm=goo_actor_begin(s.actor.get());
            goo_nat(vm,3);
            goo_nat(vm,width);
            goo_nat(vm,height);
            auto placement=goo_actor_send(s.actor.get(),3,nullptr);
            check(goo_count(placement)==4,"control placement");
            for (unsigned i=0;i<4;++i) rect[i]=goo_at(placement,i);
        }
        if (extent.x!=f.extent.x || extent.y!=f.extent.y) {
            extent=f.extent;
            depth.destroy();
            s.image(depth,{.extent={extent.x,extent.y,1},.format=Format::d32_float,.usage=TextureUsage::depth_stencil_attachment});
            depth.color=create_render_view(depth.texture);
            check(depth.color,"view depth");
            initialize_texture(cmd,depth.texture);
        }
        barrier(cmd,Stage::depth_stencil_tests,Access::depth_stencil_write,Stage::depth_stencil_tests,Access::depth_stencil_write);
        set_texture_descriptor_heap(cmd,s.texture.sampled);
        set_sampler_descriptor_heap(cmd,s.sampler);
        begin_render_pass(cmd,{.colors={{.render_view=f.render_view,.load=LoadOp::clear,.clear={.088f,.048f,.040f,1}}},
            .depth={.render_view=depth.color,.load=LoadOp::clear,.store=StoreOp::discard}});
        bool visible=rect[2] && rect[3];
        float sx=float(extent.x)/width, sy=float(extent.y)/height;
        float viewHeight=visible ? rect[1]*sy : extent.y;
        float side=std::min(float(extent.x),viewHeight)*zoom;
        set_viewport(cmd,{.x=(extent.x-side)*.5f,.y=(viewHeight-side)*.5f,.width=side,.height=side});
        set_depth_stencil(cmd,{.depth_test=true,.depth_write=true});
        bind_pso(cmd,s.pso);
        draw(cmd,root.buffer.range.gpu,s.vertices,1);
        if (visible) {
            set_viewport(cmd,{.x=rect[0]*sx,.y=rect[1]*sy,.width=rect[2]*sx,.height=rect[3]*sy});
            set_depth_stencil(cmd,{});
            bind_pso(cmd,s.ink);
            draw(cmd,s.panel.buffer.range.gpu,6,s.instances);
        }
        end_render_pass(cmd);
        seen=s.revision;
        if (target) {
            barrier(cmd,Stage::color_output,Access::color_write,Stage::transfer,Access::transfer_read);
            copy_texture_to_memory(cmd,target->texture,gpu_range(pixels->buffer));
            barrier(cmd,Stage::transfer,Access::transfer_write,Stage::host,Access::host_read);
        }
        s.cache.submit_one(cmd,{&root,&depth,&s.finish,&s.triangles,&s.texture},{},!target);
        return true;
    }
};

using Image=std::vector<uint32>;
Image capture(View& v) {
    Storage color,pixels;
    v.s.image(color,{.extent={512,512,1},.format=format,.usage=TextureUsage::color_attachment|TextureUsage::transfer_source});
    color.color=create_render_view(color.texture);
    pixels.buffer=create_gpu_heap(v.s.device,512*512*4,MemoryType::readback);
    check(pixels.buffer.owner && color.color && v.drawFrame(&color,&pixels),"capture");
    v.s.cache.wait(v.root.last);
    Image out(512*512);
    memcpy(out.data(),pixels.buffer.range.cpu,out.size()*sizeof(uint32));
    color.destroy(); pixels.destroy();
    return out;
}

void verify(Scene& s,View& a,View& b) {
    auto eval=[&](const char* code,const char* expected) {
        auto answer=text(goo_runtime_eval(s.app.get(),code));
        printf("%s -> %s\n",code,answer.c_str());
        check(answer==expected,"Eden result");
    };
    auto present=[&]{check(a.drawFrame() && b.drawFrame(),"both native swapchains");};
    present();
    eval("(bunny/inspect eden).mesh",R"("chocolate-rabbit")");
    eval("(bunny/surface eden).calls.len","1");
    eval("(bunny/read eden).revision","0");
    eval("(material/effects eden bunny/name)",
         R"("/scene/bunny/surface <- /finish/roughness /finish/metallic /light/azimuth /effects/exposure\n/interface/finish <- /finish/roughness /finish/metallic /light/azimuth /effects/exposure")");
    auto imageA=capture(a),imageB=capture(b);
    check(imageA!=imageB && s.bytes==(s.prior.size()*sizeof(uint32)),"distinct views, single initial upload");
    a.move("down",50000); a.move("motion",147000); a.move("up");
    auto orbit=capture(a);
    check(imageA!=orbit && imageB==capture(b) && s.bytes==(s.prior.size()*sizeof(uint32)),"local orbit");
    auto rootWrites=s.roots; auto assetWrites=s.assetWrites;
    auto mesh=s.triangles.buffer.range.gpu,material=s.finish.buffer.range.gpu;
    auto pipeline=s.pso;
    present();
    eval("(bunny/coat eden 875).status","200");
    check(s.refresh() && s.revision==1 && s.bytes==(s.prior.size()*sizeof(uint32))+4 && s.writes==2,"one four-byte patch");
    present();
    auto editedA=capture(a),editedB=capture(b);
    auto diff=[](const Image& x,const Image& y) {
        unsigned n=0;
        for (size_t i=0;i<x.size();++i) n+=x[i]!=y[i];
        return n;
    };
    auto changeA=diff(orbit,editedA),changeB=diff(imageB,editedB);
    check(changeA && changeB && s.roots==rootWrites && s.assetWrites==assetWrites &&
          pipeline==s.pso && mesh==s.triangles.buffer.range.gpu && material==s.finish.buffer.range.gpu &&
          a.drawRoot.finish==material && b.drawRoot.finish==material,"both views shade the same stable allocation");
    eval(R"((shared/edit eden (shared/snapshot bunny/name (bunny/read eden).slot 0 "" 200) "roughness" 875).status)","200");
    eval(R"((shared/edit eden (shared/snapshot bunny/name (bunny/read eden).slot 0 "" 200) "roughness" 500).status)","409");
    eval("(bunny/coat eden 1001).status","422");
    eval("(bunny/read eden).revision","1");
    check(!s.refresh(),"retry or rejection published");
    goo_runtime_collect(s.app.get());
    b.move("wheel",1000,0);
    check(editedA==capture(a) && editedB!=capture(b),"local zoom through GC");
    eval("(bunny/coat eden 320).status","200");
    check(s.refresh() && s.revision==2 && s.bytes==(s.prior.size()*sizeof(uint32))+8 && s.writes==3,"restore patch");
    b.move("reset");
    check(capture(a)==orbit && capture(b)==imageB,"pixel-exact restore");
    // Compare both the native control and the scene separately. A moving
    // thumb alone must not satisfy the material test (or vice versa).
    auto split=orbit.begin()+512*a.rect[1];
    auto boundary=split-orbit.begin();
    check(!std::equal(orbit.begin(),split,editedA.begin()) &&
          !std::equal(split,orbit.end(),editedA.begin()+boundary) &&
          std::equal(editedA.begin()+boundary,editedA.end(),editedB.begin()+boundary),
          "same controls, separate scene changes");
    auto panel=s.panel.buffer.range.gpu;
    auto slide=[&](View& view,const char* action,float fraction) {
        return view.input(action,view.rect[0]+23+254*fraction,view.rect[1]+46);
    };
    check(slide(a,"down",.5f) && s.refresh(),"A slider");
    eval("(bunny/read eden).projection",R"("500")");
    check(slide(a,"motion",1) && s.refresh() && slide(a,"up",1) && !s.refresh(),"A drag");
    eval("(bunny/read eden).projection",R"("1000")");
    capture(b);
    check(slide(b,"down",0) && s.refresh(),"B slider");
    eval("(bunny/read eden).projection",R"("0")");
    eval("(bunny/coat eden 875).status","200");
    check(s.refresh() && slide(b,"motion",.5f) && slide(b,"up",.5f) && !s.refresh(),"stale gesture");
    eval("(bunny/read eden).revision","6");
    check(capture(a)==editedA && capture(b)==editedB,"Eden wins stale drag");
    check(b.input("down",256,b.rect[1]+78) && b.input("up",256,b.rect[1]+78) && s.refresh(),"B preset");
    check(capture(a)==orbit && capture(b)==imageB && s.revision==7 && s.bytes==(s.prior.size()*sizeof(uint32))+28 &&
          s.writes==8 && s.roots==rootWrites && s.assetWrites==assetWrites &&
          s.panel.buffer.range.gpu==panel && s.finish.buffer.range.gpu==material,
          "one shared material word and stable controls");
    // Keyboard editing uses the same Goo scale and the same grants.
    a.input("cancel");
    check(a.input("Tab") && a.input("Right") && s.refresh(),"focus and step");
    eval("(bunny/read eden).projection",R"("321")");
    capture(a);
    check(a.input("Left") && s.refresh() && s.revision==9 && s.bytes==(s.prior.size()*sizeof(uint32))+36 &&
          s.writes==10 && capture(a)==orbit && capture(b)==imageB,"keyboard restore");
    // Check actual copy calls, including adjacent and disjoint fields.
    using Patches=decltype(s.patches);
    auto last=capture(a);
    auto expect=[&](Words expected,Patches ranges) {
        check(s.refresh() && s.prior==expected && s.patches==ranges,"unexpected material patch");
        auto x=capture(a),y=capture(b);
        check(std::equal(x.begin()+boundary,x.end(),y.begin()+boundary),"inspectors disagree");
        check(!std::equal(x.begin(),x.begin()+boundary,last.begin()),"unchanged shading");
        check(!std::equal(x.begin()+boundary,x.end(),last.begin()+boundary),"unchanged inspector");
        last.swap(x);
        printf("rev %llu, GPU (offset, bytes)",(unsigned long long)s.revision);
        for (auto [offset,size]:ranges) printf(" (%zu, %zu)",offset,size);
        puts("");
    };
    auto scrub=[&](View& v,unsigned y) {
        check(v.input("down",256,v.rect[1]+y) && v.input("up",256,v.rect[1]+y),"generated native slider");
    };
    scrub(a,136);
    expect({320,500,0,1000},{{4,4}});
    scrub(b,192);
    expect({320,500,3142,1000},{{8,4}});
    scrub(a,248);
    expect({320,500,3142,2000},{{12,4}});
    eval(R"((bunny/patch eden (bunny/read eden) [(* "exposure" 3000) (* "roughness" 125)]).status)","200");
    expect({125,500,3142,3000},{{0,4},{12,4}});
    eval(R"((bunny/patch eden (bunny/read eden) [(* "azimuth" 5000) (* "metallic" 700)]).status)","200");
    expect({125,700,5000,3000},{{4,8}});
    eval(R"((bunny/patch eden (shared/snapshot bunny/name (bunny/read eden).slot 12 "" 200) [(* "roughness" 125) (* "exposure" 3000)]).status)","200");
    eval(R"((bunny/patch eden (bunny/read eden) [(* "exposure" 4001) (* "metallic" 0)]).status)","422");
    eval(R"((shared/edit eden (bunny/read eden) "expected" 0).status)","422");
    check(!s.refresh() && s.revision==14,"rejection or retry changed material");
    eval(R"((shared/edit eden (bunny/read eden) "exposure" 3000).status)","200");
    check(!s.refresh() && s.patches.empty() && s.revision==15,"equal value copied");
    eval(R"((bunny/patch eden (bunny/read eden) [(* "metallic" 1000) (* "azimuth" 0) (* "roughness" 320) (* "exposure" 1000)]).status)","200");
    check(s.refresh() && s.patches==Patches{{0,16}} && capture(a)==orbit && capture(b)==imageB &&
          s.roots==rootWrites && s.assetWrites==assetWrites && pipeline==s.pso &&
          panel==s.panel.buffer.range.gpu && material==s.finish.buffer.range.gpu,"full restore");
    printf("PASS 2 windows, %u vertices, local orbit and zoom. Changed %u / %u pixels. "
           "Four bytes per changed field, zero root or asset rewrites.\n",s.vertices,changeA,changeB);
}

void play(Scene& s,Window (&windows)[2],bool test) {
    std::unique_ptr<View> views[2];
    for (unsigned i=0;i<2;++i) {
        SDL_SetWindowTitle(windows[i].handle,("Petafab   /   "+s.title+(i?"   B":"   A")).c_str());
        views[i]=std::make_unique<View>(s,i,windows[i].handle,i?create_swapchain(s.device,windows[i].native):get_swapchain(s.device));
    }
    if (test) return verify(s,*views[0],*views[1]);
    check(text(goo_runtime_eval(s.app.get(),nullptr))=="ready","Eden prompt");
    puts("Scrub any slider or choose a preset in either window.\nDrag to orbit, wheel to zoom, R to reset the focused camera.\n"
         "(bunny/coat eden 110)   glossy      (bunny/coat eden 875)   matte\n"
         "(bunny/values eden)     settings    (bunny/parameters eden) bindings");
    unsigned dirty=3;
    while (views[0] || views[1]) {
        SDL_Event e;
        bool pending=dirty ? SDL_PollEvent(&e) : SDL_WaitEventTimeout(&e,250);
        while (pending) {
            if (e.type==SDL_EVENT_QUIT) return;
            auto* handle=SDL_GetWindowFromEvent(&e);
            unsigned i=handle==windows[0].handle ? 0 : 1;
            auto& w=windows[i];
            if (handle && w.handle==handle) {
                auto& v=*views[i];
                auto pos=[](float x){return uint32(std::llround(x*1000.)+0x80000000ll);};
                bool redraw=false;
                if (e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                    views[i].reset();
                    SDL_DestroyWindow(std::exchange(w.handle,nullptr));
                } else if (e.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
                    w.native.extent={unsigned(e.window.data1),unsigned(e.window.data2)};
                    redraw=true;
                } else if (e.type==SDL_EVENT_WINDOW_EXPOSED) redraw=true;
                else if (e.type==SDL_EVENT_MOUSE_BUTTON_DOWN && e.button.button==SDL_BUTTON_LEFT) {
                    v.grabbed=v.input("down",e.button.x,e.button.y);
                    if (!v.grabbed) v.move("down",pos(e.button.x));
                } else if (e.type==SDL_EVENT_WINDOW_FOCUS_LOST) {
                    v.input("cancel");
                    v.grabbed=false;
                    v.move("up");
                } else if (e.type==SDL_EVENT_MOUSE_BUTTON_UP && e.button.button==SDL_BUTTON_LEFT) {
                    if (v.grabbed) v.input("up",e.button.x,e.button.y);
                    else v.move("up");
                    v.grabbed=false;
                } else if (e.type==SDL_EVENT_MOUSE_MOTION && (e.motion.state & SDL_BUTTON_LMASK)) {
                    if (v.grabbed) v.input("motion",e.motion.x,e.motion.y);
                    else redraw=v.move("motion",pos(e.motion.x));
                } else if (e.type==SDL_EVENT_MOUSE_WHEEL && !v.input("wheel",e.wheel.mouse_x,e.wheel.mouse_y)) {
                    redraw=v.move("wheel",uint32(std::lround(std::abs(e.wheel.y)*1000)),e.wheel.y<0);
                } else if (e.type==SDL_EVENT_KEY_DOWN && !v.input(SDL_GetKeyName(e.key.key)) && e.key.key==SDLK_R) {
                    redraw=v.move("reset");
                }
                if (redraw) dirty|=1u<<i;
            }
            pending=SDL_PollEvent(&e);
        }
        if (s.refresh()) dirty=3;
        for (unsigned i=0;i<2;++i)
            if (views[i] && (dirty&(1u<<i)) && !(SDL_GetWindowFlags(windows[i].handle)&SDL_WINDOW_MINIMIZED))
                views[i]->drawFrame();
        dirty=0;
    }
}
}

int main(int argc,char** argv) {
    bool test=argc==6 && !strcmp(argv[5],"--check");
    bool attached=argc==6 && !strcmp(argv[5],"--ui");
    if (argc!=5 && !test && !attached) return 1;
    if (!SDL_Init(SDL_INIT_VIDEO)) return 1;
    Window windows[2];
    Device* device=nullptr;
    int status=0;
    try {
        for (unsigned i=0;i<2;++i) {
            auto& w=windows[i];
            w.handle=SDL_CreateWindow("Petafab",720,720,
                SDL_WINDOW_VULKAN|SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY);
            check(w.handle && init_linux_window(w.native,w.handle),SDL_GetError());
        }
        device=create_device({.window=&windows[0].native,.swapchain_format=format,.vsync=false}).device;
        check(device,"native device");
        Loopback ui;
        if (attached) ui.open();
        Scene s(device);
        s.open({{argv[1],argv[2]},{argv[3],argv[4]}},ui);
        if (attached) fprintf(stderr,"Shrine UI  http://127.0.0.1:%u/%s/\n",ui.port,ui.token.c_str());
        play(s,windows,test);
    } catch (const std::exception& err) {
        SDL_Log("%s",err.what());
        status=1;
    }
    if (device) destroy_device(device);
    for (auto& w:windows) if (w.handle) SDL_DestroyWindow(w.handle);
    SDL_Quit();
    return status;
}
