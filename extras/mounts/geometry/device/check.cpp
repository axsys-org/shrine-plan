// Headless contract test. The fixture exposes one update counter in the
// first word of each record. All simulation and rendering laws live in Foil.
#include "scheduled.hpp"
#ifdef LIVE_SHADER
#include "reload.hpp"
#endif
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

#if defined(LIVE_SHADER)
// Use the same asynchronous publication and PSO installation as scene-live.
// Readbacks and synchronous Eden evaluations make this a correctness test.
static void reload(Device* device,bool mesh,const char* const* edits=nullptr,bool evolving=false,const char* relocate=nullptr) {
    using namespace std::chrono;
    check(SDL_Init(SDL_INIT_EVENTS),SDL_GetError());
    Residency cache(device);
    auto app=open_runtime();
    Scheduled stream(app.get(),"simulation",240,mesh);
    LiveShader draw,shader,post;
    attach(draw,device,app.get(),mesh?"program.mesh":"program.vertex",Format::rgba8_unorm);
    attach(shader,device,app.get(),"program.compute",Format::undefined,&draw);
    attach(post,device,app.get(),"composite.vertex",Format::rgba8_unorm);
    auto eval=[&](const char* expr) {
        auto result=text(goo_runtime_eval(app.get(),expr));
        fprintf(stderr,"%s -> %s\n",expr,result.c_str());
        return result;
    };
    auto& clock=stream.clock;
    auto run=clock.control("resume",clock.read());
    Kernel cameras(camera::bundle,sizeof(camera::bundle),camera::hash);
    Target left(cache,256u),right(cache,256u);
    auto frame=[&] {
        auto tick=clock.take(3s);
        check(tick && tick->serial==stream.last.version.revision+1,"lost or duplicate tick");
        stream.submit(cache,*tick);
        stream.draw(left,cameras.step(0,"read"));
        stream.draw(right,cameras.step(1,"read",0,0,1350000));
        cache.collect();
        SDL_FlushEvent(shader.event);
    };
    frame();
    auto* bank=cache.resolve(stream.last.version);
    const auto address=bank->buffer.owner;
    auto positions=[&] { return stream.gpu->read(*bank,uint64(stream.last.count)*stream.last.stride); };
    auto same=[](const auto& a,const auto& b) {
        for (size_t i=0;i<a.size();i+=16)
            if (memcmp(&a[i+4],&b[i+4],4) || memcmp(&a[i+12],&b[i+12],4)) return false;
        return true;
    };
    auto status=[&]{ return eval("(shared/read eden live/spiral.name).projection"); };
    auto change=[&](const char* expr,bool success) {
        check(eval(expr)=="202","Eden edit rejected");
        auto before=shader.installed;
        auto deadline=steady_clock::now()+10s;
        while (steady_clock::now()<deadline) {
            frame();
            if (stream.gpu->update(shader)) break;
            if (!success && stream.last.version.revision%25==0 && status().find("failed")!=std::string::npos) break;
        }
        check(steady_clock::now()<deadline && shader.installed==before+success,"unexpected replacement");
        frame();
        verify(*stream.gpu,cache,stream.last);
        check(cache.resolve(stream.last.version)->buffer.owner==address,"reallocated bank");
    };
    change("(live/motion eden \"0.0\").status",true);
    auto stopped=positions();
    check(eval("(live/replace eden (shared/read eden live/spiral.name).set_revision(0) live/spiral.source).status")=="409",
          "stale shader revision accepted");
    check(eval("(live/replace eden (shared/read eden live/spiral.name).set_slot(0) live/spiral.source).status")=="409",
          "stale shader binding accepted");
    check(eval("(live/replace eden (shared/read eden live/spiral.name) \"\").status")=="422",
          "empty shader accepted");
    change("(live/motion eden \"noSuchValue\").status",false);
    check(same(stopped,positions()),"failed replacement changed motion");
    // Valid Slang, incompatible Root layout.
    change("(live/replace eden (shared/read eden live/spiral.name) "
           "(str/cat_all [\"#define pad pad[8]\" str/nl live/spiral.source])).status",false);
    check(same(stopped,positions()),"layout change reached the GPU");
    change("(live/reset eden live/spiral).status",true);
    check(!same(stopped,positions()),"motion did not resume");
    if (const char* cycles=std::getenv("SHRINE_SHADER_CYCLES")) {
        char* end=nullptr;
        auto count=std::strtoul(cycles,&end,10);
        check(count && count<=10000 && !*end,"shader cycles must be 1..10000");
        auto retained=[&] {
            goo_runtime_collect(app.get());
            return eval("(memory/explain eden live/spiral.name).exclusive");
        };
        auto initial=retained();
        check(!initial.empty() && initial.find_first_not_of("0123456789")==std::string::npos
              && initial!="0","unavailable shader actor retention");
        for (unsigned i=0;i<count;++i) {
            change("(live/motion eden \"0.0\").status",true);
            change("(live/reset eden live/spiral).status",true);
        }
        check(retained()==initial,"shader actor retention changed");
    }
    check(clock.control("pause",run).status==200,"pause");
    Target output(cache,256u);
    Compositor overlay(cache,Format::rgba8_unorm);
    auto image=[&] {
        stream.draw(left,cameras.step(0,"read"));
        overlay.draw(*stream.gpu,left,output);
        return stream.gpu->read(output.surface,256*256*4);
    };
    auto original=image();
    auto swap=[&](std::string expr,bool layer) {
        check(eval(("("+expr+").status").c_str())=="202","draw edit rejected");
        auto end=steady_clock::now()+10s;
        while (!(layer ? overlay.update(post) : stream.gpu->update_draw(draw))) {
            check(steady_clock::now()<end,"draw replacement timeout");
            SDL_Delay(1);
        }
        return image();
    };
    std::string key=mesh?"live/mesh":"live/points";
    check(swap("live/define eden "+key+" \"LIVE_SCALE\" \"0.55\"",false)!=original,"unchanged draw");
    check(swap("live/reset eden "+key,false)==original,"draw reset");
    check(swap("live/define eden live/composite \"LIVE_TINT\" \"0.2\"",true)!=original,"unchanged composite");
    check(swap("live/reset eden live/composite",true)==original,"composite reset");
    verify(*stream.gpu,cache,stream.last);
    check(cache.resolve(stream.last.version)->buffer.owner==address,"draw reallocated bank");
    if (edits) {
        // Generic append/remove proof. The caller supplies both Eden edits.
        auto snapshot=[&](const char* label) {
            const auto& p=stream.last;
            auto* storage=cache.resolve(p.version);
            check(storage && storage->buffer.range.size==uint64(p.count)*p.stride,"bank extent");
            auto bytes=stream.gpu->read(*storage,storage->buffer.range.size);
            std::ofstream out(std::string(label)+".bin",std::ios::binary);
            out.write(reinterpret_cast<const char*>(bytes.data()),bytes.size());
            check(bool(out),"write snapshot");
            for (size_t j=0;j<storage->owned.size();++j) {
                auto& heap=storage->owned[j];
                auto data=stream.gpu->read(*storage,heap.range.size,&heap);
                std::ofstream part(std::string(label)+"."+std::to_string(j)+".bin",std::ios::binary);
                part.write(reinterpret_cast<const char*>(&heap.range.gpu),sizeof(void*));
                part.write(reinterpret_cast<const char*>(data.data()),data.size());
                check(bool(part),"write allocation snapshot");
            }
            return bytes;
        };
        auto views=[&](const char* a,const char* b) {
            stream.draw(left,cameras.step(0,"read"));
            stream.draw(right,cameras.step(1,"read"));
            return std::pair{pixels(*stream.gpu,left,a),pixels(*stream.gpu,right,b)};
        };
        const bool inPlace=relocate && !std::strcmp(edits[3],"--write");
        auto migrate=[&](const char* expression,bool write=false) {
            auto prior=stream.last;
            auto next=prior.version;
            if (!write) ++next.generation;
            auto before=stream.gpu->usage(prior);
            auto counter=[&](const char* field) {
                auto expr=std::string("(live/inspect eden live/spiral).active.usage.")+field;
                return std::stoull(eval(expr.c_str()));
            };
            auto compiles=write?counter("compiles"):0,builds=write?counter("builds"):0;
            // Leave an old draw waiting on a real queue dependency during
            // installation. Force both collectors before letting it run.
            auto* storage=cache.resolve(prior.version);
            auto root=storage->buffer.range.gpu;
            auto bytes=storage->bytes();
            auto count=storage->owned.size();
            std::vector<const void*> owners;
            for (const auto& heap:storage->owned) owners.push_back(heap.range.gpu);
            std::vector<byte> reference;
            if (count) {
                stream.draw(left,cameras.step(0,"read"));
                reference=stream.gpu->read(left.surface,uint64(left.side)*left.side*4);
            }
            check(eval(expression)=="202","edit request");
            auto* gate=count?create_timeline_semaphore(device):nullptr;
            check(!count || gate,"migration gate");
            try {
                if (gate) {
                    cache.wait(storage->last);
                    check(cache.collect()==0,"undrained storage before migration");
                    auto packet=stream.sim.request(mesh?"mesh":"draw",prior.version.generation,
                                                   prior.version.revision,cameras.step(0,"read"));
                    check(packet && stream.gpu->issue(*packet,&left,{gate,1}),"gated draw");
                }
                auto submitted=storage->last;
                auto end=steady_clock::now()+10s;
                while (!stream.update(shader)) {
                    stream.gpu->update_draw(draw);
                    check(steady_clock::now()<end,"migration timed out");
                    SDL_Delay(1);
                }
                if (gate) {
                    goo_runtime_collect(app.get());
                    if (write) {
                        check(cache.resolve(next)==storage && storage->buffer.range.gpu==root &&
                              storage->last==submitted+1 && storage->owned.size()==owners.size() &&
                              cache.collect()==0,"write replaced storage");
                        for (size_t j=0;j<owners.size();++j)
                            check(owners[j]==storage->owned[j].range.gpu,"write moved an allocation");
                    } else {
                        size_t retained=0;
                        for (const auto& heap:cache.resolve(next)->owned)
                            if (std::find(owners.begin(),owners.end(),heap.range.gpu)!=owners.end()) {
                                bytes-=heap.range.size;
                                ++retained;
                            }
                        check(cache.collect()==1 && cache.deferred().waiting.bytes==bytes,"early graph release");
                        printf("GC with blocked draw: %zu retained, %zu retired + root, %llu bytes pending\n",
                               retained,count-retained,(unsigned long long)bytes);
                    }
                }
            } catch (...) {
                if (gate) { signal_timeline({gate,1}); wait_idle(device); destroy_timeline_semaphore(gate); }
                throw;
            }
            if (gate) {
                signal_timeline({gate,1});
                auto pixels=stream.gpu->read(left.surface,reference.size());
                destroy_timeline_semaphore(gate);
                check(reference==pixels,"blocked reader changed after GC");
            }
            if (write) {
                auto after=stream.gpu->usage(stream.last);
                check(after.writes==before.writes+1 && after.transferred==before.transferred+4 &&
                      after.last_bytes==4 && before.migrations==after.migrations &&
                      before.heaps==after.heaps && before.reserved==after.reserved &&
                      before.root_bytes==after.root_bytes && before.node_bytes==after.node_bytes,
                      "unexpected write traffic");
                check(counter("writes")==after.writes && counter("last_bytes")==after.last_bytes &&
                      counter("transferred")==after.transferred && counter("compiles")==compiles &&
                      counter("builds")==builds,"unexpected compiler activity or missing write");
                printf("In-place edit: %llu bytes, %llu nodes, %llu backing heap(s), unchanged addresses, blocked draw preserved\n",
                       (unsigned long long)after.last_bytes,(unsigned long long)after.nodes,(unsigned long long)after.heaps);
                return;
            }
            check(!cache.resolve(prior.version) && !stream.gpu->issue(prior) &&
                  cache.resolve(next) && stream.last.count==prior.count,"migration generation fence");
            verify(*stream.gpu,cache,stream.last);
            // The readback completed the transfer. Free the old bank before testing readers.
            check(cache.collect()==0,"migration still owns retired storage");
            goo_runtime_collect(app.get());
        };
        const auto prior=stream.last;
        auto old=snapshot("old");
        auto images=views("left.ppm","right.ppm");
        migrate(edits[0]);
        auto changed=snapshot("changed");
        const auto stride=stream.last.stride;
        check(stride>prior.stride,"expected a field extension");
        for (size_t i=0;i<prior.count;++i)
            check(!memcmp(old.data()+i*prior.stride,changed.data()+i*stride,prior.stride),"record prefix changed");
        auto colors=views("left-new.ppm","right-new.ppm");
        check(colors.first!=images.first && colors.second!=images.second,"one camera missed migrated data");
        eval(edits[2]);
        // An optional inverse edit changes data without changing pipeline layout.
        auto edit=[&](bool reverse) {
            auto a=shader.installed,b=draw.installed;
            const char* inverse=edits[5]; // argv terminator for a layer-only round trip
            migrate(reverse?(inverse?inverse:edits[0]):relocate,inPlace);
            if (inverse) check(a==shader.installed && b==draw.installed,"data edit replaced a pipeline");
        };
        if (relocate) {
            edit(false);
            snapshot("moved");
            eval(edits[2]);
            auto moved=views("left-moved.ppm","right-moved.ppm");
            check(moved.first!=colors.first && moved.second!=colors.second,"unchanged second layer");
            edit(true);
            snapshot("returned");
            check(views("left-return.ppm","right-return.ppm")==colors,"relocated output changed");
        }
        migrate(edits[1]);
        check(snapshot("restored")==old && views("left-back.ppm","right-back.ppm")==images,"round trip");
        check(clock.control("resume",clock.read()).status==200,"resume after migration");
        for (int i=0;i<32;++i) frame();
        verify(*stream.gpu,cache,stream.last);
        check(clock.control("pause",clock.read()).status==200,"stop after migration");
        if (clock.read().pending) frame();
        migrate(edits[0]);
        auto checkExtension=[&](const char* label) {
            auto now=snapshot(label);
            check(now.size()==changed.size(),"replacement lost stride");
            // Dynamic fields and alignment padding are checked from the typed readbacks.
            if (!evolving) for (size_t i=0;i<prior.count;++i) {
                size_t offset=i*stride+prior.stride;
                check(!memcmp(now.data()+offset,changed.data()+offset,stride-prior.stride),"unstable extension");
            }
            verify(*stream.gpu,cache,stream.last);
        };
        auto advance=[&] {
            check(clock.control("resume",clock.read()).status==200,"resume extended bank");
            for (int i=0;i<32;++i) frame();
            check(clock.control("pause",clock.read()).status==200,"pause extended bank");
            if (clock.read().pending) frame();
        };
        if (relocate) {
            if (!cache.resolve(stream.last.version)->owned.empty()) snapshot("seed");
            edit(false);
            advance();
            snapshot("moved-advanced");
            verify(*stream.gpu,cache,stream.last);
            if (!inPlace) edit(true);
        }
        advance();
        checkExtension("advanced");
        check(clock.control("replace",clock.read()).status==200,"replace producer");
        check(clock.control("resume",clock.read()).status==200,"start replacement");
        auto first=clock.take(3s);
        check(first && first->serial==1,"lost first tick");
        check(clock.control("pause",clock.read()).status==200,"pause replacement");
        stream.submit(cache,*first);
        checkExtension("fresh");
        if (inPlace) {
            // Exercise a real edit while simulation and both readers are active.
            auto writes=stream.gpu->write_count();
            auto generation=stream.last.version.generation;
            check(clock.control("resume",clock.read()).status==200,"resume for live write");
            frame();
            check(eval(edits[5])=="202","running write rejected");
            auto deadline=steady_clock::now()+10s;
            do {
                frame();
                check(steady_clock::now()<deadline,"running write timeout");
            } while (!stream.update(shader));
            frame();
            check(generation==stream.last.version.generation && stream.gpu->write_count()==writes+1,
                  "running write changed the generation");
            check(clock.control("pause",clock.read()).status==200,"stop after live write");
            if (clock.read().pending) frame();
            checkExtension("fresh-advanced");
        } else if (relocate) { advance(); checkExtension("fresh-advanced"); }
        migrate(edits[1]);
        check(cache.page_count()==0,"empty graph page retained");
        printf("Verified %u records at tick %llu: %u -> %u -> %u bytes, both views changed and reset, 32 ticks per layout and fresh producer\n",
               prior.count,(unsigned long long)prior.version.revision,prior.stride,stride,stream.last.stride);
    }
    wait_idle(device);
    shader.drain(); draw.drain(); post.drain();
    check(shader.released==shader.installed && draw.released==draw.installed && post.released==post.installed,
          "old pipeline leak");
    printf("Eden live compute: %llu ticks, two cameras, shared resource, GPU counters and motion verified\n",
           (unsigned long long)stream.last.version.revision);
}
#endif
int main(int argc,char** argv) {
    auto device=create_device({.timestamp_query_count=0}).device;
    if (!device) return 77;
    printf("%s\n",get_device_caps(device).device_name);
    try {
#ifdef LIVE_SHADER
        const char* relocate=((argc==7 || argc==8) && !std::strcmp(argv[5],"--relocate")) ||
                             (argc==8 && !std::strcmp(argv[5],"--write")) ? argv[6] : nullptr;
        bool evolving=relocate || (argc==6 && !std::strcmp(argv[5],"--evolving"));
        if ((argc==5 || evolving) && !std::strcmp(argv[1],"--overlay")) reload(device,false,argv+2,evolving,relocate);
        else if ((argc==5 || evolving) && !std::strcmp(argv[1],"--overlay-mesh")) reload(device,true,argv+2,evolving,relocate);
        else if (argc==2 && !std::strcmp(argv[1],"--reload")) reload(device,false);
        else if (argc==2 && !std::strcmp(argv[1],"--reload-mesh")) reload(device,true);
        else
#endif
        {
            exercise(device);
            scheduled(device,argc==2 && !std::strcmp(argv[1],"--eden"));
        }
    }
    catch (const std::exception& e) {
        fprintf(stderr,"%s\n",e.what());
        destroy_device(device);
        return 1;
    }
    destroy_device(device);
}
