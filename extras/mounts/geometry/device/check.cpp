// Headless contract test. The fixture exposes one update counter in the
// first word of each record. All simulation and rendering laws live in Foil.
#include "scheduled.hpp"
#include "composite.hpp"
#include <algorithm>
#include <cstdlib>
#include <cmath>

static void verify(Program& gpu,Residency& cache,const Packet& tick) {
    auto bank=cache.resolve(tick.version);
    check(bank && tick.stride>=4,"missing bank");
    auto image=gpu.read(*bank,uint64(tick.count)*tick.stride);
    for (uint32 i=0;i<tick.count;++i) {
        uint32 count;
        memcpy(&count,image.data()+size_t(i)*tick.stride,4);
        check(count==tick.version.revision,"GPU counter mismatch");
    }
}

static std::vector<byte> pixels(Program& gpu,Target& target,const char* path) {
    auto image=gpu.read(target.surface,uint64(target.side)*target.side*4);
    std::ofstream out(path,std::ios::binary);
    out<<"P6\n"<<target.side<<" "<<target.side<<"\n255\n";
    unsigned lit=0;
    for (size_t i=0;i<image.size();i+=4) {
        out.write(reinterpret_cast<const char*>(image.data()+i),3);
        lit+=image[i]||image[i+1]||image[i+2];
    }
    check(out && lit>0,"empty render");
    return image;
}

// The 512px fixture has a 480px main image and a 118px inner lens.
// Compare interior pixels to the original, independently filtered on CPU.
static void check_loupe(const std::vector<byte>& src,const std::vector<byte>& dst) {
    auto sample=[&](int x,int y,int channel) { return int(src[(512*y+x)*4+channel]); };
    for (auto [center,span] : {std::pair{256,480},std::pair{420,472}}) {
        unsigned lit=0;
        for (int y=-40;y<40;y++) for (int x=-40;x<40;x++) {
            double u=255.5+(x+.5)*512/span, v=255.5+(y+.5)*512/span;
            int i=int(u),j=int(v);
            for (int c=0;c<3;c++) {
                auto row=[&](int r) { return std::lerp(double(sample(i,r,c)),double(sample(i+1,r,c)),u-i); };
                double expected=std::lerp(row(j),row(j+1),v-j);
                int actual=dst[((center+y)*512+center+x)*4+c];
                check(std::abs(expected-actual)<=3,"incorrect surface sample");
                lit+=actual>0;
            }
        }
        check(lit,"empty layer");
    }
    check(dst[0]==16 && dst[(16*512+16)*4]==16 && dst[(32*512+32)*4]==0,"corner mask");
}

