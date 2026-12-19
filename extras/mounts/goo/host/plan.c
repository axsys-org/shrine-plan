// The Enki evaluator is shared with the WASM build. Only rooted values may
// survive allocation. Commands are read after normalisation, before reentry.
#include "gallery.h"
#include <time.h>

// Enki's enter hook is process-wide. Install it only in explicitly profiled
// processes, before starting any evaluators. A measurement is local to the
// calling thread and one VM. Never retain a borrowed PLAN value here.
typedef uint64_t GooSpan[4];
static bool profiling;
static _Thread_local struct {
    pl_thread *thread;
    GooSpan *rows;
    unsigned count, limit;
    bool evaluating;
    uint64_t entries, carried, start;
} meter;
// Copy a bounded symbol while the law is borrowed. Enki may move it on
// the very next allocation. Do not carry a PLAN reference out of the hook.
static _Thread_local char sites[65][128];

static void observe_site(pl_val v, unsigned index) {
    static const char prefix[] = "/foil-module//";
    const size_t skip = sizeof(prefix) - 1;
    if (index >= 65 || sites[index][0]) return;
    if (pl_tag(v) == PL_TAG_PIN) v = pl_pin_body(pl_ptr(v));
    pl_cell *law = pl_as(PL_TAG_LAW, v);
    if (!law) return;
    pl_val name = pl_law_name(law);
    if (!pl_is_nat(name)) return;
    const size_t n = pl_nat_byte_len(name);
    if (n <= skip || n - skip >= sizeof(sites[index])) return;
    for (size_t i=0; i<skip; ++i)
        if (pl_nat_byte_at(name,i) != prefix[i]) return;
    for (size_t i=skip; i<n; ++i) sites[index][i-skip] = pl_nat_byte_at(name,i);
    sites[index][n-skip] = 0;
    if (strncmp(sites[index], "derived/", 8) == 0) sites[index][0] = 0;
}
const char *goo_meter_site(unsigned index) {
    return index && index < meter.count && index < 65 ? sites[index] : "";
}

static uint64_t timestamp_ns(void) {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec * UINT64_C(1000000000) + now.tv_nsec;
}
static uint64_t nursery(pl_heap *h) {
    return ((size_t)(h->free - h->from) - h->live_cells) * sizeof(pl_cell);
}
// The collector visits root sources before replacing the frontier. Account
// for exactly the new cells in this space, excluding copied survivors.
static void meter_collect(pl_root_visit visit, void *gc, void *ctx) {
    (void)visit; (void)gc;
    meter.carried += nursery(ctx);
}
static bool named(pl_val law, const char *name, size_t length) {
    if (pl_tag(law) == PL_TAG_PIN) law = pl_pin_body(pl_ptr(law));
    pl_val n = pl_law_name(pl_ptr(law));
    if (!pl_is_nat(n) || pl_nat_byte_len(n) != length) return false;
    while (length) {
        --length;
        if (pl_nat_byte_at(n, length) != name[length]) return false;
    }
    return true;
}
static bool measure_entry(pl_thread *t, size_t base, uint32_t argc, pl_val *out) {
    (void)out;
    if (meter.thread != t) return false;
    // Count the outer P6 laws only. Loop continuations share the law name
    // but have different arities. The closure environment precedes the args.
    static const char begin[] = "/foil-module//derived/evaluate";
    static const char end[] = "/foil-module//derived/commit";
    if (argc == 5 && named(t->vstack[base], begin, sizeof(begin)-1)) {
        if (meter.evaluating || meter.count == meter.limit) {
            meter.thread = NULL; // fail closed on unsupported or nested graphs
        } else {
            if (meter.count < 65) sites[meter.count][0] = 0;
            uint64_t *p = meter.rows[meter.count++];
            p[1] = meter.entries;
            p[2] = meter.carried + nursery(t->heap);
            p[3] = timestamp_ns();
            meter.evaluating = true;
        }
    } else if (meter.evaluating && argc == 8 && named(t->vstack[base], end, sizeof(end)-1)) {
        uint64_t *p = meter.rows[meter.count-1];
        // A cold graph can enter evaluate with a lazy node ID. Observe
        // it at commit when the scheduler has already forced it.
        pl_val node = pl_resolve(t->vstack[base+3]);
        if (!pl_is_nat63(node)) meter.thread = NULL;
        p[0] = node;
        p[1] = meter.entries - p[1];
        p[2] = meter.carried + nursery(t->heap) - p[2];
        p[3] = timestamp_ns() - p[3];
        meter.evaluating = false;
    } else if (meter.evaluating) {
        observe_site(t->vstack[base], meter.count-1);
    }
    ++meter.entries;
    return false;
}
__attribute__((constructor)) static void setup_meter(void) {
    const char *option = getenv("PETAFAB_PROFILE");
    if (option && !strcmp(option, "1")) {
        profiling = true;
        pl_set_enter_hook(measure_entry);
    }
}
bool goo_profiling(void) { return profiling; }
void goo_meter_begin(PinSession *s, GooSpan *rows, unsigned limit) {
    memset(&meter, 0, sizeof(meter));
    meter.rows = rows;
    meter.count = 1;
    meter.limit = limit;
    pl_gc_add_root_source(s->heap, meter_collect, s->heap);
    meter.carried = -nursery(s->heap);
    meter.thread = s->thread;
    meter.start = timestamp_ns();
}
unsigned goo_meter_end(PinSession *s) {
    uint64_t *p = meter.rows[0];
    p[3] = timestamp_ns() - meter.start;
    p[2] = meter.carried + nursery(s->heap);
    p[1] = meter.entries;
    p[0] = 0;
    pl_gc_del_root_source(s->heap, meter_collect, s->heap);
    unsigned count = meter.thread && !meter.evaluating ? meter.count : 0;
    meter.thread = NULL;
    return count;
}

