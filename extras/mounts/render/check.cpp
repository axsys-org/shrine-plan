#include "renderer.hpp"
#ifdef LIVE_SHADER
#include "finish.hpp"
#include <atomic>
#endif

struct TestService : Service {
    void eden(std::string action,unsigned n,int expected=200) {
        auto code="(shared/edit eden (shared/read eden \"/materials/steel\") \""+action+"\" "+std::to_string(n)+").status";
        auto answer=text(goo_runtime_eval(app.get(),code.c_str()));
        printf("Eden %s -> %s\n",code.c_str(),answer.c_str());
        check(answer==std::to_string(expected),"Eden edit rejected");
    }
    void inspect() {
        // Eden abbreviates text over 4096 bytes. The fixture is the only
        // writer and holds edits until all ASCII slices have been read.
        std::string result="\"";
        for (unsigned offset=0;;offset+=4096) {
            auto expr=R"((material/inspect eden "/materials/steel").slice()"+std::to_string(offset)+" 4096)";
            auto part=text(goo_runtime_eval(app.get(),expr.c_str()));
            check(part.size()>=2 && part.front()=='"' && part.back()=='"',"Eden inspection slice");
            if (part.size()==2) break;
            result.append(part,1,part.size()-2);
        }
        result+='"';
        std::ofstream("dependencies.txt")<<result<<"\n";
        if (result.find("/rabbit/finish/roughness")==std::string::npos ||
            result.find("/ink/light/azimuth")==std::string::npos ||
            result.find("/button/effects/exposure")==std::string::npos)
            throw std::runtime_error(result.substr(0,300));
        auto stale=text(goo_runtime_eval(app.get(),
            R"((shared/edit eden (shared/read eden "/materials/steel").set_revision(0) "roughness" 500).status)"));
        if (stale!="409") throw std::runtime_error("expected stale revision conflict, got "+stale);
        puts("Eden rejected obsolete revision (409)");
    }
    // Include the synchronous mailbox round trip and decoding all four packets.
    void measure(bool masked) {
        using namespace std::chrono;
        std::array<double,256> times;
        if (masked) read("override",720,1);
        for (unsigned i=0;i<times.size()+16;i++) {
            auto start=steady_clock::now();
            auto packets=read("roughness",i%2?200:800,masked?3:4);
            auto elapsed=duration<double,std::micro>(steady_clock::now()-start).count();
            if (i>=16) times[i-16]=elapsed;
        }
        if (masked) read("inherit",0,1);
        std::sort(times.begin(),times.end());
        printf("Native actor, %d resolvers per edit, n=256 p50=%.2f p95=%.2f us\n",
            masked?3:4,times[127],times[243]);
    }
};

