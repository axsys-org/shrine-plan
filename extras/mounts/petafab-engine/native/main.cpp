#include "paint.hpp"
#include "window.hpp"
#include <iostream>

using namespace gpu;
using goo_plan::require;

static std::vector<byte> shader(const char* file) {
    std::ifstream stream(std::filesystem::canonical("/proc/self/exe").parent_path()/file,std::ios::binary);
    require(stream.good(),std::string("Missing shader ")+file);
    return {std::istreambuf_iterator<char>(stream),{}};
}

struct Renderer {
    LinuxWindow surface{};
    Device* device{};
    PSO* pso{};
    TimelinePoint done{};
    GpuHeap outlines{};
    Paint paint;
    struct Frame {
        CommandPool* pool{};
        GpuHeap heap{};
    } frames[2];

    void open(Window& w,const char* site) {
        surface={w.display,w.surface,0,{uint32(w.width),uint32(w.height)}};
        constexpr auto format=Format::bgra8_unorm;
        set_error_callback([](const char* message,bool) noexcept { std::cerr<<"Petafab GPU: "<<message<<"\n"; });
        device=create_device({.window=&surface,.swapchain_format=format}).device;
        require(device,"NoGraphicsAPI could not open a Vulkan Wayland device");
        auto vs=shader("vertex.shader"), fs=shader("fragment.shader");
        constexpr BlendComponentState over{BlendFactor::one,BlendFactor::one_minus_source_alpha};
        pso=create_graphics_pso(device,{
            .vertex={{vs.data(),vs.size()},"vertexMain"},
            .fragment={{fs.data(),fs.size()},"fragmentMain"},
            .color_targets={ {format,{true,over,over}} }});
        require(pso,"Cannot create atlas pipeline");
        done.semaphore=create_timeline_semaphore(device);
        require(done.semaphore,"Timeline unavailable");
        for (auto& f : frames) {
            f.pool=create_command_pool(device);
            require(f.pool,"Command pool allocation failed");
        }
        outlines=create_gpu_heap(device,PathStore::storage);
        require(outlines.owner,"Slug storage unavailable");
        paint.open(outlines,site);
    }

    bool present(const FoilStage& s) {
        surface.extent={uint32(s.width),uint32(s.height)};
        paint.prepare(s,[&] {
            // The bank is append-only until full. Never reuse offsets still
            // referenced by either of the two in-flight frames.
            if (done.value) wait_timeline(done);
        });
        auto& f=frames[done.value%2];
        if (done.value>=2) wait_timeline({done.semaphore,done.value-1});
        size_t needed=512+paint.quads.size()*sizeof(Quad);
        if (f.heap.range.size<needed) {
            if (f.heap.owner) destroy_gpu_heap(f.heap);
            f.heap=create_gpu_heap(device,needed*2);
            require(f.heap.owner,"Frame storage unavailable");
        }
        BumpAllocator memory(f.heap.range);
        auto root=memory.allocate_root<AtlasRoot>();
        auto quads=memory.allocate<Quad>(std::max<size_t>(1,paint.quads.size()));
        require(root.cpu && quads.cpu,"Frame did not fit");
        std::copy(paint.quads.begin(),paint.quads.end(),quads.cpu);
        *root.cpu={.quads=quads.gpu,.to_clip={2.f/s.width,2.f/s.height},.reserved={},
                   .paths=paint.store.bands.gpu,.placements=nullptr,.translation={}};
        reset_command_pool(f.pool);
        auto* cmd=begin_commands(f.pool);
        auto frame=acquire(cmd);
        if (!frame.render_view) { end_commands(cmd); return false; }
        begin_render_pass(cmd,{.colors={{.render_view=frame.render_view,.load=LoadOp::clear}}});
        bind_pso(cmd,pso);
        if (!paint.quads.empty()) draw(cmd,root.gpu,6,paint.quads.size());
        end_render_pass(cmd);
        end_commands(cmd);
        ++done.value;
        submit_and_present(device,{.commands={cmd},.completion=done});
        return true;
    }

    ~Renderer() {
        if (!device) return;
        wait_idle(device);
        for (auto& f : frames) {
            if (f.pool) destroy_command_pool(f.pool);
            if (f.heap.owner) destroy_gpu_heap(f.heap);
        }
        if (outlines.owner) destroy_gpu_heap(outlines);
        if (done.semaphore) destroy_timeline_semaphore(done.semaphore);
        if (pso) destroy_pso(pso);
        destroy_device(device);
    }
};

int main(int argc,char** argv) try {
    require(argc==2,"usage: petafab SITE_DIRECTORY");
    FoilStage stage;
    stage.open(argv[1],"/io/render/vulkan|/io/text/outlines/bundle|/io/cursor/system|"
                       "/io/input/pointer/single|/io/input/pointer/multi");
    Window window;
    window.multiplePointers=stage.uses("/io/input/pointer/multi");
    window.open(stage.manifest.value("title","Petafab").c_str());
    Renderer renderer;
    renderer.open(window,argv[1]);
    window.event=[&](std::string op,int x,int y,std::string key) {
        auto attrs=window.flags(op,key);
        if (op!="key" && op!="keyup" && op!="wheel") key.clear();
        if (stage.send(op,x,y,key,attrs)) window.dirty=true;
        window.cursor(stage.state.value("cursor","default"));
    };
    window.event("resize",window.width,window.height,"");
    while (!window.closed) {
        if (window.dirty && renderer.present(stage)) {
            window.dirty=false;
            if (renderer.done.value==1) std::cout<<"ready: "<<get_device_caps(renderer.device).device_name<<std::endl;
        }
        window.poll(window.dirty ? 16 : -1);
    }
    return 0;
} catch (const std::exception& e) {
    std::cerr<<"petafab: "<<e.what()<<'\n';
    return 1;
}
