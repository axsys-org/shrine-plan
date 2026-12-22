#pragma once
#include "document.hpp"
#include <array>
#include <charconv>
#include <cstdlib>
#include <optional>
#include <vector>

namespace goo_plan {
// The evaluator owner writes the meter. SDL reads it after the owner has
// returned the session. No PLAN roots, key contents or device objects.
class Profile {
    using Schema = std::vector<std::vector<string>>;
    using Action = std::array<unsigned,3>;
    struct Site { const string *law; const Json *location; };
    // One baseline per publication. Each later observation stores only
    // revisions and the current read ports. Resolve paths on inspection.
    struct Sample {
        std::shared_ptr<const Schema> schema;
        Json initial;
        std::vector<Value> data;
        std::vector<std::array<uint64_t,4>> spans;
        std::vector<Site> sites;
        std::optional<Action> action;
        string op;
        uint64_t sequence = 0, geometry = 0, indices = 0;
        size_t pending = 0;
        void seed(Json rows) {
            auto names = std::make_shared<Schema>();
            for (const auto &slot : rows) {
                const auto id = integer(slot.at(0));
                if (id >= names->size()) names->resize(id+1);
                names->at(id).push_back(slot.at(1).get<string>());
            }
            schema = std::move(names);
            initial = std::move(rows);
        }
        bool copy(Value doc) {
            initial = nullptr;
            data.clear();
            if (goo_tag(doc) != Array) return false;
            Value nodes = goo_at(doc,0);
            if (goo_count(nodes) != schema->size()) return false;
            for (unsigned i=0; i<schema->size(); ++i) {
                Value row = goo_at(goo_at(nodes,i),0);
                Value rev = goo_at(goo_at(row,0),0), reads = goo_at(goo_at(row,1),0);
                if (goo_count(row) != 2 || goo_count(rev) != schema->at(i).size()) return false;
                for (unsigned k=0; k<goo_count(rev); ++k) data.push_back(goo_at(goo_at(rev,k),1));
                data.push_back(goo_count(reads));
                for (unsigned k=0; k<goo_count(reads); ++k) {
                    Value edge = goo_at(goo_at(reads,k),0);
                    Value id = goo_at(goo_at(edge,0),1), port = goo_at(goo_at(edge,1),1);
                    if (id >= schema->size() || port >= schema->at(id).size()) return false;
                    data.push_back(id);
                    data.push_back(port);
                }
            }
            return true;
        }
        Json slots() const {
            if (!initial.is_null()) return initial;
            Json result = Json::array();
            size_t at = 0;
            for (size_t id=0; id<schema->size(); ++id) {
                const auto &names = schema->at(id);
                size_t first = at;
                at += names.size();
                Json reads = Json::array();
                for (auto n=data.at(at++); n; --n, at+=2)
                    reads.push_back(schema->at(data.at(at)).at(data.at(at+1)));
                for (size_t k=0; k<names.size(); ++k)
                    result.push_back({id,names[k],data.at(first+k),reads});
            }
            return result;
        }
    };
    PinSession *vm;
    // Pointers into this immutable table remain valid for the whole ring.
    const Json definitions;
    Site sources[65]{};
    std::optional<Action> input;
    bool replay = false, frozen = false, skipped = false;
    std::optional<uint64_t> limit;
    string trigger;
    GooSpan spans[65];
    unsigned count = 0;
    uint64_t sequence = 0;
    // The extra row retains the predecessor of the oldest visible event.
    std::array<Sample,33> samples;
    string publication;
    Sample &at(uint64_t n) { return samples[n % samples.size()]; }
    const Sample &at(uint64_t n) const { return samples[n % samples.size()]; }
public:
    explicit Profile(PinSession *vm, Json seed = nullptr, const char *symbols = "{}")
        : vm(vm), definitions(Json::parse(symbols)) {
        if (seed.is_null()) at(0).initial = Json::array();
        else at(0).seed(std::move(seed));
        if (const char *v = std::getenv("PETAFAB_PROFILE_REPLAY")) replay = string(v) == "1";
        if (const char *v = std::getenv("PETAFAB_PROFILE_TRIGGER_NS")) {
            uint64_t ns = 0;
            auto end = v + std::char_traits<char>::length(v);
            auto r = std::from_chars(v, end, ns);
            require(r.ec == std::errc{} && r.ptr == end, "Invalid PETAFAB_PROFILE_TRIGGER_NS");
            limit = ns;
            if (const char *event = std::getenv("PETAFAB_PROFILE_EVENT")) trigger = event;
        }
    }
    Profile(const Profile &) = delete;
    Profile &operator=(const Profile &) = delete;
    template<class Call> Value measure(Call call, std::optional<Action> action = {}) {
        if (frozen) return call();
        input = replay ? action : std::nullopt;
        goo_meter_begin(vm, spans, std::size(spans));
        Value r;
        try {
            r = call();
        } catch (...) {
            goo_meter_end(vm);
            throw;
        }
        count = goo_meter_end(vm);
        for (unsigned i=1; i<count; ++i) {
            auto it = definitions.find(goo_meter_site(i));
            sources[i] = it == definitions.end() ? Site{} : Site{&it.key(), &*it};
        }
        return r;
    }
    template<class Snapshot>
    void save(const string &op, Snapshot snapshot, size_t pending = 0, const string &page = {}) {
        if (frozen) { skipped = true; return; }
        auto &s = at(sequence+1);
        s.schema = at(sequence).schema;
        if (!s.schema || publication != page || !s.copy(snapshot(true))) {
            s.seed(project(snapshot(false)));
            publication = page;
        }
        s.spans.resize(count);
        s.sites.assign(sources, sources+count);
        s.action = input;
        for (unsigned i=0; i<count; ++i) {
            auto &p = spans[i];
            s.spans[i] = {p[0],p[1],p[2],p[3]};
        }
        s.sequence = ++sequence;
        s.op = op;
        s.geometry = s.indices = 0;
        s.pending = pending;
        // Stop on the producer thread, before a burst can overwrite the
        // spike. Keep the pending write alive until its draw completes.
        frozen = limit && count && (trigger.empty() || trigger == op) && spans[0][3] > *limit;
    }
    // Several edits can reach the same draw. Credit each position write
    // to its event only after the renderer has actually written the bank.
    void positions(size_t stride) {
        for (auto &s : samples)
            if (s.pending) { s.geometry = s.pending * stride; s.pending = 0; }
    }
    void scratch(size_t bytes) {
        if (sequence && !skipped) at(sequence).indices += bytes;
    }
    static Json read(const Profile *p, const Json &args) {
        if (!p) return {{"status", 501}};
        if (!p->sequence) return {{"status", 204}};
        if (args.empty() || args.size() > 2 || !args[0].is_boolean()) return {{"status",400}};
        // A live viewer acknowledges only settled rings. Skip expansion
        // while idle, and never send replay commands to that reader.
        const bool watching = args.size() == 2;
        if (watching) {
            if (!args[1].is_number_unsigned()) return {{"status",400}};
            if (args[1] == p->sequence) return {{"status",304}};
        }
        const uint64_t start = args[0].get<bool>() ? (p->sequence > 32 ? p->sequence-31 : 1) : p->sequence;
        Json frames = Json::array();
        for (uint64_t i=start; i<=p->sequence; ++i) {
            const auto &s = p->at(i);
            if (s.spans.empty()) return {{"status", 422}};
            frames.push_back({{"sequence",s.sequence},{"event",s.op},{"slots",s.slots()},{"spans",s.spans},
                              {"geometryBytes",s.geometry},{"indexBytes",s.indices},{"pending",s.pending != 0}});
            auto &frame = frames.back();
            if (!watching && s.action) frame["action"] = *s.action;
            for (size_t j=1; j<s.sites.size(); ++j)
                if (s.sites[j].law) frame["sources"].push_back({s.spans[j][0],*s.sites[j].law,*s.sites[j].location});
        }
        return {{"status",200},{"frozen",p->frozen},{"prior",p->at(start-1).slots()},{"frames",std::move(frames)}};
    }
};
} // namespace goo_plan