struct Proof : Renderer {
    Target color;
    explicit Proof(Device* d):Renderer(d),color(cache) {}
    void setup(const char* mesh,const char* map,const char* font) {
        Renderer::setup(mesh,map,font);
        readback.buffer=create_gpu_heap(device,512*512*4,MemoryType::readback);
        check(readback.buffer.owner,"readback");
    }
    void detach() {
        for (auto& t:tiles) {
            cache.retire(t.letters);
            cache.retire(t.root);
            t={};
        }
        goo_release(plan.get(),0);
        blocks.sweep();
        cache.collect();
        check(!blocks.size(),"parameter leak");
    }
    void measure_view() {
        using namespace std::chrono;
        layout("activate");
        check(moving,"animation did not start");
        for (auto cmd:{"orbit","tick"}) {
            std::array<double,1024> times;
            for (unsigned i=0;i<times.size()+32;++i) {
                auto start=steady_clock::now();
                auto items=layout(cmd,cmd[0]=='t'?4167:i);
                auto us=duration<double,std::micro>(steady_clock::now()-start).count();
                check(!goo_count(items),"local motion emitted layout");
                if (i>=32) times[i-32]=us;
            }
            std::sort(times.begin(),times.end());
            printf("Local Foil %s n=1024 p50=%.2f p95=%.2f us\n",cmd,times[511],times[972]);
        }
        goo_release(plan.get(),0);
    }
    void render(unsigned id) {
        auto& t=tiles[id];
        t.args.finish=t.params->buffer.range.gpu;
        upload(t.root,&t.args,sizeof(Root));
        reset_command_pool(pool);
        auto cmd=begin_commands(pool);
        auto frame=color.begin(cmd);
        barrier(cmd,Stage::depth_stencil_tests,Access::depth_stencil_write,Stage::depth_stencil_tests,Access::depth_stencil_write);
        set_texture_descriptor_heap(cmd,texture.sampled);
        set_sampler_descriptor_heap(cmd,sampler);
        begin_render_pass(cmd,{
            .colors={{.render_view=frame.render_view,.load=LoadOp::clear,.clear={.045,.052,.08,1}}},
            .depth={.render_view=depth.color,.load=LoadOp::clear,.store=StoreOp::discard}});
        set_depth_stencil(cmd,{.depth_test=true,.depth_write=true});
        bind_pso(cmd,pso);
        if (id || visible) {
            draw(cmd,t.root.buffer.range.gpu,t.args.kind==0?vertices:6,1);
            ++draws;
        }
        end_render_pass(cmd);
        barrier(cmd,Stage::color_output,Access::color_write,Stage::transfer,Access::transfer_read);
        copy_texture_to_memory(cmd,color.surface.texture,gpu_range(readback.buffer));
        barrier(cmd,Stage::transfer,Access::transfer_write,Stage::host,Access::host_read);
        cache.wait(cache.submit_one(cmd,{&t.root,t.params,&t.letters,&curves,&color.surface,&depth,&triangles,&texture,&readback}));
        auto ptr=readback.buffer.range.cpu;
        t.pixels.assign(ptr,ptr+512*512*4);
    }
    void apply(const Packets& packets,unsigned expected) {
        unsigned changed=0;
        for (unsigned i=0;i<4;i++) {
            auto& t=tiles[i];
            check(packets[i].size()==4,"unexpected Finish ABI");
            auto* params=&blocks.use(packets[i]);
            if (params==t.params) continue;
            t.params=params;
            auto old=t.pixels;
            render(i);
            check(t.pixels!=old,"unchanged rendered pixels");
            changed|=1u<<i;
        }
        blocks.sweep();
        cache.collect();
        printf("changed mask=%x total draws=%u material bytes=%u\n",changed,draws,unsigned(blocks.bytes_written()));
        check(changed==expected,"unexpected redraw");
    }
    void save(const char* path) {
        std::ofstream out(path,std::ios::binary);
        out<<"P6\n1024 1024\n255\n";
        for (unsigned y=0;y<1024;y++) for(unsigned x=0;x<1024;x++) {
            const auto& tile=tiles[(y/512)*2+x/512];
            out.write(reinterpret_cast<const char*>(tile.pixels.data()+4*((y%512)*512+x%512)),3);
        }
        check(bool(out),"writing proof");
    }
    void gated_retirement() {
        auto& block=blocks.use({700,1000});
        blocks.sweep();
        auto gate=create_timeline_semaphore(device);
        check(gate,"timeline gate");
        reset_command_pool(pool);
        auto cmd=begin_commands(pool);
        copy_memory(cmd,gpu_range(block.buffer),{readback.buffer.range.gpu,8});
        barrier(cmd,Stage::transfer,Access::transfer_write,Stage::host,Access::host_read);
        auto last=cache.submit_one(cmd,{&block,&readback},{gate,1});
        blocks.sweep();
        auto pending=cache.collect();
        signal_timeline({gate,1});
        cache.wait(last);
        destroy_timeline_semaphore(gate);
        uint32 copy[2];
        std::memcpy(copy,readback.buffer.range.cpu,sizeof(copy));
        check(pending==1 && !cache.collect() && copy[0]==700 && copy[1]==1000,"early parameter retirement");
        puts("Released in-flight block after its last GPU read");
    }
};

