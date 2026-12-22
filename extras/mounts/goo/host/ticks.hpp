#pragma once
#include "plan.hpp"
#include <chrono>
#include <cstring>
#include <optional>
#include <semaphore>
#include <stdexcept>

namespace goo_plan {
// One delivery port on an application runtime. The actor is the sole clock.
// Only the application thread consumes ticks and acknowledges submissions.
class Ticks {
public:
    struct Tick { Value generation, serial; };
    struct State { Value generation, revision, completed, pending, running, hz, status; };

private:
    std::binary_semaphore ready{0};
    std::unique_ptr<GooActor, decltype(&goo_actor_close)> port;
    State send(const char* action, Value generation, Value revision, Value value) {
        auto* vm = goo_actor_begin(port.get());
        goo_str(vm, action, std::strlen(action));
        goo_nat(vm, generation);
        goo_nat(vm, revision);
        goo_nat(vm, value);
        const auto result = goo_actor_send(port.get(), 4, nullptr);
        const auto s = goo_at(result, 0);
        if (goo_count(s) != 6) throw std::runtime_error("Invalid ticker response");
        return {goo_at(s,0),goo_at(s,1),goo_at(s,2),goo_at(s,3),goo_at(s,4),goo_at(s,5),goo_at(result,1)};
    }

public:
    Ticks(GooRuntime* app, const char* name, unsigned hz)
        : port(goo_actor_open(app, name, this, [](void* ctx, Value) {
            static_cast<Ticks*>(ctx)->ready.release();
        }), goo_actor_close) {
        if (!port || send("open",0,0,hz).status != 200) throw std::runtime_error("Cannot mount clock");
    }
    State read() { return send("read",0,0,0); }
    State control(const char* action, const State& prior) {
        return send(action, prior.generation, prior.revision, 0);
    }
    State submitted(Tick t) { return send("ack",t.generation,0,t.serial); }
    std::optional<Tick> take(std::chrono::milliseconds timeout) {
        if (!ready.try_acquire_for(timeout)) return {};
        auto v = goo_actor_next(port.get(), false);
        if (goo_count(v) != 2) throw std::runtime_error("Invalid clock delivery");
        return Tick{goo_at(v,0),goo_at(v,1)};
    }
};
} // namespace goo_plan
