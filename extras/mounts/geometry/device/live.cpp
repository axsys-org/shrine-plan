#include "scheduled.hpp"
#include "composite.hpp"
#include "reload.hpp"
#include <SDL3/SDL.h>
#include "sdl3_linux.hpp"
#include <algorithm>
#include <cmath>

struct Window {
    SDL_Window* handle{};
    LinuxWindow native{};
};

static bool surface_pointer(Compositor& paint,Target& target,unsigned view,SDL_Window* window,
                           const char* action,float x,float y) {
    // Convert SDL window coordinates to pixels of the last rendered surface.
    int width=0,height=0;
    SDL_GetWindowSize(window,&width,&height);
    auto pixel=[](float value,int span,unsigned extent) {
        return value<0 ? 0 : value<span ? unsigned(value*extent/span) : extent;
    };
    return paint.input(target,view,action,
                       pixel(x,width,target.extent.x),pixel(y,height,target.extent.y));
}

static void play(Device* device,Window (&windows)[2],bool eden,bool compose,bool mesh) {
    Residency cache(device);
    std::unique_ptr<Target> targets[2];
    std::unique_ptr<Target> sources[2];
    auto app=open_runtime();
    Scheduled simulation(app.get(),"simulation",240,mesh);
    std::unique_ptr<Compositor> paint;
#ifdef SCENE_PROVIDERS
    if (compose) paint=std::make_unique<Compositor>(cache,Format::bgra8_unorm,simulation.providers);
#else
    if (compose) paint=std::make_unique<Compositor>(cache,Format::bgra8_unorm);
#endif
    LiveShader draw,shader,composite;
    Kernel cameras(camera::bundle,sizeof(camera::bundle),camera::hash);
    const bool controls_view=paint && Compositor::controls_view;
    auto& clock=simulation.clock;
    check(clock.control("resume",clock.read()).status==200,"clock start");
    DeviceProbe probe{cache,simulation,"simulation",[&] {
        DeviceProbe::Views result;
        for (unsigned i=0;i<2;++i) {
            if (targets[i]) { ++result.count; result.add(*targets[i]); }
            if (sources[i]) result.add(*sources[i]);
        }
        return result;
    }};
    if (eden) {
#ifndef SCENE_PROVIDERS
        attach(draw,device,app.get(),mesh?"program.mesh":"program.vertex",compose?Format::rgba8_unorm:Format::bgra8_unorm);
        attach(shader,device,app.get(),"program.compute",Format::undefined,&draw);
        if (compose) attach(composite,device,app.get(),"composite.vertex",Format::bgra8_unorm);
#endif
        goo_runtime_observe(app.get(),&probe,DeviceProbe::sample,nullptr);
        check(text(goo_runtime_eval(app.get(),nullptr))=="ready","Build with GOO_EDEN=1");
    }
    auto cameraStep=[&](unsigned id,const char* cmd,unsigned a=0,unsigned b=0) {
        auto view=cameras.step(id,cmd,a,b);
        targets[id]->zoom=float(goo_at(view,3))*1e-6f;
        return view;
    };
    for (unsigned i=0;i<2;i++) {
        targets[i]=std::make_unique<Target>(cache,i?create_swapchain(device,windows[i].native):get_swapchain(device));
        if (!controls_view) cameraStep(i,"mount",i);
    }
    // SDL positions can be negative outside a captured window.
    auto position=[](float x) { return unsigned(std::llround(double(x)*1000)+0x80000000ll); };
    unsigned dirty=3;
    const bool trace=SDL_getenv("PETAFAB_SHADER_TRACE")!=nullptr;
    bool done=false;
    while (!done && (windows[0].handle || windows[1].handle)) {
        if (eden) goo_runtime_poll(app.get());
#ifdef SCENE_PROVIDERS
        const auto revision=simulation.providers.revision;
#endif
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type==SDL_EVENT_QUIT) { done=true; break; }
            auto* handle=SDL_GetWindowFromEvent(&e);
            if (!handle) continue;
            unsigned i=handle==windows[0].handle?0:1;
            auto& w=windows[i];
            if (w.handle!=handle) continue;
            if (e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
                wait_idle(device);
                destroy_swapchain(targets[i]->chain);
                if (paint) paint->detach(i);
                targets[i].reset();
                sources[i].reset();
                SDL_DestroyWindow(w.handle);
                w.handle=nullptr;
            } else if (e.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
                w.native.extent={unsigned(e.window.data1),unsigned(e.window.data2)};
                dirty|=1u<<i;
            } else if (e.type==SDL_EVENT_WINDOW_EXPOSED) {
                dirty|=1u<<i;
            } else if ((e.type==SDL_EVENT_MOUSE_BUTTON_DOWN || e.type==SDL_EVENT_MOUSE_BUTTON_UP) &&
                       e.button.button==SDL_BUTTON_LEFT) {
                bool used=paint && surface_pointer(*paint,*targets[i],i,handle,e.button.down?"down":"up",e.button.x,e.button.y);
                if (!controls_view) cameraStep(i,e.button.down && !used?"down":"up",position(e.button.x));
                if (used) dirty|=1u<<i;
            } else if (e.type==SDL_EVENT_WINDOW_FOCUS_LOST || e.type==SDL_EVENT_WINDOW_MOUSE_LEAVE) {
                const bool cancel=e.type==SDL_EVENT_WINDOW_FOCUS_LOST;
                if (paint && paint->input(*targets[i],i,cancel?"cancel":"leave")) dirty|=1u<<i;
                if (cancel && !controls_view) cameraStep(i,"up");
            } else if (e.type==SDL_EVENT_MOUSE_MOTION) {
                if (controls_view ? surface_pointer(*paint,*targets[i],i,handle,"motion",e.motion.x,e.motion.y)
                                  : (e.motion.state & SDL_BUTTON_LMASK) && goo_at(cameraStep(i,"motion",position(e.motion.x)),4))
                    dirty|=1u<<i;
            } else if (!controls_view && e.type==SDL_EVENT_MOUSE_WHEEL) {
                cameraStep(i,"wheel",unsigned(std::lround(std::abs(e.wheel.y)*1000)),e.wheel.y<0);
                dirty|=1u<<i;
            } else if (e.type==SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                if (SDL_getenv("PETAFAB_VIEW_TRACE")) SDL_Log("key %u scan %u",unsigned(e.key.key),unsigned(e.key.scancode));
                if (controls_view && e.key.key!=SDLK_P) {
                    if (paint->input(*targets[i],i,SDL_GetKeyName(e.key.key))) dirty|=1u<<i;
                } else if (e.key.key==SDLK_SPACE || e.key.key==SDLK_P) {
                    const auto before=clock.read();
                    auto result=clock.control(before.running ? "pause" : "resume",before);
                    if (SDL_getenv("PETAFAB_VIEW_TRACE")) SDL_Log("clock status %u",unsigned(result.status));
                } else if (e.key.key==SDLK_R) {
                    cameraStep(i,"reset");
                    dirty|=1u<<i;
                }
            }
        }
        if (done || (!windows[0].handle && !windows[1].handle)) break;
        if (shader.host && simulation.gpu) {
            if (simulation.update(shader)) dirty=3;
            if (simulation.gpu->update_draw(draw)) dirty=3;
            if (paint && paint->update(composite)) dirty=3;
        }
