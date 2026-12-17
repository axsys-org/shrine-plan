#include "renderer.hpp"
#include "reload.hpp"
#include <SDL3/SDL.h>
#include "sdl3_linux.hpp"

namespace glass_pin {
#include "studio.h"
}

namespace {
constexpr unsigned side=1024;
struct Run { void* letters; uint32 count, pad; };
struct FX {
    void *paths,*labels;
    uint32 op,side,src[4],arg[16],pad[2];
};
static_assert(sizeof(FX)==112);
struct Surface {
    std::string name;
    Target image;
    uint64 revision=0;
    Surface(Residency& cache,std::string path):name(std::move(path)),image(cache,side){}
};

// The graph and its numeric surface IDs are immutable for one pin mount.
// Each surface owns its own root. A later pass never overwrites an earlier root.
struct Studio : Renderer {
    Service service;
    Plan graph{goo_create()};
    std::vector<std::unique_ptr<Surface>> table;
    Storage descriptors,runs,display;
    std::array<Tile,12> labels{};
    PSO *scenePass=nullptr,*fxPass=nullptr,*blit=nullptr;
    LiveShader capture,effects;
    unsigned changed=0;
    Block inputs;
    bool playing=false,meshChanged=false;
    unsigned sceneDraws=0,effectDraws=0,output=0;