static void test(Device* d,char** paths) {
    TestService service;
    auto start=service.read();
    Packets detached;
    Proof proof(d);
    unsigned bandsUsed, outlines;
    {
        proof.setup(paths[1],paths[2],paths[3]);
        check(proof.paths.used && proof.paths.paths,"missing Slug outlines");
        proof.project("activate");
        proof.project("activate");
        bandsUsed=proof.paths.used;
        outlines=proof.paths.paths;
        proof.project("activate");
        proof.project("activate");
        check(proof.paths.used==bandsUsed && proof.paths.paths==outlines,"rebuilt label outlines");
        proof.apply(start,15);
        check(proof.blocks.size()==1 && proof.blocks.bytes_written()==16,"duplicated material");
        proof.save("initial.ppm");
#ifdef LIVE_SHADER
        check(SDL_Init(SDL_INIT_EVENTS),SDL_GetError());
        {
            // Blocking feet leave Foil and collection runnable. Repeated
            // signals while occupied coalesce and closing revokes the tail.
            const auto deadline=SDL_GetTicks()+5000;
            std::atomic<unsigned> busy=0, calls=0;
            std::atomic<bool> release=false;
            auto block=[&](std::stop_token stop) {
                ++busy;
                ++calls;
                while (!release && !stop.stop_requested() && SDL_GetTicks()<deadline) SDL_Delay(1);
                --busy;
            };
            NativeFoot a(service.app.get(),"proof",block), b(service.app.get(),"proof",block),
                       c(service.app.get(),"proof",block);
            check(a.signal() && b.signal() && c.signal(),"foot admission");
            while (busy<3 && SDL_GetTicks()<deadline) SDL_Delay(1);
            check(busy==3 && a.signal() && a.signal(),"concurrent feet");
            check(service.read()==start,"actor starvation during native effect");
            goo_runtime_collect(service.app.get());
            a.close();
            check(busy==2 && calls==3,"cancel active foot and discard pending wake");
            for (int i=0; i<500; ++i) check(b.signal(),"repeat demand");
            release=true;
            while ((b.busy() || c.busy()) && SDL_GetTicks()<deadline) SDL_Delay(1);
            check(!busy && calls==4,"expected exactly one follow-up after acknowledgement");
        }
        LiveShader finish;
        open_finish(finish,service,proof,Format::rgba8_unorm);
        unsigned revision=0;
        auto change=[&](const char* expr){
            auto status=text(goo_runtime_eval(service.app.get(),expr));
            check(status=="202",status.c_str());
            // Without polling there can be no installation. Repeating the
            // same source must join the pending revision, even if built.
            check(text(goo_runtime_eval(service.app.get(),expr))=="202","repeat source");
            check(text(goo_runtime_eval(service.app.get(),"(live/inspect eden finishes/steel).requested"))
                ==std::to_string(++revision),"duplicate shader demand");
            auto deadline=SDL_GetTicks()+15000;
            while(!finish.poll(proof.pso,{})) {
                check(SDL_GetTicks()<deadline,"finish swap timeout");
                SDL_Delay(1);
            }
            proof.render(0);
            check(proof.assetWrites==2,"finish reuploaded geometry");
        };
        auto original=proof.tiles[0].pixels;
        change(R"((live/define eden finishes/steel "LIVE_TINT" "0.1").status)");
        check(original!=proof.tiles[0].pixels,"material pixels");
        change("(live/reset eden finishes/steel).status");
        check(original==proof.tiles[0].pixels,"material reset");
#endif
        service.eden("roughness",720);
        auto shared=service.read();
        proof.apply(shared,15);
        check(proof.blocks.bytes_written()==32,"redundant shared update");
        proof.save("shared.ppm");
        proof.apply(service.read("override",720,1),0);
        auto before=proof.tiles[0].pixels;
        service.eden("roughness",180);
        service.inspect();
        proof.apply(service.read(),14);
        proof.save("masked.ppm");
        check(before==proof.tiles[0].pixels,"shadowed mesh");
        proof.apply(service.read("preview",0,1),1);
        proof.apply(service.read("cancel",0,1),1);
        auto overrideBytes=proof.blocks.bytes_written();
        proof.apply(service.read("inherit",0,1),1);
        check(proof.blocks.size()==1 && proof.blocks.bytes_written()==overrideBytes,"inherit should reuse shared block");
        proof.apply(service.read("roughness",180,0),0);
        service.eden("roughness",1001,422);
        proof.apply(service.read(),0);
        proof.apply(service.read("metallic",450,4),15);
        auto writes=proof.blocks.bytes_written();
        auto& mesh=proof.tiles[0];
        auto old=mesh.pixels;
        proof.layout("anchor");
        proof.layout("orbit",64);
        proof.render(0);
        check(old!=mesh.pixels,"camera");
        auto turned=mesh.pixels;
        proof.layout("layout",0,0,1);
        proof.render(0);
        check(mesh.pixels==old,"camera leaked to second view");
        proof.layout("anchor");
        proof.render(0);
        check(mesh.pixels==turned,"camera lost");
        goo_release(proof.plan.get(),1);
        proof.layout("geometry");
        proof.render(0);
        check(mesh.pixels==proof.tiles[3].pixels,"wrong geometry binding");
        proof.layout("geometry");
        proof.layout("pass");
        auto draws=proof.draws;
        proof.render(0);
        check(proof.draws==draws && mesh.pixels!=turned,"hidden draw submitted");
        proof.layout("pass");
        proof.layout("preview",1);
        proof.render(0);
        auto normals=mesh.pixels;
        check(normals!=turned,"normal preview");
        proof.layout("normals");
        proof.layout("preview",0);
        proof.render(0);
        check(mesh.pixels==normals,"preview lost underlying edit");
        proof.layout("normals");
        proof.render(0);
        check(mesh.pixels==turned,"restored pass");
        proof.layout("tick",700000);
        proof.render(0);
        check(!proof.moving && mesh.pixels==turned,"paused tick");
        proof.project("activate");
        proof.layout("tick",700000);
        proof.render(0);
        check(proof.moving && mesh.pixels!=turned,"light animation");
        proof.layout("tick",5900000);
        proof.project("activate");
        proof.render(0);
        check(mesh.pixels==turned,"periodic light");
        puts("Independent cameras, geometry, visibility, normals overlay and clock passed");
        auto& ink=proof.tiles[2];
        old=ink.pixels;
        auto selected=goo_at(proof.layout("select",4,1),2);
        ink.args.first=goo_at(selected,8);
        ink.args.end=goo_at(selected,9);
        check(ink.args.first==1 && ink.args.end==4,"selection order");
        auto clamped=goo_at(proof.layout("select",1,99),2);
        check(goo_at(clamped,9)==5,"selection clamp");
        check(text(goo_at(goo_at(proof.layout("activate"),1),1))=="Pause light","Goo button action");
        proof.render(2);
        check(ink.pixels!=old && proof.blocks.bytes_written()==writes && proof.assetWrites==2,"local edits");
        proof.save("selected.ppm");
        service.eden("azimuth",6284,422);
        service.eden("exposure",4001,422);
        service.eden("azimuth",1400);
        proof.apply(service.read(),15);
        service.eden("exposure",500);
        proof.apply(service.read(),15);
        proof.save("lighting.ppm");
        detached=service.read();
        proof.detach();
    }
    service.eden("roughness",490);
    auto reopened=service.read();
    check(reopened!=detached,"unmounted edits");
    proof.project();
    check(proof.paths.used==bandsUsed && proof.paths.paths==outlines,"rebuilt outlines after reattach");
    proof.apply(reopened,15);
    check(proof.assetWrites==2,"reuploaded immutable assets");
    printf("Asset bytes=%zu across %u uploads, parameter bytes=%llu across %llu allocations\n",
           proof.assetBytes,proof.assetWrites,(unsigned long long)proof.blocks.bytes_written(),
           (unsigned long long)(proof.blocks.bytes_written()/16));
    proof.save("reopened.ppm");
    proof.detach();
    proof.gated_retirement();
    proof.measure_view();
    puts("Passed detached update and reattachment");
    service.measure(false);
    service.measure(true);
}
int main(int argc,char** argv) {
    if (argc!=4) return 2;
    auto device=create_device({.timestamp_query_count=0}).device;
    if (!device) return 77;
    int rc=0;
    try { test(device,argv); }
    catch(const std::exception& e) { fprintf(stderr,"%s\n",e.what()); rc=1; }
    destroy_device(device);
    return rc;
}
