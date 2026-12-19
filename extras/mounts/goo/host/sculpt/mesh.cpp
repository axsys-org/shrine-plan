#include "mesh.hpp"
#include "patch.hpp"
#include "indexed.h"
#include "viewport.h"
namespace local_view {
#include "lens.h"
}
#include <SDL3/SDL.h>
#include <cstring>
#include <stdexcept>
#include <vector>
#include <atomic>
#include <chrono>
#include <cmath>

namespace goo_plan {
namespace {
using std::string;
void require(bool ok, const char* reason) { if (!ok) throw std::runtime_error(reason); }
string text(Value v) {
    string out(goo_text(v, nullptr), 0);
    if (!out.empty()) goo_text(v, out.data());
    return out;
}
uint64_t stamp() {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}

float4 ticks(Value point) {
    auto axis = [point](unsigned i) {
        const Value v = goo_at(goo_at(point, i), 0);
        return (v & 1) ? -float(v/2+1) : float(v/2);
    };
    return {axis(0),axis(1),axis(2),0};
}

std::atomic<uint64_t> nextInstance{1};
}

class Model {
    friend class Viewport;
    friend class Models;
    const uint64_t instance = nextInstance++;
    unsigned viewers = 0;
    Mesh* capture = nullptr;
    const string asset;
    const Uint32 wake;
    const string directory;
    std::vector<float4> points;
    std::vector<unsigned> indices, dirty;
    IndexedFrame drawState{};
    uint32 openingYaw = 0;
    uint64_t revision = 1;
    string projection = "loading";

    // One outstanding message. The callback decodes immutable PLAN pages
    // into staging storage. Only the window publishes them to the renderer.
    struct Write { unsigned id; float4 point; };
    std::vector<Write> writes;
    std::atomic<bool> ready{false};
    struct Publication {
        IndexedArgs args{};
        string projection, next;
        bool opening = false, patch = false;
    } staged;
    string pending;
    uint64_t started = 0;
    // Destroy first, joining any callback while its storage is still alive.
    std::unique_ptr<GooActor, decltype(&goo_actor_close)> actor{nullptr, goo_actor_close};

    void load(Value frame) {
        auto pages = [](Value bank, auto append) {
            for (unsigned p=0; p<goo_count(bank); ++p) {
                Value page = goo_unpin(goo_at(bank,p));
                for (unsigned i=0; i<goo_count(page); ++i) append(goo_at(page,i));
            }
        };
        pages(goo_at(frame,0), [&](Value p) { points.push_back(ticks(p)); });
        const unsigned count = unsigned(points.size());
        pages(goo_at(frame,1), [&](Value face) {
            for (unsigned i=0; i<3; ++i) {
                const Value id = goo_at(face,i);
                require(id < count, "Invalid mesh index");
                indices.push_back(unsigned(id));
            }
        });
        const Value extra = goo_at(frame,4);
        require(count && !indices.empty() && extra <= indices.size(), "Invalid mesh storage");
        points.resize(count + extra);
        drawState.points = points.data();
        drawState.indices = indices.data();
        drawState.count = count;
        drawState.n = unsigned(indices.size());
        drawState.extra = unsigned(extra);
    }

    void decode(Value reply) {
        const Value frame = goo_at(reply, 0);
        require(frame, "Missing mesh reply");
        const Value args = goo_at(frame,3);
        uint32 words[sizeof(IndexedArgs) / sizeof(uint32)];
        static_assert(sizeof(words) == sizeof(IndexedArgs));
        require(goo_count(args) == std::size(words), "Invalid mesh projection");
        for (unsigned i = 0; i < std::size(words); ++i) {
            const Value word = goo_at(args,i);
            require(word <= UINT32_MAX, "Invalid shader word");
            words[i] = uint32(word);
        }
        std::memcpy(&staged.args, words, sizeof words);
        staged.projection = text(goo_at(frame,5));
        staged.next = text(goo_at(frame,6));
        staged.opening = goo_count(goo_at(frame,0)) != 0;
        staged.patch = goo_at(goo_at(frame,2),0) != 0;
        if (staged.opening) load(frame);
        if (Value patch = goo_at(goo_at(frame,2),0)) {
            // Foil identifies the inverse of this mount's last patch. The
            // staging buffer already holds those values after publication.
            if (goo_at(frame,8) && !writes.empty()) return;
            writes.clear();
            require(visit_positions(patch, drawState.count, [&](unsigned id, Value p) {
                auto v = ticks(p);
                const auto& old = points[id];
                if (v.x == old.x && v.y == old.y && v.z == old.z) return;
                v.w = old.w;
                writes.push_back({id,v});
            }), "Invalid mesh patch");
        }
    }

