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
    bool drag=false;
    float origin=0;
};

static bool surface_button(Compositor& paint,Target& target,unsigned view,SDL_Window* window,
                           const SDL_MouseButtonEvent& event) {
    // Convert SDL window coordinates to pixels of the last rendered surface.
    int width=0,height=0;
    SDL_GetWindowSize(window,&width,&height);
    auto pixel=[](float value,int span,unsigned extent) {
        return value>=0 && value<span ? unsigned(value*extent/span) : extent;
    };
    return paint.input(target,view,event.down?"down":"up",
                       pixel(event.x,width,target.extent.x),pixel(event.y,height,target.extent.y));
}

static void play(Device* device,Window (&windows)[2],bool eden,bool compose,bool mesh) {
    Residency cache(device);
    std::unique_ptr<Target> targets[2];
    std::unique_ptr<Target> sources[2];
    std::unique_ptr<Compositor> paint;
    if (compose) paint=std::make_unique<Compositor>(cache,Format::bgra8_unorm);
    auto app=open_runtime();
    Scheduled simulation(app.get(),"simulation",240,mesh);
    LiveShader draw,shader,composite;
    Kernel cameras(camera::bundle,sizeof(camera::bundle),camera::hash);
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
        attach(draw,device,app.get(),mesh?"program.mesh":"program.vertex",compose?Format::rgba8_unorm:Format::bgra8_unorm);
        attach(shader,device,app.get(),"program.compute",Format::undefined,&draw);
        if (compose) attach(composite,device,app.get(),"composite.vertex",Format::bgra8_unorm);
        goo_runtime_observe(app.get(),&probe,DeviceProbe::sample,nullptr);
        check(text(goo_runtime_eval(app.get(),nullptr))=="ready","Build with GOO_EDEN=1");
    }
    auto cameraStep=[&](unsigned id,const char* cmd,unsigned a=0,unsigned b=0) {
        return cameras.step(id,cmd,a,b,id?1350000:0,0);
    };
    for (unsigned i=0;i<2;i++) {
        targets[i]=std::make_unique<Target>(cache,i?create_swapchain(device,windows[i].native):get_swapchain(device));
        cameraStep(i,"anchor");
    }
    unsigned dirty=3;
    const bool trace=SDL_getenv("PETAFAB_SHADER_TRACE")!=nullptr;
    bool done=false;
    while (!done && (windows[0].handle || windows[1].handle)) {
        if (eden) goo_runtime_poll(app.get());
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
            } else if ((e.type==SDL_EVENT_MOUSE_BUTTON_DOWN || e.type==SDL_EVENT_MOUSE_BUTTON_UP) &&
                       e.button.button==SDL_BUTTON_LEFT) {
                w.drag=false;
                if (paint && surface_button(*paint,*targets[i],i,w.handle,e.button)) {
                    dirty|=1u<<i;
                } else if (e.button.down) {
                    w.drag=true;
                    w.origin=e.button.x;
                    cameraStep(i,"anchor");
                }
            } else if (e.type==SDL_EVENT_WINDOW_FOCUS_LOST) {
                if (paint && paint->input(*targets[i],i,"cancel"))
                    dirty|=1u<<i;
                w.drag=false;
            } else if (e.type==SDL_EVENT_MOUSE_MOTION && w.drag) {
                float dx=e.motion.x-w.origin;
                cameraStep(i,"orbit",unsigned(std::abs(dx)),dx<0);
                dirty|=1u<<i;
            } else if (e.type==SDL_EVENT_MOUSE_WHEEL) {
                targets[i]->zoom=std::clamp(targets[i]->zoom*std::exp(e.wheel.y*.11f),.25f,5.f);
                dirty|=1u<<i;
            } else if (e.type==SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                if (SDL_getenv("PETAFAB_VIEW_TRACE")) SDL_Log("key %u scan %u",unsigned(e.key.key),unsigned(e.key.scancode));
                if (e.key.key==SDLK_SPACE) {
                    const auto before=clock.read();
                    auto result=clock.control(before.running ? "pause" : "resume",before);
                    if (SDL_getenv("PETAFAB_VIEW_TRACE")) SDL_Log("clock status %u",unsigned(result.status));
                }
                if (e.key.key==SDLK_R) {
                    goo_release(cameras.plan.get(),i);
                    targets[i]->zoom=1;
                    w.drag=false;
                    dirty|=1u<<i;
                }
            } else if (e.type==SDL_EVENT_WINDOW_EXPOSED) dirty|=1u<<i;
        }
        if (done || (!windows[0].handle && !windows[1].handle)) break;
        if (shader.host && simulation.gpu) {
            if (simulation.update(shader)) dirty=3;
            if (simulation.gpu->update_draw(draw)) dirty=3;
            if (paint && paint->update(composite)) dirty=3;
        }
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
            auto v=cameraStep(i,"read");
            if (paint) {
                auto side=std::min(w.native.extent.x,w.native.extent.y);
                if (!side) continue;
                auto& src=sources[i];
                if (!src || src->side!=side) src=std::make_unique<Target>(cache,side);
                src->zoom=targets[i]->zoom;
                simulation.draw(*src,v);
                paint->draw(*simulation.gpu,*src,*targets[i],i);
            } else simulation.draw(*targets[i],v);
            if (serial==1 || w.drag) {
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
        for (unsigned i=0;i<2;i++) {
            auto& w=windows[i];
            w.handle=SDL_CreateWindow(i?"Petafab  /  Orbit B":"Petafab  /  Orbit A",800,800,
                SDL_WINDOW_VULKAN|SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY);
            check(w.handle && init_linux_window(w.native,w.handle),SDL_GetError());
        }
        device=create_device({.window=&windows[0].native,.swapchain_format=Format::bgra8_unorm,.vsync=false}).device;
        check(device,"native device");
        bool eden=false,compose=false,mesh=false;
        for (int i=1;i<argc;++i) {
            if (!std::strcmp(argv[i],"--eden")) eden=true;
            else if (!std::strcmp(argv[i],"--compose")) compose=true;
            else if (!std::strcmp(argv[i],"--mesh")) mesh=true;
            else throw std::runtime_error("usage: scene-live [--eden] [--compose] [--mesh]");
        }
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
