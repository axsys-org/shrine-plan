#pragma once
#include "document.hpp"
#include <deque>

namespace goo_plan {
// Only the SDL thread touches this window's bounded recorder. Copy scalar
// observations after consuming the borrowed result. No PLAN roots or events
// (which can include input text) survive in the recorder.
class Profile {
    struct Sample {
        Json slots, spans;
        string op;
        uint64_t sequence, geometry = 0, indices = 0;
        bool pending;
    };
    PinSession *vm;
    GooSpan spans[65];
    unsigned count = 0;
    uint64_t sequence = 0;
    Json prior = Json::array();
    std::deque<Sample> samples;
public:
    explicit Profile(PinSession *vm, Json seed = Json::array()) : vm(vm), prior(std::move(seed)) {}
    template<class Call> Value measure(Call call) {
        goo_meter_begin(vm, spans, std::size(spans));
        try {
            Value r = call();
            count = goo_meter_end(vm);
            return r;
        } catch (...) {
            goo_meter_end(vm);
            throw;
        }
    }
    void save(const string &op, Json slots, bool pending = false) {
        if (samples.size() == 32) {
            prior = std::move(samples.front().slots);
            samples.pop_front();
        }
        Json costs = Json::array();
        for (unsigned i=0; i<count; ++i) {
            auto &p = spans[i];
            costs.push_back({p[0],p[1],p[2],p[3]});
        }
        samples.push_back({std::move(slots),std::move(costs),op,++sequence,0,0,pending});
    }
    // Several edits can reach the same draw. Credit each position write
    // to its event only after the renderer has actually written the bank.
    void positions(size_t stride) {
        for (auto &s : samples)
            if (s.pending) { s.geometry = stride; s.pending = false; }
    }
    void scratch(size_t bytes) {
        if (!samples.empty()) samples.back().indices += bytes;
    }
    static Json read(const Profile *p, const Json &args) {
        if (!p) return {{"status", 501}};
        if (p->samples.empty()) return {{"status", 204}};
        if (args.size() != 1 || !args[0].is_boolean()) return {{"status",400}};
        const auto &log = p->samples;
        const size_t start = args[0].get<bool>() ? 0 : log.size()-1;
        Json frames = Json::array();
        for (size_t i=start; i<log.size(); ++i) {
            const auto &s = log[i];
            if (s.spans.empty()) return {{"status", 422}};
            frames.push_back({{"sequence",s.sequence},{"event",s.op},{"slots",s.slots},{"spans",s.spans},
                              {"geometryBytes",s.geometry},{"indexBytes",s.indices},{"pending",s.pending}});
        }
        return {{"status",200},{"prior",start ? log[start-1].slots : p->prior},{"frames",std::move(frames)}};
    }
};
} // namespace goo_plan