    void notify() const {
        SDL_Event event{};
        event.type = wake;
        SDL_PushEvent(&event);
    }

    static void received(void* data, Value reply) noexcept {
        auto& m = *static_cast<Model*>(data);
        const auto settled = stamp();
        try { m.decode(reply); }
        catch (const std::exception& error) {
            m.staged = {};
            SDL_Log("Mesh: %s",error.what());
        }
        if (SDL_getenv("PETAFAB_MESH_TRACE"))
            SDL_Log("mesh task=%s start=%llu settled=%llu ready=%llu points=%zu worker=%llu", m.pending.c_str(),
                    (unsigned long long)m.started, (unsigned long long)settled, (unsigned long long)stamp(),
                    m.writes.size(), (unsigned long long)SDL_GetCurrentThreadID());
        m.ready.store(true, std::memory_order_release);
        m.notify();
    }

    Value message(const string& command, unsigned a=0, unsigned b=0, bool defer=false, const void* bytes=nullptr, unsigned scale=0) {
        PinSession* vm = goo_actor_begin(actor.get());
        goo_str(vm, command.data(), command.size());
        if (bytes) goo_str(vm, static_cast<const char*>(bytes), b);
        else goo_nat(vm, a);
        goo_nat(vm, b);
        goo_nat(vm, scale);
        if (!defer) {
            Value reply = goo_actor_send(actor.get(), 4, nullptr);
            drain(true);
            return reply;
        }
        pending = command;
        ready = false;
        started = stamp();
        goo_actor_send(actor.get(), 4, received);
        return 0;
    }

    void publish() {
        drawState.args = staged.args;
        if (staged.opening) {
            openingYaw = staged.args.yaw;
            execute(drawState);
        }
        if (staged.patch && !writes.empty()) {
            dirty.clear();
            for (auto& w : writes) {
                std::swap(points[w.id], w.point);
                dirty.push_back(w.id);
            }
            ++revision;
        }
        projection = std::move(staged.projection);
        if (!staged.next.empty()) message(staged.next,0,0,true);
    }

    void poll() {
        if (!pending.empty()) {
            if (!ready.load(std::memory_order_acquire)) return;
            pending.clear();
            if (staged.projection.empty()) projection = "unavailable";
            else publish();
        }
        drain(false);
    }

    void drain(bool prior) {
        while (pending.empty()) {
            Value value = goo_actor_next(actor.get(), prior);
            if (!value) break;
            decode(value);
            publish();
        }
    }

public:
    Model(GooRuntime* runtime, const string& binding, Uint32 event, string folder, const string& key) : asset(key), wake(event), directory(std::move(folder)) {
        require(asset.size() <= 64 && asset.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") == string::npos, "Invalid mesh key");
        std::unique_ptr<void, decltype(&SDL_free)> bytes(nullptr, SDL_free);
        size_t size = 0;
        if (!asset.empty()) {
            const char* dir = SDL_getenv("PETAFAB_MODEL_DIR");
            bytes.reset(SDL_LoadFile((string(dir ? dir : ".") + "/" + asset + ".mesh").c_str(), &size));
            if (!bytes || !size || size > UINT32_MAX) { projection = "unavailable"; return; }
        }
        actor.reset(goo_actor_open(runtime, binding.c_str(), this, [](void* ctx, Value) {
            static_cast<Model*>(ctx)->notify();
        }));
        require(bool(actor), "Could not start mesh actor");
        message("open",0,unsigned(size),true,bytes.get());
    }
    bool matches(const string& key) const { return asset == key; }
};

// Each attachment owns its camera, pick transform and root arguments.
// Immutable topology and the edited positions stay with the model.
class Viewport final : public Mesh {
    Model& model;
    IndexedFrame frame{};
    petafab::MeshView view{};
    Plan local{goo_create()};
    uint32 yaw = 0, selection = 0;

