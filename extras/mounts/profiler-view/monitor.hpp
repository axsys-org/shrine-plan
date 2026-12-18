#pragma once
#include "atlas_shared.h"
#include "shrine/outline.h"
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include FT_MULTIPLE_MASTERS_H
#include <string>
#include <charconv>

namespace inspector {
#include "shrine/curves.hpp"

struct Window {
    Device *device;
    Recorder &rec;
    std::unique_ptr<SDL_Window,decltype(&SDL_DestroyWindow)> window{nullptr, SDL_DestroyWindow};
    WaylandLayer layer;
    LinuxWindow native{};
    Swapchain *chain = nullptr;
    GpuHeap storage{};
    PSO *pso = nullptr;
    SamplerDescriptorHeap *samplers = nullptr;
    TextureDescriptorHeap *textures = nullptr;
    FT_Library library = nullptr;
    FT_Face regular{}, medium{}, mono{};
    PathStore paths;
    FontPaths fonts;
    TimelinePoint last{};
    static constexpr unsigned capacity = 4096;
    struct Frame {
        CommandPool *pool{};
        GpuCpuRange<Quad> quads{};
        GpuCpuRange<AtlasRoot> root{};
        uint64 stamps[2]{};
    } frames[2]{};
    int w = 0, h = 0;
    uint64_t deadline = 0;

    Window(Device *d, Recorder &r) : device(d), rec(r) {}
    bool open(PinSession *editor) {
        if (!rec.open(editor)) return false;
        window.reset(SDL_CreateWindow("Shrine Profiler | Native", 960, 720,
                                      SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY));
        if (!window || !init_linux_window(native,window.get()) || !layer.open(native)) return false;
        chain = create_swapchain(device,native);
        if (!chain || FT_Init_FreeType(&library) ||
            FT_New_Face(library, PROFILER_FONTS "Inter.ttf",0,&regular) ||
            FT_New_Face(library, PROFILER_FONTS "Inter.ttf",0,&medium) ||
            FT_New_Face(library, PROFILER_FONTS "RobotoMono.ttf",0,&mono)) return false;
        FT_Fixed weight = 500 << 16;
        FT_Set_Var_Design_Coordinates(medium,1,&weight);
        const auto vs = read_shader(SHADERS "profiler.vert"), fs = read_shader(SHADERS "profiler.frag");
        const BlendComponentState blend{.source=BlendFactor::one,.destination=BlendFactor::one_minus_source_alpha};
        if (vs.size && fs.size) pso = create_graphics_pso(device, {
            .vertex={.code={vs.data,vs.size}, .entry_point="vertexMain"},
            .fragment={.code={fs.data,fs.size}, .entry_point="fragmentMain"},
            .color_targets={{.format=Format::bgra8_srgb,.blend={.enabled=true,.color=blend,.alpha=blend}}}});
        free(vs.data); free(fs.data);
        samplers = create_sampler_descriptor_heap(device,2);
        textures = create_texture_descriptor_heap(device,1);
        storage = create_gpu_heap(device,PathStore::storage + sizeof(Quad)*capacity*2 + 4096);
        last.semaphore = create_timeline_semaphore(device);
        if (!pso || !storage.owner || !last.semaphore || !samplers || !textures) return false;
        BumpAllocator alloc(storage.range,get_device_caps(device).root_alignment);
        paths.init(alloc, true);
        for (auto &frame:frames) {
            frame.pool = create_command_pool(device);
            frame.quads = alloc.allocate<Quad>(capacity);
            frame.root = alloc.allocate_root<AtlasRoot>();
            if (!frame.pool || !frame.root.cpu || !frame.quads.cpu) return false;
        }
        fprintf(stderr,"Shrine native profiler | shared device=%s | Enki sessions=2 swapchains=2\n",
                get_device_caps(device).device_name);
        return resize();
    }

    bool resize() {
        int x,y;
        if (!SDL_GetWindowSize(window.get(),&w,&h) || !SDL_GetWindowSizeInPixels(window.get(),&x,&y)) return false;
        native.extent = {unsigned(x),unsigned(y)};
        deadline=0;
        rec.dirty=true;
        return layer.resize(w,h,native.extent);
    }