static void exercise(Device* device) {
    Residency cache(device);
    Simulation sim;
    Kernel views(camera::bundle,sizeof(camera::bundle),camera::hash);
    auto tick=sim.request("tick",1,1).value();
    Program gpu(cache,tick);
    Compositor paint(cache,Format::rgba8_unorm);
    gpu.open(tick);
    auto* original=cache.resolve({tick.version.address,1,0})->buffer.owner;
    printf("%s count=%u stride=%u\n",tick.version.address.c_str(),tick.count,tick.stride);
    std::map<unsigned,Target> targets;
    std::optional<Packet> stale;
    unsigned serial=0;
    for (unsigned count : {0,1,4,0}) {
        while (targets.size()<count) targets.try_emplace(unsigned(targets.size()),cache);
        while (targets.size()>count) {
            auto it=targets.begin();
            goo_release(views.plan.get(),it->first);
            targets.erase(it);
        }
        unsigned draws=0;
        for (unsigned i=0;i<64;++i) {
            ++serial;
            if (serial>1) tick=sim.request("tick",1,serial).value();
            check(!sim.request("tick",1,serial) && !sim.request("tick",1,serial+2) && !sim.request("tick",2,serial+1),"invalid tick accepted");
            check(gpu.issue(tick) && !gpu.issue(tick),"duplicate GPU dispatch");
            check(cache.resolve(tick.version)->buffer.owner==original,"per-view allocation");
            for (auto& [id,target] : targets) {
                if (id==3 && i && i!=63) continue;
                auto view=views.step(id,"orbit",id*120,0,0,id+1);
                check(goo_at(view,2)==id+1,"selection leaked");
                auto draw=sim.request("draw",1,serial,view).value();
                if (id==3 && i==0) stale=draw;
                if (id==3 && i==63) {
                    check(!gpu.issue(*stale,&target) && !sim.request("draw",1,stale->version.revision,view),"stale view accepted");
                }
                check(gpu.issue(draw,&target),"draw");
                ++draws;
            }
            cache.collect();
        }
        verify(gpu,cache,tick);
        printf("views=%u ticks=64 cumulative=%u draws=%u all GPU counters matched\n",count,serial,draws);
        if (count==4) {
            auto a=pixels(gpu,targets.at(0),"front.ppm");
            auto b=pixels(gpu,targets.at(3),"orbit.ppm");
            check(a!=b,"identical independent cameras");
            views.step(3,"select",1);
            auto view=views.step(3,"orbit",0);
            check(gpu.issue(sim.request("draw",1,serial,view).value(),&targets.at(3)),"catch-up draw");
            check(a==pixels(gpu,targets.at(3),"caught-up.ppm"),"lagging view failed to converge");
            Target dst(cache);
            paint.draw(gpu,targets.at(0),dst);
            auto layout=dst.layout.buffer.range.gpu;
            auto frame=pixels(gpu,dst,"composite.ppm");
            check_loupe(a,frame);
            paint.draw(gpu,targets.at(3),dst);
            check(dst.layers==4 && layout==dst.layout.buffer.range.gpu &&
                  frame==pixels(gpu,dst,"repeat.ppm") && frame!=a,"retained composition");
            // The button, mask and magnification are all Foil state. The
            // source texture must stay unchanged across these projections.
            auto source=targets.at(0).surface.last;
            auto toggle=[&] {
                check(paint.input(dst,0,"down",420,420) &&
                      paint.input(dst,0,"up",420,420),"lens press");
            };
            check(!paint.input(dst,0,"down",360,360) && !paint.input(dst,0,"down",20,20)
                  && dst.layout.buffer.range.gpu==layout,"rounded corner hit");
            check(paint.input(dst,0,"down",420,420) && paint.input(dst,0,"up",0,0),"release outside");
            paint.draw(gpu,targets.at(0),dst);
            check(frame==pixels(gpu,dst,"cancel.ppm"),"outside release toggled");
            toggle();
            paint.draw(gpu,targets.at(0),dst);
            check(frame!=pixels(gpu,dst,"wide.ppm"),"no zoom change");
            Target peer(cache);
            paint.draw(gpu,targets.at(0),peer,1);
            check(frame==pixels(gpu,peer,"peer.ppm"),"shared button state across views");
            toggle();
            paint.draw(gpu,targets.at(0),dst);
            check(frame==pixels(gpu,dst,"restored.ppm") && targets.at(0).surface.last>source,
                  "toggle round trip");
            paint.detach(0);
            paint.detach(1);
            verify(gpu,cache,tick);
            printf("Foil surface: hit, outside release, independent peer and pixel round trip passed\n");
        }
    }
    cache.collect();
    // Hold the upload on a real GPU timeline. Detach and retire both
    // the consumer and its generation before allowing the queue to run.
    Simulation next;
    auto fresh=next.request("tick",2,1).value();
    auto gate=create_timeline_semaphore(device);
    check(gate,"upload gate");
    auto closing=std::make_unique<Target>(cache);
    auto output=std::make_unique<Target>(cache);
    const auto finalDraw=next.request("draw",2,1).value();
    gpu.open(fresh,{gate,1});
    bool dispatched=gpu.issue(fresh);
    bool rendered=gpu.issue(finalDraw,closing.get());
    try { paint.draw(gpu,*closing,*output); }
    catch (...) { signal_timeline({gate,1}); throw; }
    auto last=closing->surface.last;
    output.reset();
    closing.reset();
    bool released=cache.release(fresh.version);
    auto pending=cache.collect();
    const auto blocked=cache.deferred();
    signal_timeline({gate,1});
    cache.wait(last);
    destroy_timeline_semaphore(gate);
    const auto finished=cache.deferred();
    check(blocked.waiting.count==5 && blocked.waiting.bytes>0 && !blocked.ready.count &&
          !finished.waiting.count && finished.ready.count==5 && finished.ready.bytes==blocked.waiting.bytes,
          "deferred heap accounting");
    check(dispatched && rendered && released && pending==5 && cache.collect()==0 &&
          !cache.deferred().ready.bytes,"premature destruction or leaked storage");
    check(!cache.resolve(tick.version) && !cache.mount({tick.version.address,1,0},64) &&
          !cache.mount({tick.version.address,2,0},64),"generation resurrected");
    printf("close during gated upload: %zu deferred, 0 after completion\n",pending);
}