    string project(const string& cmd = {}, unsigned a=0, unsigned b=0) {
        auto& m = model;
        const unsigned selected = cmd == "select" ? a : selection ? selection : m.drawState.count/2 + 1;
        require(selected && selected <= m.drawState.count, "Invalid selected vertex");
        const auto& p = m.points[selected-1];
        auto vm = local.get();
        goo_begin(vm,0);
        goo_str(vm,cmd.data(),cmd.size());
        goo_nat(vm,a);
        goo_nat(vm,b);
        goo_nat(vm,m.openingYaw);
        goo_nat(vm,selected);
        goo_nat(vm,unsigned(std::abs(p.x)));
        goo_nat(vm,unsigned(std::abs(p.y)));
        goo_nat(vm,unsigned(std::abs(p.z)));
        goo_str(vm,m.projection.data(),m.projection.size());
        const auto output = goo_run(vm);
        require(output, "Missing view projection");
        goo_commit(vm,0);
        yaw = goo_at(goo_at(output,0),0);
        selection = goo_at(goo_at(output,0),2);
        return text(goo_at(output,1));
    }

public:
    explicit Viewport(Model& m) : model(m) {
        require(local && !goo_kernel_open(local.get(),local_view::bundle,sizeof(local_view::bundle),local_view::hash,10),
                "Cannot open view pin");
        ++model.viewers;
    }
    ~Viewport() override {
        --model.viewers;
        if (model.capture == this) {
            model.capture = nullptr;
            try { send("cancel",0,0,false); }
            catch (const std::exception& error) { SDL_Log("Mesh cancel: %s",error.what()); }
        }
    }

    string send(const string& cmd, unsigned a, unsigned b, bool query) override {
        auto& m = model;
        m.poll();
        if (m.projection == "loading" || m.projection == "unavailable") return m.projection;
        if (cmd == "anchor" || cmd == "orbit") return project(cmd,a,b);
        if (cmd.empty() || !m.pending.empty() || (m.capture && m.capture != this)) return project();
        if (query) {
            auto probe = frame;
            probe.query = 1;
            probe.x = float(a);
            probe.y = float(b);
            if (probe.width) execute(probe);
            a = probe.hit;
        }
        if (cmd == "height") b = selection ? selection : m.drawState.count/2+1;
        m.decode(m.message(cmd,a,b,false,nullptr,frame.scale));
        const bool changes = m.staged.patch || m.staged.projection != m.projection ||
                             m.staged.args.active != m.drawState.args.active || m.staged.args.lift != m.drawState.args.lift;
        m.publish();
        m.capture = m.pending.empty() && m.drawState.args.highlight ? this : nullptr;
        if (m.viewers > 1 && changes) m.notify();
        return cmd == "pick" && a && m.capture == this ? project("select",a) : project();
    }

    const petafab::MeshView* draw(unsigned width, unsigned height) override {
        auto& m = model;
        if (m.projection == "loading" || m.projection == "unavailable" || !width || !height) return nullptr;
        frame = m.drawState;
        frame.args.yaw = selection ? yaw : m.openingYaw;
        frame.width = width;
        frame.height = height;
        execute(frame);
        view = {m.points.data(), m.indices.data(), m.dirty.data(), unsigned(m.points.size()),
                unsigned(m.indices.size()), unsigned(m.dirty.size()), m.instance, m.revision,
                m.directory.c_str(), &frame.root, sizeof(frame.root)};
        return &view;
    }

