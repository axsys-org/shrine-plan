// Exercise the real Foil actor, publications and SDL handoff without a GPU.
#include "mesh.hpp"
#include <SDL3/SDL.h>
#include <cstring>
#include <stdexcept>
#include <vector>
#include <algorithm>
#include <iostream>

static void check(bool ok, const char* why) {
    if (!ok) throw std::runtime_error(why);
}

static void exercise(const std::string& mode) {
    using petafab::Upload;
    goo_plan::Models app;
    if (mode == "--repl") {
        app.mount("terrain", "", "");
        app.mount("independent", "", "");
        std::string line;
        while (std::getline(std::cin, line)) {
            auto result = app.evaluate(line);
            app.poll();
            std::cout << result << std::endl;
        }
        return;
    }
    if (mode == "--eden-check") {
        app.mount("terrain", "", "");
        check(app.evaluate("(shared/read eden \"terrain\").status") == "200", "Eden before first view");
    }
    if (mode.empty()) {
        auto absent = app.attach("missing", "", "missing-asset-for-mesh-check");
        app.poll();
        check(absent->send() == "unavailable" && !absent->draw(320, 240) && !absent->inspect(),
              "an unavailable asset has no actor or published frame");
    }
    auto attach = [&] { return app.attach("terrain", "", ""); };
    auto first = attach();
    auto second = attach();
    auto await = [&](goo_plan::Mesh& mesh, unsigned revision) {
        const auto deadline = SDL_GetTicks() + (mode == "--terminal" ? 60000 : 10000);
        for (;;) {
            SDL_Event event;
            check(SDL_GetTicks() < deadline, "missing wake");
            if (!SDL_WaitEventTimeout(&event, 1000)) continue;
            if (event.type == app.inspectionWake()) { app.inspect(); continue; }
            if (event.type != app.wake) continue;
            mesh.send();
            auto view = mesh.draw(742, 628);
            if (view && view->revision == revision) return view;
        }
    };
    const auto a = await(*first, 1);
    const auto b = second->draw(742, 628);
    check(a && b && a->vertices == 100489 && a->instance == b->instance && a->points == b->points &&
          a->indices == b->indices && a->root != b->root, "views need one bank and separate roots");
    const auto instance = a->instance;
    const auto bank = a->points;
    std::vector<float> original(4 * a->vertices);
    const size_t bytes = original.size() * sizeof(float);
    std::memcpy(original.data(), bank, bytes);
    if (mode == "--terminal") {
        await(*first, 2);
        check(second->send().find(",380,") != std::string::npos, "terminal edit missing in peer");
        SDL_Log("Eden terminal delivered the patch to both Goo views");
        return;
    }
    if (mode == "--eden-check") {
        auto peer = app.attach("independent", "", "");
        const auto other = await(*peer, 1);
        auto eval = [&](const std::string& line) {
            auto value = app.evaluate(line);
            SDL_Log("%s -> %s", line.c_str(), value.c_str());
            return value;
        };
        check(eval("(shared/discover eden)") == "\"terrain, independent\"", "discovery");
        check(eval("(shared/jobs eden).len") == "2", "two model ports, independent of camera count");
        check(eval("(shared/jobs eden).at(0).address") == "\"terrain\"" &&
              std::stoull(eval("(shared/jobs eden).at(0).completed")) > 0, "missing model replies");
        const auto id = eval("(shared/inspect eden \"terrain\").id");
        check(!id.empty() && id != eval("(shared/inspect eden \"independent\").id"), "different actors");
        check(eval("(shared/inspect eden \"terrain\").workers") == "4" &&
              eval("(shared/inspect eden \"independent\").threads") == "4", "shared worker pool");
        check(eval("(shared/read eden \"terrain\").revision") == "1", "initial revision");
        check(eval("(memory/capture eden).actors.len") == "2", "capture missed a binding");
        check(std::stoull(eval("(memory/capture eden).observer.id")) != std::stoull(id), "observer counted as terrain");
        check(std::stoull(eval("(memory/capture eden).gc.capacity_bytes")) > 0, "store counters unavailable");
        check(eval("(memory/capture eden).resources.len") == "2", "one host bank per model");
        check(eval("(memory/residency (memory/capture eden) \"terrain\").at(0).views") == "2",
              "views double-counted shared geometry");
        check(eval("(memory/owners (memory/capture eden) " + std::to_string(instance) + ").at(0).id") == id,
              "wrong owner");
        check(std::stoull(eval("(memory/explain eden \"terrain\").reachable")) > 0, "missing terrain roots");
        check(eval("(memory/compare eden \"terrain\" \"independent\").available") == "1", "pair trace failed");
        check(eval("(memory/causes (memory/compare eden \"terrain\" \"independent\")).replies") == "0",
              "completed callback still retains the opening mesh");
        auto monitor = [&](const char* cmd, unsigned key) {
            const auto previous = app.sequence;
            check(app.request("", cmd, key, 0, 0), "observer busy");
            check(!app.request("", "sample", 0, 0, 0), "queued redundant sample");
            const auto deadline = SDL_GetTicks() + 15000;
            while (app.sequence == previous && SDL_GetTicks() < deadline) {
                app.inspect();
                app.poll();
                SDL_Delay(1);
            }
            check(app.sequence == previous + 1, "observer timeout");
            SDL_Log("memory %s -> %s", cmd, app.latest.c_str());
            return app.latest;
        };
        const auto sample = monitor("sample", 0);
        const auto start = sample.find(',', sample.rfind(';'));
        check(start != std::string::npos, "missing observer");
        const auto observer = std::stoul(sample.substr(start + 1));
        check(monitor("trace", observer).find(";1," + std::to_string(observer) + ",") != std::string::npos,
              "inspector cannot trace itself");
        check(monitor("trace", std::stoul(id)).find(";1," + id + ",") != std::string::npos, "observer trace");
        check(monitor("trim", 0).find(";gone;") != std::string::npos, "stale observer request accepted");
        check(eval("(shared/discover eden)") == "\"terrain, independent\"", "observer leaked into survey");
        check(eval("(memory/trim eden \"terrain\" 1000000000)") == "0", "unnecessary trim");
        // Control the last-reader boundary in this GPU-independent test.
        struct Bank { uint64_t instance; petafab::MeshResidency status; };
        Bank bankState{instance, {4096, 1, true}};
        app.observe(&bankState, [](void* context, uint64_t key, uint64_t evict) {
            auto& bank = *static_cast<Bank*>(context);
            if (bank.instance != key) return petafab::MeshResidency{};
            auto old = bank.status;
            if (!evict) return old;
            if (old.pending || old.revision != evict) return petafab::MeshResidency{};
            bank.status = {};
            return old;
        });
        auto stale = [&](uint64_t key, uint64_t rev) {
            return eval("(memory/evict eden (memory/resource \"terrain\" \"device\" " + std::to_string(key) +
                        " " + std::to_string(rev) + " 4096 0 ./true ./false))");
        };
        bankState.status.pending = false;
        check(stale(instance, 1) == "0", "reacquired bank evicted");
        bankState.status.pending = true;
        check(eval("(memory/reclaimable (memory/capture eden))") == "0", "active bank");
        first->send("height", 371);
        check(eval("(shared/read eden \"terrain\").projection").find(",371,") != std::string::npos,
              "Eden did not observe Goo");
        check(eval("(shared/edit eden (shared/snapshot \"terrain\" 1 1 \"\" 200) \"height\" 399).status") == "409",
              "stale Eden revision");
        check(eval("(shared/edit eden (shared/read eden \"terrain\") \"height\" 380).status") == "200", "Eden edit");
        app.collect(); // The other direction must survive an unread publication.
        check(second->send().find(",380,") != std::string::npos &&
              second->draw(400,400)->revision == 3 && b->changed == 1, "Goo did not apply Eden's patch");
        check(first->draw(400,400)->revision == 3 && other->revision == 1, "leaked edit");
        check(!std::memcmp(original.data(),other->points,bytes), "independent bank changed");
        first->send("undo");
        check(eval("(shared/read eden \"terrain\").projection").find(",371,") != std::string::npos, "Goo undo");
        first.reset();
        second.reset();
        check(eval("(memory/residency (memory/capture eden) \"terrain\").at(0).views") == "0",
              "detached views");
        check(eval("(memory/reclaimable (memory/capture eden))") == "0", "pending GPU work");
        check(stale(instance, 1) == "0", "in-flight bank evicted");
        bankState.status.pending = false;
        check(stale(instance + 1, 1) == "0" && stale(instance, 2) == "0", "stale eviction accepted");
        check(eval("(memory/reclaimable (memory/capture eden))") == "4096", "idle GPU bank");
        check(eval("(memory/diff (memory/capture eden) (memory/capture eden)).after.reclaimable") == "4096",
              "report comparison");
        check(eval("(memory/relieve eden (memory/capture eden) 4096)") == "0", "evicted within budget");
        check(eval("(memory/relieve eden (memory/capture eden) 4095)") == "4096", "missed idle bank");
        check(stale(instance, 1) == "0", "duplicate retirement");
        check(eval("(memory/residency (memory/capture eden) \"terrain\").len") == "1", "eviction");
        app.observe(nullptr, nullptr);
        check(eval("(shared/edit eden (shared/read eden \"terrain\") \"height\" 355).status") == "200", "headless edit");
        app.collect();
        auto back = attach();
        check(back->send().find(",355,") != std::string::npos && back->draw(400,400)->instance == instance &&
              eval("(shared/inspect eden \"terrain\").id") == id, "reattach replaced actor");
        check(eval("(shared/edit eden (shared/read eden \"terrain\") \"undo\" 0).status") == "200", "undo");
        check(back->send().find(",371,") != std::string::npos, "undo did not reach view");
        check(eval("(shared/edit eden (shared/read eden \"terrain\") \"radius\" 65).status") == "422", "bounds");
        back->send("pick", 50245);
        check(eval("(shared/edit eden (shared/read eden \"terrain\") \"height\" 399).status") == "409", "capture");
        back->send("cancel");
        back->send("radius",64);
        const auto prior = back->draw(742,628);
        std::memcpy(original.data(),prior->points,bytes);
        const unsigned changed = prior->revision + 1;
        back->send("pick",50245);
        back->send("end",47,1);
        check(await(*back,changed)->changed > 10000, "missing large brush edit");
        check(eval("(shared/edit eden (shared/snapshot \"terrain\" 1 1 \"\" 200) \"discard\" 0).status") == "409",
              "stale cache discard");
        auto retained = [&] { return std::stoull(eval("(memory/explain eden \"terrain\").reachable")); };
        const auto cached = retained();
        check(eval("(shared/edit eden (shared/read eden \"terrain\") \"discard\" 0).status") == "204",
              "missed speculative inverse");
        eval("(memory/trim eden \"terrain\" 0)");
        check(retained() < cached, "discard still roots the speculative inverse");
        check(eval("(shared/edit eden (shared/read eden \"terrain\") \"discard\" 0).status") == "304",
              "duplicate inverse");
        app.collect();
        back->send("undo");
        check(!std::memcmp(original.data(),back->draw(742,628)->points,bytes), "trim lost undo history");
        return;
    }
    auto equalCamera = [&] {
        first->draw(742,628);
        second->draw(742,628);
        return !std::memcmp(a->root,b->root,a->root_bytes);
    };
    check(equalCamera(), "initial cameras differ");
    first->send("anchor");
    first->send("orbit",30,1);
    check(!equalCamera(), "orbit leaked into peer");
    second->send("anchor");
    second->send("orbit",30,1);
    check(equalCamera() && b->update(instance,1) == Upload::none, "independent orbit changed geometry");

    // Put actual traffic through a second mailbox while settling the brush.
    auto distinct = app.attach("independent","","");
    const auto e = await(*distinct,1);
    check(e->instance != instance && e->points != bank && e->update(instance,1) == Upload::full,
          "identity collision across bindings");
    const auto before = first->send("radius",64);
    first->send("pick",a->vertices/2+2);
    check(first->send().starts_with("50245,") && second->send().starts_with("50244,"), "selection leaked");
    first->send("move",42,1);
    second->send("end",2,1);
    check(first->draw(742,628)->revision == 1, "peer committed captured stroke");
    first->send("end",47,1);
    second->send("anchor");
    std::vector<Uint64> samples, edits;
    auto deadline = SDL_GetTicks() + 5000;
    while (second->draw(742,628)->revision == 1 && SDL_GetTicks() < deadline) {
        unsigned char previous[512];
        check(b->root_bytes <= sizeof previous, "root too big");
        std::memcpy(previous,b->root,b->root_bytes);
        const auto start = SDL_GetTicksNS();
        second->send("orbit",unsigned(samples.size()+1),0);
        auto next = second->draw(742,628);
        const auto elapsed = SDL_GetTicksNS() - start;
        if (next->revision != 1) break;
        check(std::memcmp(previous,next->root,next->root_bytes), "orbit stalled while editing");
        samples.push_back(elapsed);
        const auto startEdit = SDL_GetTicksNS();
        distinct->send("height", 360 + samples.size()%2);
        check(distinct->draw(400,400)->revision == 1+samples.size(), "unrelated edit lost");
        edits.push_back(SDL_GetTicksNS()-startEdit);
        if (samples.size() == 3) app.collect();
        const auto now = SDL_GetTicksNS();
        if (now < start+4166667) SDL_DelayNS(start+4166667-now);
    }
    check(!samples.empty(), "no overlapping camera samples");
    std::sort(samples.begin(),samples.end());
    SDL_Log("orbit during release: %zu samples p95=%llu ns max=%llu ns",samples.size(),
            (unsigned long long)samples[(samples.size()*95-1)/100],(unsigned long long)samples.back());
    std::sort(edits.begin(),edits.end());
    SDL_Log("independent edits during release: %zu p95=%llu ns max=%llu ns",edits.size(),
            (unsigned long long)edits[(edits.size()*95-1)/100],(unsigned long long)edits.back());
    first.reset();
    check(b->revision == 2, "missing settled publication");
    check(b->changed > 10000 && b->update(instance,1) == Upload::patch &&
          std::memcmp(original.data(),bank,bytes), "missing brush commit");
    check(second->inspect() && second->draw(742,628)->revision == 2, "inspection changed geometry");
    check(second->send("undo") == before && second->draw(742,628)->revision == 3 &&
          !std::memcmp(original.data(),bank,bytes), "undo did not restore every vertex");
    const auto edited = second->send("height",380);
    check(second->draw(742,628)->revision == 4 && b->changed == 1, "stale disk on point edit");
    auto third = attach();
    const auto c = third->draw(384,450);
    check(c && c->instance == instance && c->points == bank && c->revision == 4 && third->send() == edited &&
          c->update(0,0) == Upload::full && c->update(instance,2) == Upload::full, "late attach or revision gap");
    third->send("undo");
    check(second->draw(742,628)->revision == 5 && b->changed == 1 &&
          !std::memcmp(original.data(),bank,bytes), "undo from new view failed");
    third->send("pick",c->vertices/2+1);
    third.reset();
    second->send("height",380);
    check(second->draw(742,628)->revision == 6, "detaching left capture active");
    second.reset();

    auto resumed = attach();
    const auto d = resumed->draw(400,400);
    check(d && d->points == bank && d->instance == instance && d->revision == 6, "last detach destroyed model");
    if (SDL_getenv("PETAFAB_ORBIT_STRESS")) {
        auto peer = attach();
        auto image = peer->draw(742,628);
        samples.clear();
        unsigned late = 0;
        for (unsigned stroke=0;stroke<32;++stroke) {
            peer->send("anchor");
            resumed->send("pick",d->vertices/2+2);
            resumed->send("end",35,1);
            const auto start = SDL_GetTicksNS();
            for (unsigned i=1; image->revision==6+stroke*2; ++i) {
                const auto at = SDL_GetTicksNS();
                check(at-start<5000000000,"actor stalled");
                peer->send("orbit",i,0);
                peer->draw(742,628);
                const auto cost = SDL_GetTicksNS()-at;
                samples.push_back(cost);
                late += cost > 4166667;
                const auto due = start+i*1000000000ULL/240;
                const auto now = SDL_GetTicksNS();
                if (due>now) SDL_DelayNS(due-now);
            }
            check(image->revision==7+stroke*2 && image->changed>10000,"missing wide patch");
            resumed->send("undo");
            check(peer->draw(742,628)->revision==8+stroke*2,"missing inverse");
        }
        std::sort(samples.begin(),samples.end());
        SDL_Log("32 commits: %zu orbit updates, %u late, p95=%llu ns max=%llu ns", samples.size(),late,
                (unsigned long long)samples[(samples.size()*95-1)/100],(unsigned long long)samples.back());
    }
    const auto expected = resumed->draw(400,400)->revision+1;
    resumed->send("pick",d->vertices/2+1);
    resumed->send("end",47,1);
    const auto aCount = d->vertices;
    resumed.reset();
    auto survivor = attach();
    await(*survivor,expected);
    survivor->send("pick",aCount/2+1);
    survivor->send("end",35,1);
    // Destroy the application with a worker reply in flight.
}

int main(int argc, char **argv) {
    check(SDL_Init(SDL_INIT_EVENTS), "SDL events");
    exercise(argc == 2 ? argv[1] : "");
    SDL_Quit();
}
