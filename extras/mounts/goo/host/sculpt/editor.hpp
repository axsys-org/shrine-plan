#pragma once
#include "session.hpp"
#include "indexed.h"
#include <NoGraphicsAPI/NoGraphicsAPI.hpp>
#include <NoGraphicsAPIUtility/math.hpp>
#include <SDL3/SDL.h>
#include <atomic>
#include <vector>
#include <chrono>
#include <cmath>
#ifndef PETAFAB_NATIVE_PROFILER
namespace stroke {
#include "viewport.h"
}
#endif
#ifdef PETAFAB_SCULPT_LIVE
#include "../profile.hpp"
#elif defined(PETAFAB_NATIVE_PROFILER)
#include "trace.hpp"
#endif

using namespace gpu;

static constexpr uint32 none = ~0u;
static constexpr uint32 gridSide = 317;
static constexpr float maxHeight = .75f;
static const bool trace = getenv("PETAFAB_MESH_TRACE") != nullptr;
static uint64_t now_ns() {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}

static float4 position(Value point, float units) {
    auto coord = [point, units](unsigned axis) {
        Value n = goo_at(goo_at(point, axis), 0);
        return (n & 1 ? -float(n / 2 + 1) : float(n / 2)) / units;
    };
    return {coord(0)-.5f, coord(1), coord(2)-.5f, 1};
}

struct TerrainEditor {
    Plan runtime{goo_create()};
    PinSession *vm = runtime.get();
#ifdef PETAFAB_NATIVE_PROFILER
    inspector::Recorder recorder;
#endif
#ifdef PETAFAB_SCULPT_LIVE
    std::unique_ptr<goo_plan::Profile> profile;
    Value snapshot(bool compact) {
        const Value reply = request(Sample, compact);
        goo_plan::require(reply, "Missing sculpt sample");
        return goo_at(goo_at(reply, 6), 0);
    }
#endif
    static constexpr float units = 1024.f;
    std::vector<float4> vertices;
    std::vector<uint32> indices, edits;
    float4x4 matrix{};
    uint32 radius = 0, targetHeight = 0;
    uint32 active = none, material = 0;
    float start_y = 0, angle = 0, zoom = 0;
    Scissor damage{.width=0};

    // Only SDL publishes a patch. A host port admits one request at a time.
    enum class Phase { Idle, Working, Ready };
    std::atomic<Phase> phase{Phase::Idle};
    Uint32 wake = 0;
    struct Change { uint32 index; float height; };
    std::vector<Change> changes;
    uint64_t released = 0;
    float releaseY = 0;
    // Detach the port before freeing the callback's staging storage.
    std::unique_ptr<GooRuntime, decltype(&goo_runtime_close)> scheduler{nullptr, goo_runtime_close};
    std::unique_ptr<GooActor, decltype(&goo_actor_close)> actor{nullptr, goo_actor_close};
    bool pending() const { return phase.load() != Phase::Idle; }

    Value request(Action op, unsigned a=0, unsigned b=0, void (*done)(void*,Value)=nullptr) {
        if (!actor) return step(vm,op,a,b);
        auto input = goo_actor_begin(actor.get());
        goo_nat(input,op);
        goo_nat(input,a);
        goo_nat(input,b);
        return goo_at(goo_actor_send(actor.get(),3,done),0);
    }

    void stage(Value patch) {
        changes.clear();
        if (patch && !visit_positions(patch, vertices.size(), [&](unsigned i, Value p) {
            const float y = point_height(p) / units;
            if (vertices[i].y != y) changes.push_back({i, y});
        })) changes.clear();
    }
    static void received(void* ctx, Value output) noexcept {
        auto& scene = *static_cast<TerrainEditor*>(ctx);
        // Enki roots the immutable envelope for this callback only.
        Value patch = upload_vertex(goo_at(output,0));
        scene.stage(patch && goo_at(patch,0) == scene.active &&
                    point_height(goo_at(patch,1)) == scene.targetHeight ? patch : 0);
        if (trace) fprintf(stderr, "stamp input=%llu ready=%llu points=%zu\n",
                           (unsigned long long)scene.released, (unsigned long long)now_ns(), scene.changes.size());
        scene.phase.store(Phase::Ready);
        scene.phase.notify_one();
        SDL_Event event{};
        event.type = scene.wake;
        SDL_PushEvent(&event);
    }
    bool publish() {
        if (changes.empty()) return false;
        for (const auto &change : changes) {
            vertices[change.index].y = change.height;
            edits.push_back(change.index);
        }
        return true;
    }