    static std::string str(Value atom) {
        std::string s(goo_text(atom,nullptr),'\0');
        goo_text(atom,s.data());
        return s;
    }
    static float channel(unsigned v) {
        const float c = (v&255)/255.f;
        return c<=.04045f ? c/12.92f : powf((c+.055f)/1.055f,2.4f);
    }

    // Foil supplies baseline and pen positions in logical thousandths.
    // The existing Slug path store retains each outline at every DPI.
    unsigned paint(Quad *out, Value items) {
        unsigned count=0;
        for (unsigned i=0; i<goo_count(items); ++i) {
            const Value p = goo_at(items,i);
            const auto ink = str(goo_at(p,4));
            unsigned color = 0;
            if (ink.size()!=7 || std::from_chars(ink.data()+1,ink.data()+7,color,16).ec!=std::errc{}) return 0;
            const float4 fill{channel(color>>16),channel(color>>8),channel(color),1};
            const float x = goo_at(p,0), y = goo_at(p,1), em = goo_at(p,7);
            if (count==capacity) return 0;
            if (!em) {
                out[count++] = {.bounds={x,y,x+goo_at(p,2),y+goo_at(p,3)},.uv={},.fill=fill,.stroke={},.radius=0,.border=0,.page=0,.textured=0};
                continue;
            }
            const auto label = str(goo_at(p,5)), face = str(goo_at(p,6));
            auto font = face=="Mono" ? mono : face=="Medium" ? medium : regular;
            const Value stops=goo_at(p,8);
            if (goo_count(stops)!=label.size()+1) return 0;
            for (size_t j=0; j<label.size();) {
                const float ox = x + goo_at(stops,j)*.001f;
                unsigned cp = static_cast<unsigned char>(label[j++]);
                if (cp>=192) {
                    unsigned n = cp<224 ? 1 : cp<240 ? 2 : 3;
                    cp &= 63u>>n;
                    while (n-- && j<label.size()) cp = (cp<<6) | (label[j++]&63);
                }
                const auto *glyph = fonts.get(paths,font,FT_Get_Char_Index(font,cp));
                if (!glyph || count==capacity) return 0;
                const auto b=glyph->bounds;
                if (b.x>=b.z || b.y>=b.w) continue;
                const float pad = float(w)/native.extent.x;
                const float l=ox+b.x*em-pad, r=ox+b.z*em+pad, t=y-b.w*em-pad, bottom=y-b.y*em+pad;
                const float sx=pathBands/(b.z-b.x), sy=pathBands/(b.w-b.y);
                out[count++] = {.bounds={l,t,r,bottom},.uv={(l-ox)/em,(y-t)/em,(r-ox)/em,(y-bottom)/em},
                    .fill=fill,.stroke={sx,sy,-b.x*sx,-b.y*sy},.radius=em,.border=0,.page=glyph->first,.textured=atlasPath};
            }
        }
        return count;
    }