    explicit Studio(Device* d):Renderer(d){}
    ~Studio(){
        wait_idle(device);
        for(auto shader:{scenePass,fxPass,blit}) if(shader) destroy_pso(shader);
        for(auto& l:labels) l.letters.destroy();
        runs.destroy(); descriptors.destroy(); display.destroy();
    }
    void sync(const char* action="read",unsigned value=0){
        inputs=service.read(action,value)[0];
        inputs.insert(inputs.end(),service.effects.begin(),service.effects.end());
    }
    void init(char** args,bool window){
        setup(args[1],args[2],args[3],Format::rgba8_unorm,side);
        sync();
        check(bool(graph),"surface session");
        if(goo_kernel_open(graph.get(),glass_pin::bundle,sizeof(glass_pin::bundle),glass_pin::hash,6))
            throw std::runtime_error(goo_error(graph.get()));
        constexpr auto rgba=Format::rgba8_unorm;
        scenePass=Program::load(device,"capture.vertex",rgba);
        fxPass=Program::load(device,"fx.vertex",rgba);
        if(window) blit=Program::load(device,"fx.vertex",Format::bgra8_unorm);
        check(scenePass && fxPass && (!window || blit),"studio pipelines");
        attach(capture,device,service.app.get(),"capture.vertex",rgba);
        attach(effects,device,service.app.get(),"fx.vertex",rgba);
        input("cancel");
        if(!window) {
            readback.buffer=create_gpu_heap(device,side*side*4,MemoryType::readback);
            check(readback.buffer.owner,"studio readback");
        }
    }
    Value input(const char* cmd,uint64 x=0,unsigned y=0){
        auto& stops=labels[0].stops;
        auto near=std::min_element(stops.begin(),stops.end(),[&](float a,float b){
            return std::abs(a-float(x))<std::abs(b-float(x));});
        auto vm=graph.get();
        goo_begin(vm,0);
        goo_str(vm,cmd,strlen(cmd));
        goo_nat(vm,x); goo_nat(vm,y); goo_nat(vm,near-stops.begin());
        for(auto a:inputs) goo_nat(vm,a);
        goo_wrap(vm,0,inputs.size());
        auto result=goo_run(vm);
        if(!result) throw std::runtime_error(goo_error(vm));
        check(goo_count(result)==6,"studio frame");
        goo_commit(vm,0);
        auto names=goo_at(result,4);
        if(table.empty()) {
            auto n=goo_count(names);
            check(n && n<=64,"surface count");
            descriptors.sampled=create_texture_descriptor_heap(device,n);
            check(descriptors.sampled,"image table");
            for(unsigned i=0;i<n;i++){
                table.emplace_back(std::make_unique<Surface>(cache,text(goo_at(names,i))));
                write_texture_descriptor(descriptors.sampled,i,table.back()->image.surface.texture,TextureDescriptorType::sampled);
            }
            auto captions=goo_at(result,5);
            check(goo_count(captions)==labels.size(),"label ABI");
            Run data[12]{};
            for(unsigned i=0;i<labels.size();i++) {
                auto caption=goo_at(captions,i);
                auto word=text(goo_at(caption,0));
                check(!word.empty(),"empty label");
                typeset(labels[i],word,goo_at(caption,1),goo_at(caption,2));
                data[i]={labels[i].letters.buffer.range.gpu,uint32(word.size()),0};
            }
            upload(runs,data,sizeof(data));
            output=lookup("/interface/composite");
        }
        playing=goo_at(result,3);
        auto action=text(goo_at(result,1));
        if(!action.empty()) sync(action.c_str(),goo_at(result,2));
        return goo_at(result,0);
    }
    unsigned lookup(const std::string& name){
        for(unsigned i=0;i<table.size();i++) if(table[i]->name==name) return i;
        throw std::runtime_error("missing surface "+name);
    }
    void encode(CommandBuffer* cmd,Value call){
        auto op=goo_at(call,0),dst=goo_at(call,1),src=goo_at(call,2),params=goo_at(call,3);
        bool mesh=op==0;
        constexpr unsigned sources[]={0,1,2,2,0,3}, arguments[]={5,1,4,13,0,2};
        check(op<std::size(sources) && op!=4 && goo_count(dst)==(mesh?3:1) &&
              goo_count(src)==sources[op] && goo_count(params)==arguments[op],"pass ABI");
        FX fx{.paths=paths.bands.gpu,.labels=runs.buffer.range.gpu,.op=uint32(op),.side=side,.src={},.arg={},.pad={}};
        for(unsigned j=0;j<goo_count(src);j++){
            auto index=goo_at(src,j);
            check(table.at(index)->revision,"unpublished surface");
            fx.src[j]=index;
        }
        for(unsigned j=0;j<goo_count(params);j++) fx.arg[j]=goo_at(params,j);
        auto& root=table.at(goo_at(dst,0))->image.layout;
        ColorAttachment colors[3]{};
        for(unsigned j=0;j<goo_count(dst);j++){
            auto& out=*table.at(goo_at(dst,j));
            colors[j]={.render_view=out.image.begin(cmd).render_view,.load=LoadOp::clear,.clear={0,0,0,0}};
            ++out.revision;
        }
        set_sampler_descriptor_heap(cmd,sampler);
        if(mesh){
            auto& finish=blocks.use({fx.arg[1],fx.arg[2],fx.arg[3],fx.arg[4]});
            auto r=tiles[0].args;
            r.view[0]=fx.arg[0]; r.finish=finish.buffer.range.gpu;
            upload(root,&r,sizeof(r));
            barrier(cmd,Stage::depth_stencil_tests,Access::depth_stencil_write,Stage::depth_stencil_tests,Access::depth_stencil_write);
            set_texture_descriptor_heap(cmd,texture.sampled);
            begin_render_pass(cmd,{.colors={colors[0],colors[1],colors[2]},
                .depth={.render_view=depth.color,.load=LoadOp::clear,.store=StoreOp::discard}});
            set_depth_stencil(cmd,{.depth_test=true,.depth_write=true});
            bind_pso(cmd,scenePass);
            draw(cmd,root.buffer.range.gpu,vertices,1);
            ++sceneDraws; meshChanged=true;
        } else {
            upload(root,&fx,sizeof(fx));
            barrier(cmd,Stage::color_output,Access::color_write,Stage::fragment,Access::shader_read);
            set_texture_descriptor_heap(cmd,descriptors.sampled);
            begin_render_pass(cmd,{.colors={colors[0]}});
            set_depth_stencil(cmd,{});
            bind_pso(cmd,fxPass);
            draw(cmd,root.buffer.range.gpu,6,1);
            ++effectDraws;
        }
        end_render_pass(cmd);
    }
    bool replace(){
        // frame() completes its queue submission before returning.
        if(capture.poll(scenePass,{})) changed|=1;
        if(effects.poll(fxPass,{})) changed|=2;
        return changed!=0;
    }
    void frame(bool window=false){
        reset_command_pool(pool);
        auto cmd=begin_commands(pool);
        SwapchainFrame swap{};
        if(window){
            swap=acquire_swapchain(cmd,get_swapchain(device));
            if(!swap.render_view){end_commands(cmd);return;}
        }
        auto jobs=input("frame",std::exchange(changed,0u));
        for(unsigned i=0;i<goo_count(jobs);i++) encode(cmd,goo_at(jobs,i));
        auto& target=*table.at(output);
        check(target.revision,"missing composite");
        if(window){
            FX fx{}; fx.op=4; fx.src[0]=output;
            upload(display,&fx,sizeof(fx));
            barrier(cmd,Stage::color_output,Access::color_write,Stage::fragment,Access::shader_read);
            set_texture_descriptor_heap(cmd,descriptors.sampled);
            set_sampler_descriptor_heap(cmd,sampler);
            begin_render_pass(cmd,{.colors={{.render_view=swap.render_view,.load=LoadOp::clear}}});
            auto s=swap.extent;
            float edge=std::min(s.x,s.y);
            set_viewport(cmd,{.x=(s.x-edge)/2,.y=(s.y-edge)/2,.width=edge,.height=edge});
            set_depth_stencil(cmd,{});
            bind_pso(cmd,blit);
            draw(cmd,display.buffer.range.gpu,6,1);
            end_render_pass(cmd);
        }else{
            barrier(cmd,Stage::color_output,Access::color_write,Stage::transfer,Access::transfer_read);
            copy_texture_to_memory(cmd,target.image.surface.texture,gpu_range(readback.buffer));
            barrier(cmd,Stage::transfer,Access::transfer_write,Stage::host,Access::host_read);
        }
        auto last=cache.submit_one(cmd,{&depth,&texture,&triangles,&curves,&runs,&display,&readback}, {},window);
        for(auto& t:table) t->image.surface.last=t->image.layout.last=last;
        cache.wait(last);
        if(meshChanged) {blocks.sweep();meshChanged=false;}
        cache.collect();
    }
    void save(const char* file){
        std::ofstream stream(file,std::ios::binary);
        stream<<"P6\n1024 1024\n255\n";
        for(size_t i=0;i<side*side;i++) stream.write(reinterpret_cast<char*>(readback.buffer.range.cpu+i*4),3);
        check(bool(stream),"writing studio readback");
    }
};
void verify(Studio& s){
    s.frame();s.save("studio.ppm");
    auto rev=[&](const char* name){return s.table[s.lookup(name)]->revision;};
    auto pixels=[&]{auto p=s.readback.buffer.range.cpu;return std::vector<byte>(p,p+side*side*4);};
    check(s.sceneDraws==2 && s.effectDraws==4,"initial graph");
    s.input("toggle");s.frame();
    auto a=pixels();
    auto idle=s.effectDraws;
    s.frame();check(idle==s.effectDraws && a==pixels(),"idle frame");
    auto uploads=s.assetWrites, curves=s.paths.used;
    auto bloom=rev("/effects/bloom"),lens=rev("/effects/lens");
    s.input("down",100,462);
    s.frame();
    auto glassStart=rev("/interface/glass");
    for(unsigned i=0;i<32;i++){
        s.input("move",109+9*i,458-4*i);
        s.frame();
        auto next=pixels();
        check(rev("/interface/glass")==glassStart+i+1 && next!=a,"missing panel step");
        a.swap(next);
    }
    s.input("up",388,334);s.frame();
    check(s.sceneDraws==2 && rev("/effects/bloom")==bloom && rev("/effects/lens")==lens && uploads==s.assetWrites && curves==s.paths.used,"panel invalidated scene or stayed still");
    s.save("drag.ppm");
    puts("32 panel positions: zero scene draws, zero bloom or lens draws, zero geometry uploads");
    auto glass=rev("/interface/glass");
    s.input("move",845,940);s.frame();
    check(glass==rev("/interface/glass") && s.sceneDraws==2,"hover invalidated glass");
    a=pixels();
    s.input("down",115,95);s.input("up",445,95);s.frame();
    check(glass==rev("/interface/glass") && s.sceneDraws==2 && a!=pixels(),"selection");
    s.save("selection.ppm");
    s.input("down",855,750);s.input("up",995,750);s.frame();
    check(s.sceneDraws==3 && rev("/scene/world/color")==1 && rev("/interface/glass")==glass,"camera isolation");
    s.input("down",682,240);s.input("up",811,240);s.frame();
    check(s.sceneDraws==4 && rev("/scene/detail/color")==2 && rev("/effects/bloom")==bloom+1,"world camera");
    s.input("down",483,392);s.input("up",495,392);s.frame();
    check(s.sceneDraws==6,"material slider");
    auto eden=[&](const std::string& expr){return text(goo_runtime_eval(s.service.app.get(),expr.c_str()));};
    auto manifest=eden(R"((material/effects eden "/materials/steel"))");
    std::ofstream("effects.txt")<<manifest;
    for(auto name:{"bloom","frost","refraction","focus","distortion"}){
        check(manifest.find(name)!=std::string::npos,"missing effect");
        auto code=std::string(R"((shared/edit eden (shared/read eden "/materials/steel") ")")+name+R"(" 35).status)";
        check(eden(code)=="200","Eden effect");
        s.sync();a=pixels();s.frame();
        check(a!=pixels() && s.sceneDraws==6,"effect changed scene or had no output");
    }
    check(eden(R"((shared/edit eden (shared/read eden "/materials/steel") "bloom" 1001).status)")=="422","effect range");
    check(eden(R"((shared/edit eden (shared/read eden "/materials/steel").set_revision(0) "focus" 0).status)")=="409","stale effect");
    s.save("edited.ppm");
    s.input("toggle");s.input("tick",500000);s.frame();
    check(s.sceneDraws==7,"rotation");
    auto change=[&](const char* expr,unsigned scenes){
        auto before=pixels();
        auto uploads=s.assetWrites;
        auto draws=s.sceneDraws;
        auto reply=eden(expr);
        check(reply=="202",reply.c_str());
        auto limit=SDL_GetTicks()+15000;
        while(!s.replace() && SDL_GetTicks()<limit) SDL_Delay(1);
        check(s.changed,"shader replacement timeout");
        s.frame();
        check(before!=pixels() && s.sceneDraws==draws+scenes && s.assetWrites==uploads,
              "shader pixels, invalidation or residency");
    };
    auto original=pixels();
    change(R"((live/define eden finishes/glass "LIVE_BLOOM" "8.0").status)",0);
    change("(live/reset eden finishes/glass).status",0);
    check(original==pixels(),"glass reset");
    change(R"((live/define eden finishes/capture "LIVE_SCALE" "0.5").status)",2);
    change("(live/reset eden finishes/capture).status",2);
    check(original==pixels(),"capture reset");
    for(auto& t:s.table) printf("%s revision %llu\n",t->name.c_str(),(unsigned long long)t->revision);
}
void run(Studio& s,SDL_Window* w,LinuxWindow& native){
    check(text(goo_runtime_eval(s.service.app.get(),nullptr))=="ready","Eden startup");
    auto last=SDL_GetTicksNS();
    for(;;){
        bool dirty=false;
        SDL_Event e;
        if(!s.playing && !SDL_WaitEventTimeout(&e,50)) e.type=SDL_EVENT_FIRST;
        else if(s.playing && !SDL_PollEvent(&e)) e.type=SDL_EVENT_FIRST;
        do{
            if(e.type==SDL_EVENT_FIRST) continue;
            if(e.type==SDL_EVENT_QUIT || e.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED) return;
            if(e.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) native.extent={unsigned(e.window.data1),unsigned(e.window.data2)};
            if(e.type==SDL_EVENT_WINDOW_FOCUS_LOST) s.input("cancel");
            if(e.type==SDL_EVENT_KEY_DOWN && !e.key.repeat){
                if(e.key.key==SDLK_ESCAPE) return;
                if(e.key.key==SDLK_SPACE) s.input("toggle");
            }
            bool down=e.type==SDL_EVENT_MOUSE_BUTTON_DOWN, up=e.type==SDL_EVENT_MOUSE_BUTTON_UP;
            if(down||up||e.type==SDL_EVENT_MOUSE_MOTION){
                int width,height;SDL_GetWindowSize(w,&width,&height);
                float scale=std::min(width,height)/1024.f;
                if(!down && !up && SDL_HasEvent(SDL_EVENT_MOUSE_MOTION) && !SDL_HasEvent(SDL_EVENT_MOUSE_BUTTON_UP) && !SDL_HasEvent(SDL_EVENT_MOUSE_BUTTON_DOWN)) continue;
                if(scale>0){
                    auto px=[&](float v,int n){return unsigned(std::clamp((v-n*.5f)/scale+512,0.f,1024.f));};
                    s.input(down?"down":up?"up":"move",px(down||up?e.button.x:e.motion.x,width),px(down||up?e.button.y:e.motion.y,height));
                }
            }
            dirty=true;
        }while(SDL_PollEvent(&e));
        if(s.replace()) dirty=true;
        if(s.service.changed()) { s.sync(); dirty=true; }
        auto now=SDL_GetTicksNS();
        if(s.playing) s.input("tick",(now-last)/1000);
        last=now;
        if(!native.extent.x||!native.extent.y||(SDL_GetWindowFlags(w)&SDL_WINDOW_MINIMIZED)) SDL_Delay(16);
        else if(dirty||s.playing) s.frame(true);
    }
}
}
int main(int argc,char** argv){
    bool headless=argc==5 && !strcmp(argv[4],"--check");
    if(!headless && argc!=4) return 2;
    SDL_Window* w=nullptr;
    LinuxWindow native{};
    if(headless && !SDL_Init(SDL_INIT_EVENTS)) return 2;
    if(!headless){
        if(!SDL_Init(SDL_INIT_VIDEO)) return 2;
        w=SDL_CreateWindow("FORMA / Material Studio",920,920,SDL_WINDOW_VULKAN|SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY);
        if(!w || !init_linux_window(native,w)) return 2;
    }
    auto d=headless?create_device({.timestamp_query_count=0}).device:create_device({.window=&native,.swapchain_format=Format::bgra8_unorm,.vsync=true}).device;
    if(!d) return 77;
    int rc=0;
    try{
        Studio s(d);s.init(argv,!headless);
        if(headless) verify(s); else run(s,w,native);
    }catch(const std::exception& e){fprintf(stderr,"%s\n",e.what());rc=1;}
    destroy_device(d);
    if(w) SDL_DestroyWindow(w);
    SDL_Quit();
    return rc;
}