static bool install_operations(PinSession *s, unsigned slot, unsigned arity) {
    pl_cell *bundle = pl_as(PL_TAG_APP, s->entry);
    if (!bundle || pl_app_head(bundle) || pl_app_n(bundle) != 2) return false;
    pl_cell *ops = pl_as(PL_TAG_APP, pl_app_args(bundle)[0]);
    pl_cell *rows = pl_as(PL_TAG_APP, pl_app_args(bundle)[1]);
    if (!ops || pl_app_head(ops) || pl_app_n(ops) != slot + 1 || !rows || pl_app_head(rows)) return false;
    pl_val target = pl_app_args(ops)[slot];
    if (slot) {
        pl_cell *place = pl_as(PL_TAG_PIN, target);
        if (!place) return false;
        target = pl_pin_body(place);
    }
    s->entry = pl_app_args(bundle)[0];
    return attach_code(s, rows, target, arity, slot ? "viewport" : "kernel");
}

int goo_workspace_open(PinSession *s, const uint8_t *payload, size_t len, const uint8_t *hash) {
    if (pin_open_sized(s, payload, len, hash, 1u << 15)) return 1;
    if (install_operations(s, 1, 10)) return 0;
    snprintf(s->error, sizeof(s->error), "Invalid Goo workspace or missing viewport bytecode");
    goo_close(s);
    return 1;
}

int goo_kernel_open(PinSession *s, const uint8_t *payload, size_t len, const uint8_t *hash, unsigned arity) {
    if (goo_open(s, payload, len, hash)) return 1;
    if (install_operations(s, 0, arity)) return 0;
    snprintf(s->error, sizeof(s->error), "Invalid Goo kernel or missing bytecode");
    goo_close(s);
    return 1;
}

void goo_begin(PinSession *s, unsigned slot) {
    s->current = 2 * slot;
    while (s->thread->vsp <= s->current + 1)
        pl_vpush(s->thread, 0);
    s->base = s->thread->vsp;
    pl_vpush(s->thread, s->thread->vstack[s->current]);
}

void goo_cancel(PinSession *s) {
    s->thread->vsp = s->base;
}
void goo_release(PinSession *s, unsigned slot) {
    if (slot * 2 + 1 < s->thread->vsp) s->thread->vstack[slot * 2] = s->thread->vstack[slot * 2 + 1] = 0;
}
void goo_commit(PinSession *s, unsigned slot) {
    s->thread->vstack[slot * 2] = s->thread->vstack[slot * 2 + 1];
}
void goo_nat(PinSession *s, uint64_t n) {
    pl_vpush(s->thread, n);
}
void goo_str(PinSession *s, const char *p, size_t n) {
    pl_vpush(s->thread, pl_nat_from_bytes(s->thread, (const uint8_t *)p, n));
}

void goo_wrap(PinSession *s, unsigned tag, unsigned n) {
    if (!n) {
        pl_vpush(s->thread, 0);
        return;
    }
    pl_gc_reserve(s->thread, PL_APP_CELLS(n));
    pl_val value = pl_mk_app_from(s->thread, tag, n, s->thread->vstack + s->thread->vsp - n);
    s->thread->vsp -= n;
    pl_vpush(s->thread, value);
}

// After the initial snapshot the model lives in the store. Release generation
// scratch and keep enough space for the first interactive edits.
static const size_t edit_cells = (2u << 20) / sizeof(pl_cell);
static void begin_edits(pl_thread *t) {
    pl_gc_trim(t);
    pl_gc_reserve(t, edit_cells);
}

