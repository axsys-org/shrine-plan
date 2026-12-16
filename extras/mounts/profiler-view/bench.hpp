#pragma once
namespace inspector {
struct Distribution {
    std::vector<uint64_t> ns;
    void print(const char *label) {
        std::sort(ns.begin(), ns.end());
        auto q = [&](size_t p) { return ns[(ns.size()*p+99)/100-1]/1000.; };
        fprintf(stderr,"%s n=%zu p50=%.2f p95=%.2f p99=%.2f max=%.2f us\n",
                label,ns.size(),q(50),q(95),q(99),q(100));
    }
};

// Separate unpaced event costs from the paced, two-swapchain test. Feed the
// same preview operation as the editor without synthesizing OS input.
static bool benchmark(Editor &scene, Renderer &renderer, Window &monitor) {
    auto &rec=scene.recorder;
    constexpr unsigned id=62631, warm=64, measured=2048;
    if (!scene.transition(Select,id)) return false;
    Distribution bare, measuredStep, record, total, view, editor, paired;
    for (unsigned i=0; i<warm+measured; ++i) {
        const auto run = [&](bool observe) {
            rec.enabled=observe;
            const auto start=now_ns();
            auto result=scene.evaluate(Preview,id,(2*i+observe)%769);
            const auto end=now_ns();
            if (!result || !override_vertex(result) || upload_vertex(result) ||
                !scene.receive(Preview,result,0,0)) return false;
            const auto done=now_ns();
            if (i>=warm) {
                (observe ? measuredStep : bare).ns.push_back(end-start);
                if (observe) {
                    record.ns.push_back(done-end);
                    total.ns.push_back(done-start);
                }
            }
            return true;
        };
        if (!run(i%2) || !run(!(i%2))) return false;
    }
    rec.enabled=true;
    if (rec.sequence!=1+warm+measured) return false;
    bare.print("preview_unmetered");
    measuredStep.print("preview_metered");
    record.print("apply_and_record");
    total.print("preview_through_record");
    uint64_t start=0, deadline=0;
    unsigned shown=0, late=0;
    for (unsigned i=0; i<warm+measured; ++i) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type==SDL_EVENT_QUIT || event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED) return false;
            if (event.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
                if (SDL_GetWindowFromEvent(&event)==monitor.window.get()) {
                    if (!monitor.resize()) return false;
                } else renderer.native.extent={unsigned(event.window.data1),unsigned(event.window.data2)};
            }
        }
        const auto begin=now_ns();
        if (!i || i==warm) deadline=begin;
        if (i==warm) start=begin;
        bool redraw=true;
        if (!scene.transition(Preview,id,i%769) || !renderer.draw(scene,redraw) || redraw) return false;
        const auto submitted=now_ns();
        const bool sample=i%4==3;
        if (sample) {
            const auto last=monitor.last.value;
            if (!monitor.draw() || monitor.last.value!=last+1) return false;
        }
        const auto end=now_ns();
        if (i>=warm) {
            editor.ns.push_back(submitted-begin);
            if (sample) {
                ++shown;
                view.ns.push_back(end-submitted);
                paired.ns.push_back(end-begin);
            }
            late += end-begin>4166666;
        }
        // Anchor the next tick to the schedule so sleep overshoot cannot
        // accumulate. A late submission starts a fresh interval.
        deadline+=4166667;
        if (end<deadline) std::this_thread::sleep_for(std::chrono::nanoseconds(deadline-end));
        else deadline=end;
    }
    const auto elapsed=now_ns()-start;
    editor.print("editor_submit");
    view.print("profiler_submit");
    paired.print("both_submit");
    fprintf(stderr,"paced previews=%u inspector=%u late=%u rate=%.2f sequence=%lu\n",
            measured,shown,late,measured*1e9/elapsed,rec.sequence);
    return rec.sequence==1+2*(warm+measured);
}
}