#ifdef SCENE_PROVIDERS
        if (simulation.providers.poll() || revision!=simulation.providers.revision) dirty=3;
#endif
        if (auto tick=clock.take(std::chrono::milliseconds(dirty && simulation.gpu ? 0 : 1))) {
            simulation.submit(cache,*tick,compose?Format::rgba8_unorm:Format::bgra8_unorm);
            dirty=3;
        }
        const auto serial=simulation.last.version.revision;
        if (!dirty || !serial) continue;
        unsigned redraw=std::exchange(dirty,0u);
        for (unsigned i=0;i<2;i++) {
            auto& w=windows[i];
            if (!(redraw & (1u<<i)) || !w.handle || (SDL_GetWindowFlags(w.handle)&SDL_WINDOW_MINIMIZED)) continue;
            Value v=0;
            if (paint) {
                auto side=std::min(w.native.extent.x,w.native.extent.y);
                if (!side) continue;
                auto& src=sources[i];
                if (!src || src->side!=side) src=std::make_unique<Target>(cache,side);
                src->zoom=targets[i]->zoom;
#ifdef SCENE_PROVIDERS
                const auto& p=paint->project(*targets[i],i,w.native.extent);
                simulation.draw(*src,p.camera,p.settings);
#else
                simulation.draw(*src,v=cameraStep(i,"read"));
#endif
                paint->draw(*simulation.gpu,*src,*targets[i],i);
            } else simulation.draw(*targets[i],v=cameraStep(i,"read"));
            if (v && (serial==1 || goo_at(v,4))) {
                if (SDL_getenv("PETAFAB_VIEW_TRACE") || serial==1)
                    SDL_Log("view %u tick %llu yaw %llu",i+1,(unsigned long long)serial,(unsigned long long)goo_at(v,0));
            }
        }
        cache.collect();
        if (trace) fprintf(stderr,"Scene frame %llu %llu %u\n",(unsigned long long)serial,
                           (unsigned long long)SDL_GetTicksNS(),shader.installed);
    }
    wait_idle(device);
}

int main(int argc,char** argv) {
    if (!SDL_Init(SDL_INIT_VIDEO)) return 1;
    Window windows[2];
    Device* device=nullptr;
    int status=0;
    try {
        bool eden=false,compose=false,mesh=false;
        for (int i=1;i<argc;++i) {
            if (!std::strcmp(argv[i],"--eden")) eden=true;
            else if (!std::strcmp(argv[i],"--compose")) compose=true;
            else if (!std::strcmp(argv[i],"--mesh")) mesh=true;
            else throw std::runtime_error("usage: scene-live [--eden] [--compose] [--mesh]");
        }
        int height=800;
#ifdef SCENE_PROVIDERS
        if (compose) height=480;
#endif
        for (unsigned i=0;i<2;i++) {
            auto& w=windows[i];
            w.handle=SDL_CreateWindow(i?"Petafab  /  Orbit B":"Petafab  /  Orbit A",800,height,
                SDL_WINDOW_VULKAN|SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY);
            check(w.handle && init_linux_window(w.native,w.handle),SDL_GetError());
        }
        device=create_device({.window=&windows[0].native,.swapchain_format=Format::bgra8_unorm,.vsync=false}).device;
        check(device,"native device");
        play(device,windows,eden,compose,mesh);
    } catch (const std::exception& err) {
        SDL_Log("%s",err.what());
        status=1;
    }
    if (device) destroy_device(device);
    for (auto& w:windows) if (w.handle) SDL_DestroyWindow(w.handle);
    SDL_Quit();
    return status;
}