#ifdef GOO_RESIDENT
#include "goo-actor.h"
#endif

static pl_val stage(PinSession *s, pl_val result) {
    pl_cell *pair = pl_as(PL_TAG_APP, pl_resolve(result));
    if (!pair || pl_app_n(pair) != 2 || pl_app_head(pair)) return 0;
    s->thread->vstack[s->current + 1] = pl_resolve(pl_app_args(pair)[0]);
    return pl_resolve(pl_app_args(pair)[1]);
}
uint64_t goo_run(PinSession *s) {
    return pin_apply(s, pl_app_args(pl_ptr(s->entry))[0], s->base) ? 0 : stage(s, pl_thread_result(s->thread));
}

// Snapshot the normalized opening result once. Copy state and reply together
// so exported pages and the retained tree share the same non-moving values.
uint64_t goo_run_snapshot(PinSession *s) {
    if (pin_apply(s, pl_app_args(pl_ptr(s->entry))[0], s->base)) return 0;
    // Release generation scratch before the snapshot builds its sharing table.
    pl_gc_collect_if_pressure(s->thread, edit_cells);
    s->thread->result = pl_store_snapshot_normal(s->thread, pl_thread_result(s->thread));
    // The completed normalizer also rooted its input. Drop it before trimming.
    s->thread->resume_val = 0;
    begin_edits(s->thread);
    return stage(s, pl_thread_result(s->thread));
}

// goo_workspace/advance stages the page book and one provider command.
// The caller commits only after it has accepted that command.
bool goo_placement(PinSession *s, unsigned *out) {
    pl_val place = pl_app_args(pl_ptr(s->entry))[1];
    if (pin_apply(s, pl_pin_body(pl_ptr(place)), s->base)) return false;
    pl_cell *some = pl_as(PL_TAG_APP, pl_resolve(pl_thread_result(s->thread)));
    if (!some || pl_app_head(some) != 1 || pl_app_n(some) != 1) return false;
    pl_cell *bounds = pl_as(PL_TAG_APP, stage(s, pl_app_args(some)[0]));
    if (!bounds || pl_app_head(bounds) || pl_app_n(bounds) != 8) return false;
    for (unsigned i = 0; i < 8; ++i) {
        pl_val value = pl_resolve(pl_app_args(bounds)[i]);
        if (value > INT32_MAX) return false;
        out[i] = value;
    }
    return out[6] <= 5;
}

// Borrow immutable data from a loaded Silo until goo_close().
uint64_t goo_entry(PinSession *s) { return s->entry; }
uint64_t goo_unpin(pl_val v) {
    pl_cell *pin = pl_as(PL_TAG_PIN, v);
    return pin ? pl_pin_body(pin) : 0;
}
// Query a resident stage without disturbing the workspace's rooted slots.
uint64_t goo_call(PinSession *s, unsigned argc, const char **argv) {
    size_t mark = s->thread->vsp;
    bool resident = mark == 3 && argc == 9 && argv[8][0] && strcmp(argv[1], "@surface") &&
                    strcmp(argv[1], "project") && !getenv("GOO_FULL_PROJECTION");
    if (resident) pl_vpush(s->thread, s->thread->vstack[1]);
    for (unsigned i = 0; i < argc; ++i)
        goo_str(s, argv[i], strlen(argv[i]));
    if (resident) return gallery_apply(s, mark);
    if (pin_run(s, mark)) return 0;
    return pl_resolve(pl_thread_result(s->thread));
}

// The gallery retains a single normalized row. Look up its current address
// after each call, never keep a pointer across a moving collection.
uint64_t goo_previous(PinSession *s) {
    return s->thread->vsp ? s->thread->vstack[0] : 0;
}
void goo_retain(PinSession *s, pl_val row) {
    if (s->thread->vsp)
        s->thread->vstack[0] = row;
    else
        pl_vpush(s->thread, row);
}
bool goo_same(pl_val a, pl_val b) {
    if (a == b) return true;
    if (pl_is_nat(a) || pl_is_nat(b)) return pl_is_nat(a) && pl_is_nat(b) && pl_nat_eq(a, b);
    pl_cell *p = pl_as(PL_TAG_APP, a), *q = pl_as(PL_TAG_APP, b);
    if (!p || !q || pl_app_head(p) != pl_app_head(q) || pl_app_n(p) != pl_app_n(q)) return false;
    for (size_t i = 0; i < pl_app_n(p); ++i)
        if (!goo_same(pl_resolve(pl_app_args(p)[i]), pl_resolve(pl_app_args(q)[i]))) return false;
    return true;
}