    // Keep only renderer values across Enki calls. The session owns the stroke.
    bool apply(Value reply) {
        const Value params = goo_at(reply, 4), pose = goo_at(params, 1);
        if (goo_count(params) != 3 || goo_count(pose) != 2) return false;
        angle = float(goo_at(pose, 0)) * .000001f;
        zoom = float(goo_at(pose, 1)) * .000001f;
        material = uint32(goo_at(params, 2));
        const Value sample = override_vertex(reply);
        const Value write = upload_vertex(reply);
        if (sample && write) return false;
        active = none;
        if (sample || write) {
            const Value patch = sample ? sample : write;
            const Value id = goo_at(patch, 0);
            if (id >= vertices.size()) return false;
            targetHeight = point_height(goo_at(patch, 1));
            if (sample) {
                active = uint32(id);
                radius = uint32(goo_at(sample, 2));
            } else {
                stage(write);
                return publish();
            }
        }
        return true;
    }

    bool mount(Uint32 event) {
        wake = event;
        if (!wake) return false;
#ifndef PETAFAB_NATIVE_PROFILER
        // The evaluator meter is thread-local and needs a direct kernel.
        if (!goo_profiling()) {
            size_t size = 0;
            std::unique_ptr<void, decltype(&SDL_free)> bytes(SDL_LoadFile(SHADERS "viewport.p6",&size), SDL_free);
            if (bytes) scheduler.reset(goo_runtime_open(static_cast<const unsigned char*>(bytes.get()),size,stroke::hash));
            if (scheduler) actor.reset(goo_actor_open(scheduler.get(),"terrain",this,nullptr));
            if (!actor) {
                fprintf(stderr,"Could not start the sculpt actor. %s\n",SDL_GetError());
                return false;
            }
#ifdef PETAFAB_SCULPT_LIVE
            // Eden's pin walker inspects the compiled program, never the actor heap.
            if (getenv("PETAFAB_LIVE") && goo_kernel_open(vm,bundle,sizeof(bundle),hash,4)) return false;
#endif
        }
#endif
        const Value reply = actor ? request(Open,64,gridSide) : start(vm,64,gridSide);
        if (!reply) return false;
        const Value points = goo_at(reply, 2), faces = goo_at(reply, 3);
        for (unsigned p = 0; p < goo_count(points); ++p) {
            const Value page = goo_unpin(goo_at(points, p));
            for (unsigned i = 0; i < goo_count(page); ++i)
                vertices.push_back(position(goo_at(page, i), units));
        }
        for (unsigned p = 0; p < goo_count(faces); ++p) {
            const Value page = goo_unpin(goo_at(faces, p));
            for (unsigned i = 0; i < goo_count(page); ++i)
                for (unsigned k = 0; k < 3; ++k) {
                    Value id = goo_at(goo_at(page, i), k);
                    if (id >= vertices.size()) return false;
                    indices.push_back(uint32(id));
                }
        }
        if (indices.empty() || !apply(reply)) return false;
#ifdef PETAFAB_SCULPT_LIVE
        if (goo_profiling()) profile = std::make_unique<goo_plan::Profile>(vm, goo_plan::project(snapshot(false)), profile_symbols);
#endif
        return true;
    }

    // This standalone benchmark already has world-space positions. Zero
    // units selects that input form in the shared host Slang program.
    uint32 camera(int w, int h, bool query = false, float x = 0, float y = 0) {
        IndexedFrame frame{};
        frame.points = vertices.data();
        frame.indices = indices.data();
        frame.args.side = gridSide;
        frame.args.yaw = uint32(lroundf(angle * 1e6f));
        frame.args.zoom = uint32(lroundf(zoom * 1e6f));
        frame.count = uint32(vertices.size());
        frame.width = w;
        frame.height = h;
        frame.query = query;
        frame.x = x;
        frame.y = y;
        execute(frame);
        matrix = frame.root.transform;
        return frame.hit;
    }