    Value inspect() override {
        if (!model.pending.empty() || model.projection == "unavailable") return 0;
        return goo_at(goo_at(goo_at(model.message("inspect"),0),7),0);
    }
};

Models::Models(bool windowLocal) : local(windowLocal), wake(SDL_RegisterEvents(local ? 1 : 2)) {
    require(wake, "Missing model wake event");
}
Models::~Models() = default;

string Models::evaluate(const string& source) {
    return runtime ? text(goo_runtime_eval(runtime.get(), source.c_str())) : "No mounted actors";
}

unsigned Models::sample(void* context, PinSession* vm, Value request) {
    auto& app = *static_cast<Models*>(context);
    if (goo_count(request) == 5 && text(goo_at(request, 1)) == "jobs")
        return goo_runtime_jobs(app.runtime.get(), vm);
    // The snapshot may already be stale. Recheck the binding and all live
    // views here, then let the device check revision and timeline atomically
    // with respect to new submissions on this same owner thread.
    if (goo_count(request) == 5 && text(goo_at(request, 1)) == "evict") {
        const auto it = app.models.find(text(goo_at(request, 0)));
        const Value revision = goo_at(request, 3);
        if (!app.probe || !revision || it == app.models.end()) return 0;
        const auto& m = *it->second;
        if (m.viewers || m.instance != goo_at(request, 2)) return 0;
        goo_nat(vm, app.probe(app.device, m.instance, revision).bytes);
        return 1;
    }
    unsigned count = 0;
    for (auto& [binding, model] : app.models) {
        const auto& m = *model;
        // The initial decode owns the vectors until publication. Later
        // edits change positions in place. Scratch belongs to the reader.
        if (m.projection == "loading" || m.projection == "unavailable") continue;
        auto bank = [&](const char* domain, uint64_t rev, uint64_t bytes, bool cached, bool pending) {
            goo_str(vm, binding.data(), binding.size());
            goo_str(vm, domain, std::strlen(domain));
            goo_nat(vm, m.instance);
            goo_nat(vm, rev);
            goo_nat(vm, bytes);
            goo_nat(vm, m.viewers);
            goo_nat(vm, cached);
            goo_nat(vm, pending);
            goo_wrap(vm, 0, 8);
            ++count;
        };
        bank("host", m.revision, m.points.capacity()*sizeof(float4) + m.indices.capacity()*sizeof(unsigned), false, false);
        if (app.probe) {
            const auto gpu = app.probe(app.device, m.instance, 0);
            if (gpu.bytes) bank("device", gpu.revision, gpu.bytes, !m.viewers, gpu.pending);
        }
    }
    return count;
}

void Models::poll() {
    // An isolated window has no application-level device event handler.
    if (local) inspect();
    if (delivered.exchange(false, std::memory_order_acquire)) {
        latest = std::move(incoming);
        ++sequence;
        sampling = false;
    }
    for (auto& [_, model] : models) model->poll();
}

bool Models::request(const string& directory, const string& command, unsigned id, unsigned generation, unsigned revision) {
    if (sampling) return false;
    start(directory);
    if (!observer) observer.reset(goo_actor_open(runtime.get(), "$memory", this, nullptr));
    require(bool(observer), "Cannot open the memory observer");
    PinSession* vm = goo_actor_begin(observer.get());
    goo_str(vm, command.data(), command.size());
    goo_nat(vm, id);
    goo_nat(vm, generation);
    goo_nat(vm, revision);
    sampling = true;
    goo_actor_send(observer.get(), 4, [](void* ctx, Value value) {
        auto& app = *static_cast<Models*>(ctx);
        app.incoming = text(value);
        app.delivered.store(true, std::memory_order_release);
        SDL_Event event{};
        event.type = app.wake;
        SDL_PushEvent(&event);
    });
    return true;
}

void Models::start(const string& directory) {
    if (!runtime) {
        size_t size = 0;
        const auto path = directory.empty() ? "viewport.p6" : directory + "/viewport.p6";
        std::unique_ptr<void, decltype(&SDL_free)> bytes(SDL_LoadFile(path.c_str(), &size), SDL_free);
        require(bool(bytes), "Missing viewport.p6");
        runtime.reset(goo_runtime_open(static_cast<const unsigned char*>(bytes.get()), size, hash));
        require(bool(runtime), "Cannot start the Shrine actor runtime");
        goo_runtime_observe(runtime.get(), this, sample, [](void* ctx) {
            SDL_Event event{};
            event.type = static_cast<Models*>(ctx)->inspectionWake();
            SDL_PushEvent(&event);
        });
        if (SDL_getenv("GOO_EDEN_STDIN"))
            require(text(goo_runtime_eval(runtime.get(), nullptr)) == "ready", "Build the gallery with Eden enabled");
    }
}

Model& Models::mount(const string& binding, const string& directory, const string& asset) {
    start(directory);
    auto& slot = models[binding];
    if (!slot) slot = std::make_unique<Model>(runtime.get(), binding, wake, directory, asset);
    require(slot->matches(asset), "Cannot change the asset of a bound model");
    return *slot;
}

std::unique_ptr<Mesh> Models::attach(const string& binding, const string& directory, const string& asset) {
    Model& model = mount(binding, directory, asset);
    model.poll();
    return std::make_unique<Viewport>(model);
}
}
