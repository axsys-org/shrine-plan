#include "renderer.hpp"
#include "finish.hpp"
#include <SDL3/SDL.h>
#include "sdl3_linux.hpp"
#include <cmath>

struct Live : Renderer {
    using Renderer::Renderer;
    uint32x2 extent{512,512};

    void present(const Packets& packets,bool hover) {
        // The previous frame is complete before reusing roots or a letter run.
        reset_command_pool(pool);
        auto cmd=begin_commands(pool);
        auto frame=acquire_swapchain(cmd,get_swapchain(device));
        if (!frame.render_view) { end_commands(cmd); return; }
        auto size=frame.extent;
        if (extent.x!=size.x || extent.y!=size.y) {
            depth.destroy();
            image(depth,{.extent={size.x,size.y,1},.format=Format::d32_float,.usage=TextureUsage::depth_stencil_attachment});
            depth.color=create_render_view(depth.texture);
            check(depth.color,"window depth");
            initialize_texture(cmd,depth.texture);
            extent=size;
        }
        barrier(cmd,Stage::depth_stencil_tests,Access::depth_stencil_write,Stage::depth_stencil_tests,Access::depth_stencil_write);
        set_texture_descriptor_heap(cmd,texture.sampled);
        set_sampler_descriptor_heap(cmd,sampler);
        begin_render_pass(cmd,{
            .colors={{.render_view=frame.render_view,.load=LoadOp::clear,.clear={.045,.052,.08,1}}},
            .depth={.render_view=depth.color,.load=LoadOp::clear,.store=StoreOp::discard}});
        set_depth_stencil(cmd,{.depth_test=true,.depth_write=true});
        bind_pso(cmd,pso);
        float side=.5f*std::min(size.x,size.y);
        for (unsigned i=0;i<4;i++) {
            auto& t=tiles[i];
            check(packets[i].size()==4,"Finish ABI");
            t.params=&blocks.use(packets[i]);
            t.args.finish=t.params->buffer.range.gpu;
            if (!i && !visible) continue;
            t.args.hover=i==1 && hover;
            upload(t.root,&t.args,sizeof(Root));
            float x=(size.x*.5f-side)+(i%2)*side,y=(size.y*.5f-side)+(i/2)*side;
            set_viewport(cmd,{.x=x,.y=y,.width=side,.height=side});
            draw(cmd,t.root.buffer.range.gpu,t.args.kind==0?vertices:6,1);
        }
        end_render_pass(cmd);
        auto last=cache.submit_one(cmd,{&depth,&texture,&curves,&triangles},{},true);
        for (auto& t:tiles) t.params->last=t.root.last=t.letters.last=last;
        blocks.sweep();
        cache.wait(last);
        cache.collect();
    }
};

