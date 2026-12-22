// Real Eden edits, actual queue submissions, independent integer oracle.
#include "scheduled.hpp"
#include "composite.hpp"
#include "pixels.hpp"
#include <algorithm>
#include <chrono>
#include <cstdio>

using namespace std::chrono;
using Clock=steady_clock;

static double elapsed(Clock::time_point start) {
    return duration<double,std::milli>(Clock::now()-start).count();
}

static void exercise(Device* device) {
    Residency cache(device);
    auto app=open_runtime();
    Scheduled stream(app.get(),"simulation",240);
    auto& providers=stream.providers;
    auto& clock=stream.clock;
    auto eval=[&](const char* command,const char* expected) {
        auto start=Clock::now();
        auto reply=text(goo_runtime_eval(app.get(),command));
        printf("%s -> %s (%.2f ms)\n",command,reply.c_str(),elapsed(start));
        check(reply==expected,"unexpected Eden response");
    };
    eval("(implementation/read eden).revision","0");
    check(clock.control("resume",clock.read()).status==200,"resume");
    uint64 tick=0;
    auto step=[&](unsigned provider) {
        auto t=clock.take(10s);
        check(t && t->serial==++tick,"missing or duplicate tick");
        auto start=Clock::now();
        stream.submit(cache,*t);
        double ms=elapsed(start);
        check(providers.selected==provider,"wrong provider");
        cache.collect();
        return ms;
    };
    auto bench=[&](unsigned provider,int count) {
        std::vector<double> samples;
        for(int i=0;i<count;++i) samples.push_back(step(provider));
        std::sort(samples.begin(),samples.end());
        printf("provider=%u n=%d submit_ms p50=%.3f p95=%.3f max=%.3f\n",provider,count,
               samples[count/2],samples[(count*95-1)/100],samples.back());
    };
    step(1);
    auto initial=stream.last;
    auto original=cache.resolve(initial.version)->buffer.owner;
    auto verify=[&] {
        providers.flush(*stream.gpu,stream.last);
        auto version=stream.last.version;
        auto bank=cache.resolve(version);
        check(bank && bank->buffer.owner==original && version.generation==initial.version.generation,
              "allocation or generation changed");
        auto bytes=stream.gpu->export_state(stream.last);
        check(bytes.size()==8000000 && version.revision==tick && clock.read().completed==tick,"revision");
        for(uint64 i=0;i<1000000;++i) {
            uint64 value;
            memcpy(&value,bytes.data()+8*i,8);
            check(value==(1000000+i)*tick,"phase mismatch");
        }
        printf("verified 1000000 phases at tick %llu\n",(unsigned long long)tick);
    };
    bench(1,2100);
    verify();
    check(!providers.uploads && !providers.downloads,"unexpected device round trip");
    eval("(implementation/use eden (implementation/read eden) 2).status","200");
    eval("(implementation/use eden (implementation/read eden).set_revision(0) 1).status","409");
    eval("(implementation/use eden (implementation/read eden) 3).status","422");
    printf("first host tick %.3f ms\n",step(2));
    bench(2,128); // the fastest particles carry into the high word during this run
    goo_runtime_collect(app.get());
    check(providers.downloads==1 && !providers.uploads,"eager copy");
    auto start=Clock::now();
    providers.flush(*stream.gpu,stream.last);
    printf("host upload submission %.3f ms\n",elapsed(start));
    verify();
    step(2);
    Kernel views(camera::bundle,sizeof(camera::bundle),camera::hash);
    auto draw=[&](unsigned id,const char* path=nullptr) {
        Target target(cache,path?512:128);
        stream.draw(target,views.step(id,"mount",id));
        return path?pixels(*stream.gpu,target,path):stream.gpu->read(target.surface,128*128*4);
    };
    auto set=[&](const char* slot,const char* value,const char* expected="200") {
        auto command=std::string("(implementation/set eden (implementation/read eden) '/")
            +slot+" \""+value+"\").status";
        eval(command.c_str(),expected);
        return providers.poll();
    };
    auto left=draw(0),right=draw(1);
    check(left!=right && providers.uploads==2,"views share one upload and have independent cameras");
    check(set("material","pearl") && draw(0)!=left && draw(1)!=right,"both views adopt material");
    check(providers.uploads==2,"material edit uploaded the bank");
    verify();
    step(2);
    eval("(implementation/use eden (implementation/read eden) 0).status","200");
    printf("return to device %.3f ms\n",step(1));
    check(providers.drawWord==1 && set("material",""),"material lost during handoff");
    check(set("animation","wave"),"start wave");
    auto wave=draw(0);
    bench(1,256);
    check(draw(0)!=wave && set("animation",""),"wave did not advance or clear");
    verify();
    check(providers.downloads==1 && providers.uploads==3,"unexpected transfer");
    check(stream.gpu->export_state(initial).empty(),"stale read");
    check(!stream.gpu->import_state(initial,stream.last,[](char*,size_t){}),"stale upload");
    eval("(implementation/use eden (implementation/read eden) 2).status","200");
    step(2);
    eval("(implementation/use eden (implementation/read eden) 1).status","200");
    step(1);
    verify();
    check(providers.downloads==2 && providers.uploads==4,"second round trip");
    auto state=clock.control("pause",clock.read());
    check(state.status==200 && state.completed==tick,"final acknowledgement");
    eval("(ticker/read eden \"simulation\").completed",std::to_string(tick).c_str());
    eval("(implementation/inspect eden).len","4");
    eval("(implementation/set eden (implementation/read eden).set_revision(0) '/geometry \"knot\").status","409");
    check(!set("geometry","wave","422"),"invalid choice published");
    // Hold time and camera still. Change one property per frame.
    std::vector<std::vector<byte>> frames{draw(0,"look-0.ppm")};
    auto capture=[&](const char* slot,const char* value) {
        check(set(slot,value),"no visual change");
        auto path="look-"+std::to_string(providers.drawWord)+".ppm";
        auto image=draw(0,path.c_str());
        check(std::find(frames.begin(),frames.end(),image)==frames.end(),"identical looks");
        frames.push_back(std::move(image));
    };
    capture("material","pearl");
    capture("geometry","knot");
    capture("material","");
    capture("animation","wave");
    capture("material","pearl");
    capture("geometry","");
    capture("material","");
    check(set("animation","") && draw(0,"restored.ppm")==frames.front(),"restore original pixels");
    check(providers.downloads==2 && providers.uploads==4,"visual edit transferred state");
    verify();
    puts("8 distinct projections, exact restoration, no simulation transfers");

    Compositor paint(cache,Format::rgba8_unorm,providers);
    Target dst(cache,960),peer(cache,960),src(cache,432);
    auto view=[&](unsigned id=0)->const auto& {
        return paint.project(id?peer:dst,id,{960,960});
    };
    auto frame=[&](const char* name,unsigned id=0) {
        const auto& v=view(id);
        stream.draw(src,v.camera,v.settings);
        auto& target=id?peer:dst;
        paint.draw(*stream.gpu,src,target,id);
        return pixels(*stream.gpu,target,name);
    };
    auto event=[&](const char* op,unsigned x=240,unsigned y=240) {
        paint.input(dst,0,op,x,y+192);
    };
    auto idle=frame("idle.ppm"),other=frame("peer.ppm",1);
    // Without a matching address, even a populated descriptor must not be sampled.
    paint.detach(0);
    view();
    auto address=std::exchange(src.address,"/unmounted");
    paint.draw(*stream.gpu,src,dst,0);
    auto fallback=pixels(*stream.gpu,dst,"unbound.ppm");
    src.address=address;
    paint.detach(0);
    check(frame("remount.ppm")==idle,"remount changed projection");
    const auto revision=providers.revision;
    event("motion");
    auto hover=frame("hover.ppm");
    unsigned consumers=0;
    for (const auto& item:view().drawing.window.view.items) {
        if (item.surface_map!=src.address && item.value!=src.address) continue;
        unsigned different=0,bound=0;
        for (unsigned y=item.y+1;y<item.y+item.h-1;++y)
            for (unsigned x=item.x+1;x<item.x+item.w-1;++x) {
                check(x<dst.side && y<dst.side,"item outside display");
                unsigned at=(y*dst.side+x)*4;
                different+=memcmp(&idle[at],&hover[at],3)!=0;
                bound+=memcmp(&idle[at],&fallback[at],3)!=0;
            }
        printf("sampled %s %s: %u changed pixels\n",item.id.c_str(),item.kind.c_str(),different);
        check(bound>8,"surface address ignored");
        check(different>8,"declared surface did not change pixels");
        ++consumers;
    }
    check(consumers==5,"expected five live surface consumers");
    check(view().drawing.window.recordings==1,"preview rebuilt Goo geometry");
    event("down");
    auto press=frame("press.ppm");
    check(hover!=idle && press!=hover && press!=idle && frame("quiet.ppm",1)==other,"local preview");
    event("cancel");
    check(frame("cancel.ppm")==idle,"cancel did not restore button");
    check(view().drawing.window.recordings==1 && view(1).drawing.window.recordings==1,
          "unchanged Goo geometry was rebuilt");
    puts("5 consumers, 1 recording per view through hover, press and cancel");
    event("down");
    event("motion",364);
    event("up",364);
    check(view().camera.yaw && frame("drag.ppm")!=hover && providers.revision==revision,"orbit clicked");
    event("R");
    check(!view().camera.yaw,"camera reset");
    event("down");
    event("up");
    check(providers.drawWord==2 && providers.revision==revision+1,"click did not commit preview");
    eval("(implementation/read eden).revision",std::to_string(revision+1).c_str());
    check(view(1).settings==2 && frame("shared.ppm",1)!=other,"peer ignored edit");
    event("down",881,208);
    check(set("material","ember"),"explicit default did not publish");
    event("up",881,208);
    check(view().status==409 && providers.choices.at(1)==1,"stale release overwrote Eden");
    event("down",881,208);
    event("up",881,208);
    check(view().settings==3 && view(1).settings==3,"panel did not publish");
    frame("edited.ppm");
    eval("(implementation/read eden).revision",std::to_string(revision+3).c_str());
    event("down",699,208);
    event("up",699,208);
    event("cancel");
    check(set("geometry","") && frame("clear.ppm")==idle,"Auto and Eden restoration");
    check(providers.downloads==2 && providers.uploads==4,"interaction transferred state");
    verify();
    puts("Goo button: independent hover, press, cancel, orbit, shared click, inspector, Eden conflict and restoration");
}

int main() {
    setbuf(stdout,nullptr);
    auto device=create_device({}).device;
    if(!device) return 77;
    puts(get_device_caps(device).device_name);
    int status=0;
    try { exercise(device); }
    catch(const std::exception& e) { fprintf(stderr,"%s\n",e.what()); status=1; }
    destroy_device(device);
    return status;
}
