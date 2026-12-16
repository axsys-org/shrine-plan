#pragma once
#include <cstring>
#include <algorithm>
#include <iterator>
#include <string_view>

namespace inspector {
#include "native.h"

// The editor thread (or its stamp worker) measures one transition.
// All reads of the editor heap and writes into the second VM are made by
// the SDL owner after the stamp has handed back the rooted checkpoint.
struct Recorder {
    Plan plan{goo_create()};
    PinSession *vm = plan.get();
    GooSpan spans[65]{};
    const ::ProfileLocation * sites[65]{};
    unsigned count = 0;
    uint64_t sequence = 0;
    bool dirty = true, paused = false;
    std::atomic<bool> enabled{false};

    template<class Call> Value measure(PinSession *editor, Call call) {
        if (!enabled) return call();
        goo_meter_begin(editor, spans, std::size(spans));
        Value reply = call();
        count = goo_meter_end(editor);
        // Site names are thread-local. Save only immutable table pointers.
        for (unsigned i=1; i<count; ++i) {
            auto name = goo_meter_site(i);
            auto site = std::lower_bound(std::begin(::profile_locations), std::end(::profile_locations), name,
                [](auto& a, const char* key){ return strcmp(a.name, key) < 0; });
            sites[i] = site != std::end(::profile_locations) && !strcmp(site->name, name) ? site : nullptr;
        }
        return reply;
    }
    void text(std::string_view s) { goo_str(vm, s.data(), s.size()); }

    // A value on another collecting heap is never a safe long-lived root.
    // Only rows of immediate naturals are admissible, down to [node, slot].
    bool copy(Value v, unsigned depth = 4) {
        const unsigned n = goo_count(v);
        if (!n) {
            if (v >> 63) return false;
            goo_nat(vm, v);
        } else {
            if (!depth || n > 128 || goo_tag(v)) return false;
            for (unsigned i=0; i<n; ++i) if (!copy(goo_at(v, i), depth-1)) return false;
            goo_wrap(vm, 0, n);
        }
        return true;
    }

    Value call(const char *op, const char *key="", unsigned x=0, unsigned y=0, unsigned w=0, unsigned h=0,
               Value graph=0, const char *event="", size_t writes=0) {
        goo_begin(vm, 0);
        text(op); text(key);
        for (unsigned n : {x,y,w,h}) goo_nat(vm,n);
        text(event);
        if (!copy(graph)) {
            goo_cancel(vm);
            fprintf(stderr, "Expected numeric Foil observations\n");
            return 0;
        }
        const unsigned n = graph ? count : 0;
        for (unsigned i=0; i<n; ++i) {
            goo_nat(vm, spans[i][0]);
            goo_nat(vm, i ? 1 : n-1);
            for (unsigned j=1; j<4; ++j) goo_nat(vm, spans[i][j]);
            goo_wrap(vm, 0, 4);
            if (auto site = sites[i]) {
                text(site->name); text(site->module);
                goo_nat(vm, site->line); goo_nat(vm, site->column);
                goo_wrap(vm, 0, 4); goo_wrap(vm, 1, 1);
            } else goo_nat(vm, 0);
            goo_wrap(vm, 0, 3);
        }
        goo_wrap(vm, 0, n);
        goo_nat(vm, writes * sizeof(float4)); goo_nat(vm, 0); goo_nat(vm, writes != 0);
        goo_wrap(vm, 0, 6);
        goo_wrap(vm, 0, 7);
        Value result = goo_run(vm);
        if (goo_count(result) != 5) {
            fprintf(stderr, "Profiler %s failed: %s\n", op, goo_error(vm));
            return 0;
        }
        goo_commit(vm, 0);
        sequence = goo_at(result, 1);
        paused = goo_at(result, 4) != 0;
        return result;
    }

    static Value graph(PinSession *editor) {
        return goo_at(goo_at(goo_previous(editor), 0), 1);
    }
    bool open(PinSession *editor) {
        if (!goo_profiling() || !graph(editor) || goo_kernel_open(vm, bundle, sizeof(bundle), hash, 2)) {
            fprintf(stderr, "Native profiler needs PETAFAB_PROFILE=1 and an editor checkpoint. %s\n", goo_error(vm));
            return false;
        }
        char id[65]{};
        for (unsigned i=0; i<32; ++i) snprintf(id+2*i, 3, "%02x", ::hash[i]);
        enabled = call("open", id, 0,0,0,0, graph(editor)) != 0;
        return enabled;
    }
    bool record(PinSession *editor, const char *event, size_t writes) {
        if (!enabled) return true;
        if (!count || !graph(editor) || !call("record", "",0,0,0,0,graph(editor),event,writes)) return false;
        dirty |= !paused;
        return true;
    }
};
}