static void play(Device* d,SDL_Window* w,LinuxWindow& native,char** paths) {
    Service service;
    auto packets=service.read();
    Live view(d);
    view.setup(paths[1],paths[2],paths[3],Format::bgra8_unorm);
    LiveShader finish;
    open_finish(finish,service,view,Format::bgra8_unorm);
    check(text(goo_runtime_eval(service.app.get(),nullptr))=="ready","Eden startup");
    auto& moving=view.moving;
    auto& button=view.tiles[1].args;
    auto& ink=view.tiles[2].args;
    bool locked=false,hover=false,dirty=true;
    int drag=-1,anchor=0,rough=320,metal=1000;
    float origin=0;
    auto last=SDL_GetTicksNS();
    auto title=[&]{
        auto label="Petafab   /   Brushed steel    ·    Roughness "+std::to_string(rough/10)+
            "%    ·    Metallic "+std::to_string(metal/10)+"%    ·    Rabbit "+(locked?"locked":"linked");
        SDL_SetWindowTitle(w,label.c_str());
    };
    auto lock=[&]{
        locked=!locked;
        packets=service.read(locked?"override":"inherit",locked?rough:0);
        title();
        dirty=true;
    };
    auto edit=[&](bool metallic,int n){
        int& cur=metallic?metal:rough;
        n=std::clamp(n,0,1000);
        if (cur==n) return;
        cur=n;
        packets=service.read(metallic?"metallic":"roughness",n);
        title();
        dirty=true;
    };
    auto select=[&](int pos) {
        if (ink.first==unsigned(std::min(anchor,pos)) && ink.end==unsigned(std::max(anchor,pos))) return;
        auto packet=goo_at(view.layout("select",anchor,pos),2);
        ink.first=goo_at(packet,8);
        ink.end=goo_at(packet,9);
        dirty=true;
    };
    auto toggle=[&] {
        view.project("activate");
        last=SDL_GetTicksNS();
        dirty=true;
    };
    title();
    for (;;) {
        SDL_Event e;
        if (!dirty && !moving) {
            if (!SDL_WaitEventTimeout(&e,50)) e.type=SDL_EVENT_FIRST;
        } else if (!SDL_PollEvent(&e)) e.type=SDL_EVENT_FIRST;
        do {
            if (e.type==SDL_EVENT_QUIT || e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED) return;
            if (e.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED)
                native.extent={unsigned(e.window.data1),unsigned(e.window.data2)};
            if (e.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || e.type==SDL_EVENT_WINDOW_EXPOSED) dirty=true;
            if (e.type==SDL_EVENT_WINDOW_FOCUS_LOST || (e.type==SDL_EVENT_KEY_UP && e.key.key==SDLK_P)) {
                if (e.type==SDL_EVENT_WINDOW_FOCUS_LOST) drag=-1;
                view.layout("preview",0);
                dirty=true;
            }
            if (e.type==SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                if (e.key.key==SDLK_ESCAPE) return;
                if (e.key.key==SDLK_SPACE) toggle();
                if (e.key.key==SDLK_O) lock();
                if (e.key.key==SDLK_G) { view.layout("geometry"); dirty=true; }
                if (e.key.key==SDLK_V) { view.layout("pass"); dirty=true; }
                if (e.key.key==SDLK_N) { view.layout("normals"); dirty=true; }
                if (e.key.key==SDLK_P) { view.layout("preview",1); dirty=true; }
                if (e.key.key==SDLK_R) {
                    if (locked) lock();
                    view.project("reset"); anchor=0; drag=-1;
                    edit(false,320); edit(true,1000); dirty=true;
                }
            }
            if (e.type==SDL_EVENT_MOUSE_WHEEL) {
                bool shift=SDL_GetModState()&SDL_KMOD_SHIFT;
                edit(shift,(shift?metal:rough)+int(std::round(30*e.wheel.y)));
            }
            bool down=e.type==SDL_EVENT_MOUSE_BUTTON_DOWN,up=e.type==SDL_EVENT_MOUSE_BUTTON_UP;
            if (!down && !up && e.type!=SDL_EVENT_MOUSE_MOTION) continue;
            int width,height;
            SDL_GetWindowSize(w,&width,&height);
            float side=std::min(width,height)*.5f;
            if (!side) continue;
            float x=((down||up?e.button.x:e.motion.x)-width*.5f)*512/side;
            float y=((down||up?e.button.y:e.motion.y)-height*.5f)*512/side;
            bool over=std::abs(x-256)<button.width*.5f && std::abs(y+256)<button.height*.5f;
            if (hover!=over) { hover=over; dirty=true; }
            auto& stops=view.tiles[2].stops;
            auto nearest=[&]{
                return int(std::min_element(stops.begin(),stops.end(),[&](float a,float b){
                    return std::abs(a-x-512)<std::abs(b-x-512);
                })-stops.begin());
            };
            if (down && e.button.button==SDL_BUTTON_RIGHT && x<0 && y<0) lock();
            if ((down||up) && e.button.button!=SDL_BUTTON_LEFT) continue;
            if (down && std::abs(x)<=512 && std::abs(y)<=512) {
                origin=x;
                if (x<0 && y<0) { drag=0; view.layout("anchor"); }
                else if (over) drag=1;
                else if (x<0 && y>0) { drag=2; anchor=nearest(); }
                else if (x>0 && y>0) drag=(SDL_GetModState()&SDL_KMOD_SHIFT)?4:3;
            }
            if (drag==0) { view.layout("orbit",int(std::abs(x-origin)),x<origin); dirty=true; }
            if (drag==2) select(nearest());
            if (drag>=3) edit(drag==4,int((x-47)*1000/418));
            if (up) {
                if (drag==1 && hover) toggle();
                drag=-1;
            }
        } while (SDL_PollEvent(&e));
        if(finish.poll(view.pso,{})) dirty=true;
        if(service.changed()) { packets=service.read(); dirty=true; }
        auto now=SDL_GetTicksNS();
        if (moving) view.layout("tick",(now-last)/1000);
        last=now;
        if ((dirty || moving) && native.extent.x && native.extent.y && !(SDL_GetWindowFlags(w)&SDL_WINDOW_MINIMIZED))
            view.present(packets,hover);
        else if (moving) SDL_Delay(16);
        dirty=false;
    }
}

int main(int argc,char** argv) {
    if (argc!=4 || !SDL_Init(SDL_INIT_VIDEO)) return 2;
    auto w=SDL_CreateWindow("Petafab / Brushed steel",920,920,SDL_WINDOW_VULKAN|SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY);
    Device* d=nullptr;
    LinuxWindow native{};
    int rc=0;
    try {

        check(w && init_linux_window(native,w),SDL_GetError());
        d=create_device({.window=&native,.swapchain_format=Format::bgra8_unorm,.vsync=true}).device;
        check(d,"device");
        play(d,w,native,argv);
        wait_idle(d);
    } catch (const std::exception& e) { SDL_Log("%s",e.what()); rc=1; }
    if(d) destroy_device(d);
    if(w) SDL_DestroyWindow(w);
    SDL_Quit();
    return rc;
}
