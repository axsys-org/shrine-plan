#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <functional>
#include <stop_token>
#include <string>
#include <utility>

using Value = uint64_t;

struct PinSession;
struct GooActor;
struct GooRuntime;
// [node, evaluator entries, allocated PLAN bytes, monotonic elapsed ns].
// Row zero is the complete call. Further rows are derived evaluation spans.
using GooSpan = uint64_t[4];
extern "C" {
bool goo_profiling();
void goo_meter_begin(PinSession *, GooSpan *, unsigned);
unsigned goo_meter_end(PinSession *);
const char *goo_meter_site(unsigned);
PinSession *goo_create();
bool goo_document(PinSession *, const PinSession *, const char *, const char *);
bool goo_chunk(PinSession *, unsigned, Value *);
void goo_destroy(PinSession *);
GooRuntime *goo_runtime_open(const unsigned char *, size_t, const unsigned char *);
void goo_runtime_close(GooRuntime *);
GooActor *goo_foot_open(GooRuntime *, const char *, void *, void (*)(void *));
bool goo_foot_signal(GooActor *, bool check_only);
unsigned goo_runtime_jobs(GooRuntime *, PinSession *);
Value goo_runtime_eval(GooRuntime *, const char *);
void goo_runtime_observe(GooRuntime *, void *, unsigned (*)(void *, PinSession *, Value), void (*)(void *));
void goo_runtime_poll(GooRuntime *);
void goo_runtime_collect(GooRuntime *);
void goo_runtime_request_gc(GooRuntime *);
uint64_t goo_runtime_drain_gc(GooRuntime *);
GooActor *goo_actor_open(GooRuntime *, const char *, void *, void (*)(void *, Value));
PinSession *goo_actor_begin(GooActor *);
Value goo_actor_next(GooActor *, bool prior);
void goo_actor_close(GooActor *);
void goo_actor_detach(GooActor *);
Value goo_actor_send(GooActor *, unsigned fields, void (*done)(void *, Value));
Value goo_entry(PinSession *);
Value goo_unpin(Value);
Value goo_run_snapshot(PinSession *);
int goo_kernel_open(PinSession *, const unsigned char *, size_t, const unsigned char *, unsigned);
int goo_open(PinSession *, const unsigned char *, size_t, const unsigned char *);
const char *goo_error(const PinSession *);
int goo_workspace_open(PinSession *, const unsigned char *, size_t, const unsigned char *);
int goo_gallery_open(PinSession *, const unsigned char *, size_t, const unsigned char *, unsigned char *);
void goo_begin(PinSession *, unsigned);
void goo_cancel(PinSession *);
void goo_release(PinSession *, unsigned);
void goo_commit(PinSession *, unsigned);
void goo_nat(PinSession *, uint64_t);
void goo_str(PinSession *, const char *, size_t);
void goo_wrap(PinSession *, unsigned, unsigned);
Value goo_run(PinSession *);
bool goo_placement(PinSession *, unsigned *);
Value goo_call(PinSession *, unsigned, const char **);
Value goo_previous(PinSession *);
void goo_retain(PinSession *, Value);
bool goo_same(Value, Value);
int goo_inspect(PinSession *, size_t, const uint32_t *, uint32_t);
const uint8_t *goo_output(const PinSession *);
size_t goo_output_size(const PinSession *);
Value goo_at(Value, unsigned);
uint64_t goo_keys(Value);
Value goo_lookup(Value, const char *, uint64_t);
unsigned goo_count(Value);
unsigned goo_tag(Value);
size_t goo_text(Value, char *);
}

// Destroy the evaluator after its panes, borrowed values and live channel.
struct PlanDeleter {
    void operator()(PinSession *p) const { goo_destroy(p); }
};
using Plan = std::unique_ptr<PinSession, PlanDeleter>;

// Only the platform callback and stop token live here. Bind and detach on
// the owner thread. Keep captured resources alive until detach returns.
class NativeFoot {
    std::stop_source stop;
    std::function<void(std::stop_token)> call;
    GooActor *port;
public:
    NativeFoot(GooRuntime *r, const char *name, std::function<void(std::stop_token)> fn)
        : call(std::move(fn)), port(goo_foot_open(r, name, this, [](void *ctx) {
            auto &f = *static_cast<NativeFoot *>(ctx);
            if (!f.stop.stop_requested()) f.call(f.stop.get_token());
        })) {}
    NativeFoot(const NativeFoot &) = delete;
    ~NativeFoot() { close(); }
    bool signal() { return goo_foot_signal(port, false); }
    bool busy() const { return goo_foot_signal(port, true); }
    void close() {
        stop.request_stop();
        goo_actor_detach(std::exchange(port, nullptr));
    }
};