    bool pick(float x, float y, int w, int h) {
        damage.width = 0;
        const uint32 hit = camera(w,h,true,x,y);
        if (!hit) return true;
        start_y = y;
        return transition(Select, hit-1, radius);
    }

    bool change(Action op, float y, int h) {
        const uint64_t input = trace ? now_ns() : 0;
        const float dy = matrix.rows[1].y * .5f * h;
        const float height = op == Undo ? 0 : vertices[active].y + (y-start_y)/dy;
        const unsigned target = unsigned(lroundf(fminf(maxHeight, fmaxf(0,height))*units));
        if (op == Commit && radius && actor && target != unsigned(vertices[active].y*units)) {
            // A release can arrive at a different height from the last motion.
            // Show that exact deformation immediately, without the brush ring.
            targetHeight = target;
            released = input;
            releaseY = y;
            damage.width = 0;
            phase.store(Phase::Working);
            request(Commit, active, target, received);
            if (trace) fprintf(stderr, "release vertex=%u radius=%u input=%llu queued=%llu\n",
                               active, radius, (unsigned long long)input, (unsigned long long)now_ns());
            return true;
        }
        return transition(op, active, target, input, y);
    }
    Value evaluate(Action op, unsigned a, unsigned b) {
        auto call = [&] { return request(op, a, b); };
#ifdef PETAFAB_SCULPT_LIVE
        Value reply = profile ? profile->measure(call, std::array<unsigned,3>{unsigned(op), a, b}) : call();
#elif defined(PETAFAB_NATIVE_PROFILER)
        Value reply = recorder.measure(vm, call);
#else
        Value reply = call();
#endif
        return reply;
    }
    bool transition(Action op, unsigned a=0, unsigned b=0, uint64_t input=0, float y=0) {
        return receive(op, evaluate(op, a, b), input, y);
    }
    void trace_edit(Action op, uint32 id, uint64_t input, float y) const {
        fprintf(stderr, "edit op=%d vertex=%u y=%.6f pointer=%.4f input=%llu ready=%llu\n",
                op, id, targetHeight/units, y, (unsigned long long)input, (unsigned long long)now_ns());
    }
    bool receive(Action op, Value reply, uint64_t input, float y) {
        if (!reply) return op == Undo;
#if defined(PETAFAB_SCULPT_LIVE) || defined(PETAFAB_NATIVE_PROFILER)
        const size_t before = edits.size();
#endif
        if (!apply(reply)) return false;
        const Value patch = op == Preview ? override_vertex(reply) : upload_vertex(reply);
        if (trace && input && patch) trace_edit(op, uint32(goo_at(patch,0)), input, y);
#if defined(PETAFAB_SCULPT_LIVE) || defined(PETAFAB_NATIVE_PROFILER)
        static constexpr const char *events[] = {"open","preview","commit","undo","select","cancel","orbit","zoom","material","inspect","sample"};
#ifdef PETAFAB_NATIVE_PROFILER
        if (!recorder.record(vm, events[op], edits.size()-before)) return false;
#else
        if (profile) profile->save(events[op], [this](bool compact){ return snapshot(compact); }, edits.size()-before);
#endif
#endif
        return true;
    }
    bool move(Action op, float delta) {
        const int64_t n = lroundf(delta * 1000);
        return transition(op, unsigned(n < 0 ? -2*n-1 : 2*n));
    }

    bool finish() {
        if (phase.load() != Phase::Ready) return false;
        phase.store(Phase::Idle);
        if (!publish()) return false;
        if (trace) trace_edit(Commit, active, released, releaseY);
        active = none;
        return true;
    }
    Terrain pose(float4* gpuPoints, uint32 palette) const {
        return {.positions = gpuPoints, .active = active, .materialOrNormalOffset = palette,
                .side = gridSide, .radius = radius, .highlight = active != none && !pending(),
                .lift = active == none ? 0 : int32(targetHeight) - int32(vertices[active].y*units),
                .transform = matrix};
    }
};