static void scheduled(Device* device,bool eden) {
    using namespace std::chrono;
    Residency cache(device);
    auto app=open_runtime();
    Scheduled stream(app.get(),"simulation",240);
    auto& clock=stream.clock;
    bool rejected=false;
    try { Ticks duplicate(app.get(),"simulation",60); }
    catch (const std::runtime_error&) { rejected=true; }
    check(rejected,"two producers own one name");
    Ticks independent(app.get(),"independent",120);
    auto control=[&](const char* action) {
        auto state=clock.control(action,clock.read());
        check(state.status==200,"control rejected");
        return state;
    };
    auto take=[](Ticks& source) {
        auto tick=source.take(3s);
        check(bool(tick),"missing clock delivery");
        return *tick;
    };
    auto initial=clock.read();
    check(!initial.running && !clock.take(10ms),"clock started on mount");
    auto active=control("resume");
    check(clock.control("pause",initial).status==409,"accepted stale control");
    auto first=take(clock);
    check(first.generation==1 && first.serial==1,"bad first delivery");

    // Stall the consumer while a different clock continues on this scheduler.
    auto peer=independent.control("resume",independent.read());
    for (unsigned i=1;i<=8;++i) {
        if (i==4) goo_runtime_collect(app.get());
        auto t=take(independent);
        if (i==8) check(independent.control("pause",peer).status==200,"peer pause");
        check(t.serial==i && independent.submitted(t).status==200,"independent clock stalled");
    }
    check(!clock.take(10ms) && clock.read().pending && !clock.read().completed,"built a tick queue");
    check(clock.submitted({1,2}).status==409,"accepted gap");
    auto paused=clock.control("pause",active);
    check(paused.status==200 && clock.control("replace",paused).status==409,"replaced pending generation");
    stream.submit(cache,first);
    check(clock.submitted(first).status==409 && !clock.take(15ms),"duplicate or paused delivery");
    printf("one pending offer, peer delivered 8, stale control/gap/duplicate rejected\n");

    Kernel cameras(camera::bundle,sizeof(camera::bundle),camera::hash);
    std::map<unsigned,Target> views;
    std::map<unsigned,Target> outputs;
    DeviceProbe probe{cache,stream,"simulation",[&] {
        DeviceProbe::Views result;
        result.count=unsigned(views.size());
        for (const auto& [_,view] : views) result.add(view);
        for (const auto& [_,output] : outputs) result.add(output);
        return result;
    }};
    if (eden) goo_runtime_observe(app.get(),&probe,DeviceProbe::sample,nullptr);
    Compositor paint(cache,Format::rgba8_unorm);
    std::vector<long> intervals;
    unsigned serial=1;
    for (unsigned count : {0,1,4,0}) {
        while (views.size()<count) views.try_emplace(unsigned(views.size()),cache);
        while (views.size()>count) views.erase(views.begin());
        for (const auto& [id,_] : outputs) paint.detach(id);
        outputs.clear();
        for (auto& [id,target] : views) outputs.try_emplace(id,cache);
        unsigned draws=0;
        auto before=control("resume");
        steady_clock::time_point start,last;
        for (unsigned i=0;i<128;++i) {
            auto tick=take(clock);
            auto now=steady_clock::now();
            if (!i) start=now;
            else intervals.push_back(duration_cast<microseconds>(now-last).count());
            last=now;
            check(tick.generation==1 && tick.serial==++serial,"out of order");
            if (i==127) check(clock.control("pause",before).status==200,"pause");
            stream.submit(cache,tick);
            for (auto& [id,target] : views) {
                if (id==3 && i && i!=127) continue;
                stream.draw(target,cameras.step(id,"orbit",id*120,0,0,id+1));
                paint.draw(*stream.gpu,target,outputs.at(id),id);
                ++draws;
            }
            cache.collect();
        }
        check(clock.read().completed==serial,"submission order");
        verify(*stream.gpu,cache,stream.last);
        if (eden && count) {
            const auto viewCount=text(goo_runtime_eval(app.get(),
                "(memory/residency (memory/capture eden) \"simulation\").at(0).views"));
            check(viewCount==std::to_string(count),"Eden view count");
            check(text(goo_runtime_eval(app.get(),
                "(memory/residency (memory/capture eden) \"simulation\").len"))=="4","missing sampled targets");
        }
        printf("scheduled views=%u ticks=128 cumulative=%u draws=%u rate=%.2f Hz GPU matched with composition\n",
               count,serial,draws,127/duration<double>(last-start).count());
    }
    std::sort(intervals.begin(),intervals.end());
    printf("delivery intervals us: p50=%ld p95=%ld max=%ld\n",intervals[intervals.size()/2],
           intervals[(intervals.size()*95-1)/100],intervals.back());
    auto old=clock.read();
    if (eden) {
        auto expect=[&](const char* expression,const char* expected) {
            auto result=text(goo_runtime_eval(app.get(),expression));
            printf("%s -> %s\n",expression,result.c_str());
            check(result==expected,"Eden clock reply");
        };
        expect("(shared/discover eden)","\"simulation, independent\"");
        expect("(shared/inspect eden \"simulation\").workers","4");
        expect("(ticker/read eden \"simulation\").completed","513");
        expect("(memory/residency (memory/capture eden) \"simulation\").at(0).revision","513");
        expect("(memory/residency (memory/capture eden) \"simulation\").at(0).views","0");
        expect("(memory/residency (memory/capture eden) \"simulation\").len","2");
        expect("(memory/compare eden \"simulation\" \"independent\").available","1");
        expect("(memory/trim eden \"simulation\" 1000000000)","0");
        expect("(memory/relieve eden (memory/capture eden) 0)","0");
        expect("(ticker/read eden \"simulation\").completed","513");
        expect("(shared/edit eden (shared/read eden \"simulation\") \"ack\" 514).status","403");
        expect("(shared/edit eden (shared/read eden \"simulation\") \"replace\" 0).status","200");
        expect("(shared/edit eden (shared/read eden \"simulation\") \"resume\" 0).status","200");
        expect("(ticker/read eden \"simulation\").generation","2");
        expect("(shared/edit eden (shared/read eden \"simulation\") \"pause\" 0).status","200");
    } else {
        control("replace");
        control("resume");
    }
    check(clock.control("resume",old).status==409,"revived obsolete owner");
    auto next=take(clock);
    if (!eden) control("pause");
    check(next.generation==2 && next.serial==1 && clock.submitted(first).status==409,"stale generation ack");
    auto obsolete=stream.last;
    stream.submit(cache,next);
    check(!stream.gpu->issue(obsolete) && !clock.take(12ms),"generation reuse or paused tick");
    verify(*stream.gpu,cache,stream.last);
    printf("replacement generation=2 serial=1 old ack and dispatch rejected, GPU matched\n");

    const char* stress=std::getenv("SHRINE_TICK_STRESS");
    if (!stress) return;
    const bool force=std::strcmp(stress,"force")==0;
    const bool collect=std::strcmp(stress,"control")!=0;
    check(force || !collect || std::strcmp(stress,"poll")==0,"stress mode must be control, poll or force");
    const char* repeat=std::getenv("SHRINE_VIEW_CYCLES");
    unsigned total=2048;
    if (repeat) {
        char* end=nullptr;
        auto rounds=std::strtoul(repeat,&end,10);
        check(rounds && rounds<=10000 && !*end,"view cycles must be 1..10000");
        total=128*unsigned(rounds);
    }
    auto position=cache.resolve(stream.last.version)->buffer.owner;
    unsigned draws=0;
    std::vector<long> requests;
    auto cycles=goo_runtime_drain_gc(app.get());
    intervals.clear();
    auto before=control("resume");
    steady_clock::time_point start,last;
    for (unsigned i=1;i<=total;++i) {
        auto tick=take(clock);
        auto now=steady_clock::now();
        if (i==1) start=now;
        else intervals.push_back(duration_cast<microseconds>(now-last).count());
        last=now;
        check(tick.generation==2 && tick.serial==i+1,"stress tick order");
        if (i==total) check(clock.control("pause",before).status==200,"stress pause");
        stream.submit(cache,tick);
        if (collect && i%32==1) {
            const auto requested=steady_clock::now();
            if (force) goo_runtime_collect(app.get());
            else goo_runtime_request_gc(app.get());
            requests.push_back(duration_cast<microseconds>(steady_clock::now()-requested).count());
        }
        if (repeat) {
            // Every cycle covers a detached producer, new view, resize,
            // multiple views and disposal while submissions are outstanding.
            const auto phase=(i-1)%128;
            if (phase==32 || phase==64 || phase==96) {
                for (const auto& [id,_] : outputs) paint.detach(id);
                outputs.clear();
                views.clear();
                for (unsigned id=0;id<(phase==32 ? 1u : phase==64 ? 4u : 0u);++id) {
                    views.try_emplace(id,cache,256u);
                    outputs.try_emplace(id,cache,phase==32 ? 384u : 256u);
                }
            }
            for (auto& [id,target] : views) {
                stream.draw(target,cameras.step(id,"orbit",i+id,0,0,id+1));
                paint.draw(*stream.gpu,target,outputs.at(id),id);
                ++draws;
            }
            cache.collect();
        }
        if (i%128==0) {
            verify(*stream.gpu,cache,stream.last);
            check(cache.resolve(stream.last.version)->buffer.owner==position,"producer reallocated");
            check(cache.collect()==0 && !probe.views().count,"view storage leak");
        }
    }
    check(!clock.read().pending && clock.read().completed==total+1,"undrained clock");
    auto completed=goo_runtime_drain_gc(app.get())-cycles;
    check(!collect || (completed>0 && (!force || completed>=requests.size())),"no collection progress");
    std::sort(requests.begin(),requests.end());
    std::sort(intervals.begin(),intervals.end());
    if (collect)
        printf("%s GC: %zu requests, %llu cycles, caller us p50=%ld p95=%ld max=%ld\n",
               force?"forced":"scheduled",requests.size(),(unsigned long long)completed,
               requests[requests.size()/2],requests[(requests.size()*95-1)/100],requests.back());
    else printf("GC control: no requests, %llu cycles\n",(unsigned long long)completed);
    auto percentile=[&](size_t p) { return intervals[(intervals.size()*p-1)/100]; };
    printf("stress: %u ticks, %u GPU checks, %u composed draws, %.3f Hz, intervals us p50=%ld p95=%ld p99=%ld max=%ld\n",
           total,total/128,draws,(total-1)/duration<double>(last-start).count(),
           percentile(50),percentile(95),percentile(99),intervals.back());
    if (eden)
        printf("Eden after measurement: %s\n",text(goo_runtime_eval(app.get(),
               "(shared/inspect eden \"simulation\").gc")).c_str());
}

int main(int argc,char** argv) {
    auto device=create_device({.timestamp_query_count=0}).device;
    if (!device) return 77;
    printf("%s\n",get_device_caps(device).device_name);
    try {
        exercise(device);
        scheduled(device,argc==2 && !std::strcmp(argv[1],"--eden"));
    }
    catch (const std::exception& e) {
        fprintf(stderr,"%s\n",e.what());
        destroy_device(device);
        return 1;
    }
    destroy_device(device);
}