    bool drawable() const {
        return rec.enabled && rec.dirty && w>0 && h>0 && native.extent.x && native.extent.y &&
               !(SDL_GetWindowFlags(window.get()) & SDL_WINDOW_MINIMIZED);
    }
    int timeout() const {
        const uint64_t now=now_ns();
        return deadline<=now ? 0 : int((deadline-now+999999)/1000000);
    }
    bool draw(const char *op="draw", const char *key="", unsigned x=0, unsigned y=0) {
        const uint64_t start=now_ns();
        const Value reply=rec.call(op,key,x,y,w,h);
        if (!reply) return false;
        const Value items=goo_at(reply,0);
        if (!items) return true;
        const uint64_t prepared=now_ns();
        rec.dirty=true;
        auto &frame=frames[last.value%2];
        if (last.value>=2) {
            wait_timeline({last.semaphore,last.value-1});
            if (trace) {
                read_timestamps(frame.pool);
                fprintf(stderr,"monitor_gpu frame=%llu ns=%.0f\n",(unsigned long long)last.value-1,
                    double(frame.stamps[1]-frame.stamps[0])*get_device_caps(device).timestamp_period_ns);
            }
        }
        const uint64_t ready=now_ns();
        unsigned count=paint(frame.quads.cpu,items);
        if (!count) { fprintf(stderr,"Invalid profiler paint list\n"); return false; }
        const uint64_t encoded=now_ns();
        reset_command_pool(frame.pool);
        auto *cmd=begin_commands(frame.pool);
        const auto target=acquire_swapchain(cmd,chain);
        if (!target.render_view) { deadline=now_ns()+4000000; return true; }
        auto& root = *frame.root.cpu;
        root = {};
        root.quads = frame.quads.gpu;
        root.to_clip = {2.f/w,2.f/h};
        root.paths = paths.bands.gpu;
        if (trace) write_timestamp(cmd, &frame.stamps[0]);
        set_sampler_descriptor_heap(cmd,samplers);
        set_texture_descriptor_heap(cmd,textures);
        begin_render_pass(cmd,{.colors={{.render_view=target.render_view,.load=LoadOp::clear,.clear={1,1,1,1}}}});
        bind_pso(cmd,pso);
        gpu::draw(cmd,frame.root.gpu,6,count);
        end_render_pass(cmd);
        if (trace) write_timestamp(cmd, &frame.stamps[1]);
        end_commands(cmd);
        ++last.value;
        submit_and_present(device,{.commands={cmd},.completion=last});
        rec.dirty=false;
        deadline=start+16666667;
        if (trace) fprintf(stderr,"monitor frame=%lu sequence=%lu visible=%lu count=%lu paused=%lu quads=%u foil=%lu paint=%lu submit=%lu total=%lu\n",
            uint64_t(last.value),rec.sequence,goo_at(reply,2),goo_at(reply,3),goo_at(reply,4),count,
            prepared-start,encoded-ready,now_ns()-encoded,now_ns()-start);
        return true;
    }

    bool input(const SDL_Event &e) {
        switch (e.type) {
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
            rec.enabled=false;
            SDL_HideWindow(window.get());
            return true;
        case SDL_EVENT_WINDOW_EXPOSED:
        case SDL_EVENT_WINDOW_RESTORED:
        case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
        case SDL_EVENT_WINDOW_RESIZED:
            return resize();
        case SDL_EVENT_MOUSE_BUTTON_DOWN:
        case SDL_EVENT_MOUSE_BUTTON_UP:
            if (e.button.button==SDL_BUTTON_LEFT)
                return draw(e.button.down?"down":"up","",unsigned(fmaxf(e.button.x,0)),unsigned(fmaxf(e.button.y,0)));
            break;
        case SDL_EVENT_WINDOW_FOCUS_LOST:
            return draw("cancel");
        case SDL_EVENT_KEY_DOWN:
            switch (e.key.key) {
            case SDLK_SPACE: return draw("key","Space");
            case SDLK_LEFT: return draw("key","ArrowLeft");
            case SDLK_RIGHT: return draw("key","ArrowRight");
            case SDLK_UP: return draw("key","ArrowUp");
            case SDLK_DOWN: return draw("key","ArrowDown");
            case SDLK_HOME: return draw("key","Home");
            case SDLK_END: return draw("key","End");
            case SDLK_ESCAPE: return draw("key","Escape");
            case SDLK_PAGEDOWN: return draw("key","PageDown");
            case SDLK_PAGEUP: return draw("key","PageUp");
            }
        }
        return true;
    }

    ~Window() {
        rec.enabled=false;
        wait_idle(device);
        for (auto &frame:frames) if (frame.pool) destroy_command_pool(frame.pool);
        if (last.semaphore) destroy_timeline_semaphore(last.semaphore);
        if (pso) destroy_pso(pso);
        if (textures) destroy_texture_descriptor_heap(textures);
        if (samplers) destroy_sampler_descriptor_heap(samplers);
        if (storage.owner) destroy_gpu_heap(storage);
        if (chain) destroy_swapchain(chain);
        if (library) FT_Done_FreeType(library);
    }
};
}
