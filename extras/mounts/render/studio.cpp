#include "renderer.hpp"
#include "reload.hpp"
#include <SDL3/SDL.h>
#include "sdl3_linux.hpp"

namespace glass_pin {
#include "studio.h"
#include "fx-layout.h"
}

namespace {
struct Run { void* letters; uint32 count, pad; };
struct Pass {
    Block outputs,images;
    unsigned words=0;
    bool capture=false;
};
struct Surface {
    std::string name;
    Target image;
    uint64 revision=0;
    Surface(Residency& cache,std::string path,unsigned side):name(std::move(path)),image(cache,side){}
};

// The graph and its numeric surface IDs are immutable for one pin mount.
// Each surface owns its own root. A later pass never overwrites an earlier root.
struct Studio : Renderer {
    Service service;
    Plan graph{goo_create()};
    std::vector<std::unique_ptr<Surface>> table;
    Storage descriptors,runs,display;
    std::vector<Tile> labels;
    std::vector<Pass> stages;
    unsigned side=0,arguments=0;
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
        sync();
        check(bool(graph),"surface session");
        if(goo_kernel_open(graph.get(),glass_pin::bundle,sizeof(glass_pin::bundle),glass_pin::hash,7))
            throw std::runtime_error(goo_error(graph.get()));
        auto first=goo_at(input("cancel"),4);
        check(goo_count(first)==1,"missing graph mount");
        auto resources=goo_at(first,0);
        side=goo_at(resources,2);
        check(side && side<=UINT32_MAX/4/side,"canvas size");
        setup(args[1],args[2],args[3],Format::rgba8_unorm,side);
        mount(resources,window);
        constexpr auto rgba=Format::rgba8_unorm;
        scenePass=Program::load(device,"capture.vertex",rgba);
        fxPass=Program::load(device,"fx.vertex",rgba);
        if(window) blit=Program::load(device,"fx.vertex",Format::bgra8_unorm);
        check(scenePass && fxPass && (!window || blit),"studio pipelines");
        attach(capture,device,service.app.get(),"capture.vertex",rgba);
        attach(effects,device,service.app.get(),"fx.vertex",rgba);
        if(!window) {
            readback.buffer=create_gpu_heap(device,side*side*4,MemoryType::readback);
            check(readback.buffer.owner,"studio readback");
        }
    }
    Value input(const char* cmd,uint64 x=0,unsigned y=0){
        unsigned caret=0;
        if(!labels.empty() && (!strcmp(cmd,"down") || !strcmp(cmd,"move") || !strcmp(cmd,"up"))){
            auto& stops=labels.front().stops;
            caret=std::min_element(stops.begin(),stops.end(),[&](float a,float b){
                return std::abs(a-float(x))<std::abs(b-float(x));})-stops.begin();
        }
        auto vm=graph.get();
        goo_begin(vm,0);
        goo_str(vm,cmd,strlen(cmd));
        goo_nat(vm,x); goo_nat(vm,y); goo_nat(vm,caret);
        for(auto a:inputs) goo_nat(vm,a);
        goo_wrap(vm,0,inputs.size());
        if (!side) glass_pin::push_layout(vm);
        goo_wrap(vm,0,side ? 0 : 1);
        auto result=goo_run(vm);
        if(!result) throw std::runtime_error(goo_error(vm));
        check(goo_count(result)==5,"studio frame");
        goo_commit(vm,0);
        playing=goo_at(result,3);
        auto action=text(goo_at(result,1));
        if(!action.empty()) sync(action.c_str(),goo_at(result,2));
        return result;
    }
    void mount(Value resources,bool window){
        auto names=goo_at(resources,0),captions=goo_at(resources,1),stride=goo_at(resources,6),passes=goo_at(resources,7);
        auto n=goo_count(names);
        auto target=goo_at(resources,3),images=goo_at(stride,0),words=goo_at(stride,1);
        check(target<n && images && words && images<=UINT32_MAX && words<=UINT32_MAX,"surface ABI");
        output=target;
        auto layout=goo_at(resources,8);
        check(goo_count(layout)==7,"missing reflected effect root");
        auto bytes=goo_at(layout,0);
        check(bytes && bytes<=65536 && !(bytes%4),"root stride");
        auto offset=[&](unsigned field,size_t size){
            auto at=goo_at(layout,field);
            check(at<=bytes && size<=bytes-at && !(at%4),"invalid root field");
            return unsigned(at);
        };
        arguments=offset(6,words*sizeof(uint32));
        descriptors.sampled=create_texture_descriptor_heap(device,n);
        check(descriptors.sampled,"image table");
        for(unsigned i=0;i<n;i++){
            table.emplace_back(std::make_unique<Surface>(cache,text(goo_at(names,i)),side));
            write_texture_descriptor(descriptors.sampled,i,table.back()->image.surface.texture,TextureDescriptorType::sampled);
        }
        labels.resize(goo_count(captions));
        std::vector<Run> data(labels.size());
        for(unsigned i=0;i<labels.size();i++){
            auto caption=goo_at(captions,i);
            auto word=text(goo_at(caption,0));
            check(!word.empty(),"empty label");
            typeset(labels[i],word,goo_at(caption,1),goo_at(caption,2));
            data[i]={labels[i].letters.buffer.range.gpu,uint32(word.size()),0};
        }
        if(!data.empty()) upload(runs,data.data(),data.size()*sizeof(Run));
        // Frame submission waits for the last reader before patching arguments.
        auto effect=[&](Storage& root,uint32 op,const Block& images){
            Block payload(bytes/sizeof(uint32));
            auto put=[&](unsigned field,const void* src,size_t n){
                if (n) memcpy(payload.data()+offset(field,n)/sizeof(uint32),src,n);
            };
            put(1,&paths.bands.gpu,sizeof(void*));
            put(2,&runs.buffer.range.gpu,sizeof(void*));
            put(3,&op,sizeof(op));
            put(4,&side,sizeof(side));
            put(5,images.data(),images.size()*sizeof(uint32));
            upload(root,payload.data(),bytes);
        };
        if(window) effect(display,goo_at(resources,4),{output});
        for(unsigned i=0;i<goo_count(passes);i++){
            auto spec=goo_at(passes,i),op=goo_at(spec,0);
            auto& pass=stages.emplace_back();
            pass.capture=op==goo_at(resources,5);
            auto surfaces=[&](Value ids,Block& indices){
                for(unsigned j=0;j<goo_count(ids);j++){
                    auto id=goo_at(ids,j);
                    check(id<n,"invalid surface");
                    indices.push_back(id);
                }
            };
            surfaces(goo_at(spec,1),pass.outputs);
            surfaces(goo_at(spec,2),pass.images);
            pass.words=goo_count(goo_at(spec,3));
            check(pass.outputs.size()==(pass.capture?3:1) && pass.images.size()<=images &&
                  pass.words<=words && (!pass.capture || pass.words>1),"pass ABI");
            if(!pass.capture) effect(table[pass.outputs.front()]->image.layout,op,pass.images);
        }
    }
    void encode(CommandBuffer* cmd,Value call){
        const auto& pass=stages.at(goo_at(call,0));
        auto params=goo_at(call,1);
        check(goo_count(params)==pass.words,"parameter block");
        for(auto index:pass.images) check(table[index]->revision,"unpublished surface");
        auto& root=table[pass.outputs.front()]->image.layout;
        ColorAttachment colors[3]{};
        for(unsigned j=0;j<pass.outputs.size();j++){
            auto& out=*table[pass.outputs[j]];
            colors[j]={.render_view=out.image.begin(cmd).render_view,.load=LoadOp::clear,.clear={0,0,0,0}};
            ++out.revision;
        }
        set_sampler_descriptor_heap(cmd,sampler);
        if(pass.capture){
            Block values(pass.words-1);
            for(unsigned j=1;j<pass.words;j++) values[j-1]=goo_at(params,j);
            auto& finish=blocks.use(values);
            auto r=tiles[0].args;
            r.view[0]=goo_at(params,0); r.finish=finish.buffer.range.gpu;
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
            auto* args=reinterpret_cast<uint32*>(root.buffer.range.cpu+arguments);
            for(unsigned j=0;j<pass.words;j++) args[j]=goo_at(params,j);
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
        auto jobs=goo_at(input("frame",std::exchange(changed,0u)),0);
        for(unsigned i=0;i<goo_count(jobs);i++) encode(cmd,goo_at(jobs,i));
        auto& target=*table.at(output);
        check(target.revision,"missing composite");
        if(window){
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
        stream<<"P6\n"<<side<<" "<<side<<"\n255\n";
        for(size_t i=0;i<side*side;i++) stream.write(reinterpret_cast<char*>(readback.buffer.range.cpu+i*4),3);
        check(bool(stream),"writing studio readback");
    }
};
void verify(Studio& s){
    s.frame();s.save("studio.ppm");
    auto rev=[&](const char* name){
        for(auto& surface:s.table) if(surface->name==name) return surface->revision;
        throw std::runtime_error("missing test surface");
    };
    auto pixels=[&]{auto p=s.readback.buffer.range.cpu;return std::vector<byte>(p,p+s.side*s.side*4);};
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
                float side=float(s.side),scale=std::min(width,height)/side;
                if(!down && !up && SDL_HasEvent(SDL_EVENT_MOUSE_MOTION) && !SDL_HasEvent(SDL_EVENT_MOUSE_BUTTON_UP) && !SDL_HasEvent(SDL_EVENT_MOUSE_BUTTON_DOWN)) continue;
                if(scale>0){
                    auto px=[&](float v,int n){return unsigned(std::clamp((v-n*.5f)/scale+side*.5f,0.f,side));};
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
