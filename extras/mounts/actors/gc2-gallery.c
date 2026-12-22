// CPU-only integration. The real Foil gallery and a snapshot producer share
// one Enki store. No compositor, browser, GPU submission or display timing.
#include "enki-session.c"
#include <errno.h>
#include "plan.c"
#include <stdatomic.h>
#include <sys/resource.h>

#ifdef GC2_EDEN
#include "enki/actor.h"
#include <unistd.h>
#endif

static PinSession session;
static _Thread_local bool gui;
static atomic_ulong replies;
static atomic_uint members[500];
static bool joined;
static size_t samples;
static char token[65536];
static void frame(int i) {
    gui = true;
    PinSession *s = &session;
    char value[32];
    snprintf(value, sizeof value, "%d", i % 101);
    const char *args[] = {token,
                          i ? "input" : "init",
                          "0",
                          "0",
                          i ? value : "base/slider",
                          "1",
                          "1000",
                          "720",
                          i ? "00000000|binding||0|0|0|0|0|0|1000|0|base-form/slider"
                            : "00000000|binding||0|0|0|0|0|0|1000|0|catalog"};
    pl_val reply = goo_call(s, 9, args);
    if (!reply) {
        fprintf(stderr, "call %s\n", s->error);
        abort();
    }
    pl_val props = goo_at(reply, 0);
    pl_val items = goo_at(goo_lookup(props, "items", UINT64_MAX), 0);
    pl_val state = goo_at(goo_lookup(props, "token", UINT64_MAX), 0);
    if (!items || !state || goo_text(state, NULL) >= sizeof token)
        abort();
    token[goo_text(state, token)] = 0;
    /* Verify the actual paint property, not only the session token. */
    bool found = false;
    for (unsigned k = 0; k < goo_count(items); k++) {
        pl_val row = goo_at(goo_at(items, k), 0);
        pl_val id = goo_at(goo_lookup(row, "bindingId", UINT64_MAX), 0);
        if (goo_text(id, NULL) != strlen("base-form/slider"))
            continue;
        char name[32] = {0};
        goo_text(id, name);
        if (strcmp(name, "base-form/slider"))
            continue;
        pl_val v = goo_at(goo_lookup(row, "value", UINT64_MAX), 0);
        char painted[8] = {0};
        if (goo_text(v, NULL) >= sizeof painted)
            abort();
        goo_text(v, painted);
        if (strcmp(painted, i ? value : "64"))
            abort();
        found = true;
    }
    if (!found)
        abort();
    goo_retain(s, items);
    gui = false;
}
static void open_session(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f)
        abort();
    fseek(f, 0, SEEK_END);
    size_t n = ftell(f);
    rewind(f);
    uint8_t *buf = malloc(n);
    if (fread(buf, 1, n, f) != n)
        abort();
    fclose(f);
    uint8_t hash[32], program[32];
    char root[4096];
    snprintf(root, sizeof root, "%s.root", path);
    f = fopen(root, "r");
    if (!f)
        abort();
    for (unsigned i = 0; i < 32; i++)
        if (fscanf(f, "%2hhx", &hash[i]) != 1)
            abort();
    fclose(f);
    int rc;
    if (joined) {
        pl_val entry;
        pl_store_root_entry head;
        uint64_t seq = pl_store_root_log_head(session.store);
        if (!seq || !pl_store_root_log(session.store, seq, &head, 1)) abort();
        if (!pl_store_import_bundle(session.store, buf, n, hash, &entry, session.error, sizeof session.error)) {
            fprintf(stderr, "bundle import %s\n", session.error);
            abort();
        }
        session.entry = pl_pin_body(pl_ptr(entry));
        session.heap = pl_heap_new((4u << 20) / sizeof(pl_cell), session.store);
        session.thread = pl_thread_new(session.heap);
        rc = gallery_install(&session, program, PL_NATIVE_BASE + head.pack_bytes);
    } else {
        rc = goo_gallery_open(&session, buf, n, hash, program);
    }
    if (rc) {
        fprintf(stderr, "gallery %s\n", session.error);
        abort();
    }
    free(buf);
}
static atomic_bool run, started, exclusive;
static atomic_uint sequence;
static atomic_bool marking, building;
static bool automatic;
static bool control;
static pl_thread *geo;
static void commit(unsigned gen) {
    pl_thread *t = geo;
    pl_gc_reserve(t, 800 * PL_APP_CELLS(375) + PL_APP_CELLS(800));
    PL_GC_FORBID(t);
    /* 800 rows of 125 xyz triples. Every leaf is already a direct nat. */
    pl_val page[375], pages[800];
    for (unsigned i = 0; i < 800; i++) {
        for (unsigned j = 0; j < 125; j++) {
            page[3 * j] = i;
            page[3 * j + 1] = j;
            page[3 * j + 2] = gen + i + j;
        }
        pages[i] = pl_mk_app_from(t, 0, 375, page);
        pl_ptr(pages[i])[0] = pl_hdr_make(PL_K_APP, PL_F_NORMAL, 0, PL_APP_CELLS(375));
    }
    t->result = pl_mk_app_from(t, 0, 800, pages);
    pl_ptr(t->result)[0] = pl_hdr_make(PL_K_APP, PL_F_NORMAL, 0, PL_APP_CELLS(800));
    PL_GC_ALLOW(t);
    t->result = pl_store_snapshot_normal(t, t->result);
    if (pl_app_args(pl_ptr(pl_app_args(pl_ptr(t->result))[799]))[374] != gen + 923)
        abort();
}

static void *geometry(void *unused) {
    unsigned gen = 1;
    pl_store *s = session.store;
    atomic_store(&started, true);
    while (atomic_load(&run)) {
        pl_store_mutator_enter(s);
        pl_gc_thaw(geo->heap);
        atomic_store(&building, true);
        commit(gen++);
        atomic_store(&building, false);
        pl_gc_freeze(geo->heap);
        pl_store_mutator_leave(s);
        atomic_store(&sequence, gen - 1);
        struct timespec ts = {.tv_nsec = 2000000};
        nanosleep(&ts, NULL);
    }
    return NULL;
}
#define LIMIT 30000
static uint64_t pauses[LIMIT], cycles[LIMIT], gates[LIMIT], elapsed[LIMIT], wall[LIMIT], late[LIMIT];
static uint64_t publish[LIMIT], charged[LIMIT];
static uint64_t locks[LIMIT], blocked[LIMIT], reclaim[LIMIT];
/* Linux linker wrapper, only timed on the GUI thread after entry. Count
 * uncontended calls too so a convoy inside the store can't hide behind
 * a short handshake. The owner of a contended lock may be any worker. */
static _Thread_local uint64_t *lock_time;
int __real_pthread_mutex_lock(pthread_mutex_t *);
int __wrap_pthread_mutex_lock(pthread_mutex_t *m) {
    if (!lock_time)
        return __real_pthread_mutex_lock(m);
    uint64_t before = timestamp_ns();
    int result = __real_pthread_mutex_lock(m);
    *lock_time += timestamp_ns() - before;
    return result;
}
static size_t ncycles;
static uint64_t cuts[LIMIT], pulse_start, frame_start;
static uint64_t pulse_wait[LIMIT * 48], pulse_lag[LIMIT * 48];
static size_t pulses;
static void until(uint64_t due) {
    struct timespec ts = {.tv_sec = due / 1000000000, .tv_nsec = due % 1000000000};
    int e;
    do {
        e = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL);
    } while (e == EINTR);
    if (e)
        abort();
}
/* Independent 10 kHz mutator. No rescheduling relative to completion,
 * including when the OS or a collection keeps several samples waiting. */
static void *probe(void *unused) {
    pl_store *s = session.store;
    uint64_t start = pulse_start = timestamp_ns();
    while (atomic_load(&run) && pulses < LIMIT * 48) {
        uint64_t due = start + pulses * 100000;
        until(due);
        uint64_t a = timestamp_ns();
        pl_store_mutator_enter(s);
        uint64_t b = timestamp_ns();
        pl_store_mutator_leave(s);
        pulse_wait[pulses] = b - a;
        pulse_lag[pulses++] = b - due;
    }
    return NULL;
}
#ifdef GC2_EDEN
bool __real_pl_store_gc_poll(pl_store *);
#define poll_once __real_pl_store_gc_poll
#else
#define poll_once pl_store_gc_poll
#endif
static void *collector(void *unused) {
    pl_store *s = session.store;
    while (atomic_load(&run) && ncycles < LIMIT) {
        if (!atomic_load(&sequence))
            continue;
        if (automatic) {
            pl_store_gc_request(s);
            while (!poll_once(s)) {
                if (!atomic_load(&run)) return NULL;
                struct timespec yield = {.tv_nsec = 100000};
                nanosleep(&yield, NULL);
            }
        } else
            pl_store_gc_collect(s);
        atomic_store(&marking, true);
        pl_store_gc_wait(s);
        atomic_store(&marking, false);
        pl_gc2_stats g = pl_store_gc_stats(s);
        cuts[ncycles] = g.pause_start_ns;
        pauses[ncycles] = g.pause_ns;
        cycles[ncycles++] = g.cycle_ns;
        struct timespec ts = {.tv_nsec = 3000000};
        nanosleep(&ts, NULL);
    }
    return NULL;
}

static int cmp(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}
static void summary(const char *name, uint64_t *v, size_t n) {
    if (!n)
        return;
    qsort(v, n, sizeof(*v), cmp);
    printf("%s n=%zu p50=%.2f p95=%.2f p99.9=%.2f max=%.2f us\n", name, n, v[n / 2] / 1e3,
           v[(95 * n - 1) / 100] / 1e3, v[(999 * n - 1) / 1000] / 1e3, v[n - 1] / 1e3);
}
/* Even if the thread was descheduled for an entire cut, charge the
 * remaining gate time to every intended arrival in that interval. This
 * is an upper bound on suspension due to the gate alone. */
static void exposure(const char *label, uint64_t start, uint64_t hz, size_t n) {
    uint64_t *v = calloc(n, sizeof(*v));
    size_t affected = 0;
    for (size_t i = 0, k = 0; i < n; i++) {
        uint64_t due = start + (i * 1000000000ull) / hz;
        while (k < ncycles && cuts[k] + pauses[k] <= due)
            k++;
        if (k < ncycles && cuts[k] <= due) {
            v[i] = cuts[k] + pauses[k] - due;
            affected++;
        }
    }
    printf("%s affected=%zu ", label, affected);
    summary("scheduled-gate", v, n);
    free(v);
}
static void pins(pl_root_visit visit, void *ctx, void *src) {
    PinSession *s = src;
    visit(&s->entry, ctx);
    visit(&s->root_pin, ctx);
}
static void prepare(const char *path, const char *count, const char *mode) {
    automatic = !strcmp(mode, "poll");
    control = !strcmp(mode, "control");
    samples = strtoul(count, NULL, 10);
    if ((!automatic && !control && strcmp(mode, "force")) || samples > LIMIT || !samples ||
        (control && (samples > 240 || joined)))
        abort();
    open_session(path);
    // Match the native session build without changing Eden's actor heaps.
    pl_heap_set_reuse_limit(session.heap, (4u << 20) / sizeof(pl_cell));
    pl_store *s = session.store;
    pl_store_gc_add_roots(s, pins, &session);
    pl_heap *h = pl_heap_new(1u << 20, s);
    geo = pl_thread_new(h);
    frame(0);
    frame(1);
    frame(2);
    commit(0);
    pl_gc_freeze(geo->heap);
    pl_gc_publish(session.heap);
    pl_store_gc_collect(s);
    pl_store_gc_wait(s);
}

static void *measure(void *unused) {
    pl_store *s = session.store;
    size_t n = samples;
    while (joined && atomic_load(&replies) < 1000) {
        struct timespec nap = {.tv_nsec = 500000};
        nanosleep(&nap, NULL);
    }
    size_t first = atomic_load(&replies), last = first, active = 0;
    unsigned before[500];
    for (unsigned id = 0; id < 500; ++id) before[id] = atomic_load(&members[id]);
    pl_gc2_stats base = pl_store_gc_stats(s);
    pthread_t gc, worker, sentinel;
    atomic_store(&run, true);
    if (pthread_create(&worker, NULL, geometry, NULL) || pthread_create(&sentinel, NULL, probe, NULL) ||
        (!control && pthread_create(&gc, NULL, collector, NULL)))
        abort();
    while (!atomic_load(&started)) {
    }
    size_t overlap = 0, both = 0, miss = 0, backlog = 0;
    uint64_t start = frame_start = timestamp_ns();
    for (size_t i = 0; i < n; i++) {
        uint64_t due = start + i * 1000000000ull / 240;
        until(due);
        uint64_t a = timestamp_ns();
        pl_store_mutator_enter(s);
        uint64_t admitted = timestamp_ns();
        pl_gc_thaw(session.heap);
        uint64_t b = timestamp_ns();
        size_t now = atomic_load(&replies);
        if (now != last) ++active;
        last = now;
        if (atomic_load(&marking)) {
            overlap++;
            if (atomic_load(&building))
                both++;
        }
        lock_time = &locks[i];
        frame((int)i + 3);
        lock_time = NULL;
        uint64_t complete = timestamp_ns();
        pl_gc_publish(session.heap);
        publish[i] = timestamp_ns() - complete;
        lock_time = &locks[i];
        pl_store_mutator_leave(s);
        lock_time = NULL;
        uint64_t c = timestamp_ns();
        gates[i] = admitted - a;
        reclaim[i] = b - admitted;
        blocked[i] = b - a + locks[i];
        charged[i] = blocked[i] + publish[i];
        late[i] = a - due;
        elapsed[i] = c - a;
        wall[i] = c - due;
        if (wall[i] > 4166666)
            miss++;
        size_t pending = pl_store_gc_stats(s).pending_spans;
        if (pending > backlog)
            backlog = pending;
    }
    unsigned distinct = 0;
    for (unsigned id = 0; id < 500; ++id) distinct += atomic_load(&members[id]) != before[id];
    atomic_store(&run, false);
    pthread_join(worker, NULL);
    pthread_join(sentinel, NULL);
    if (!control)
        pthread_join(gc, NULL);
    double seconds = (timestamp_ns() - start) / 1e9;
    pl_gc2_stats end = pl_store_gc_stats(s);
    atomic_store(&exclusive, false);
    struct rusage usage;
    getrusage(RUSAGE_SELF, &usage);
    printf("frames=%zu late=%zu commits=%u during_gc=%zu simultaneous=%zu seconds=%.3f\n", n, miss,
           atomic_load(&sequence), overlap, both, seconds);
    /* Correlate observed stalls with the most recent completed gate.
     * A negative delta means arrival before it reopened. */
    for (size_t i = 0, k = 0; i < n && ncycles; ++i) {
        uint64_t a = frame_start + i * 1000000000ull / 240 + late[i];
        while (k + 1 < ncycles && cuts[k + 1] <= a + gates[i]) ++k;
        if (charged[i] > 100000)
            printf("slow %zu gate=%.2f thaw=%.2f locks=%.2f publish=%.2f cut=%.2f delta=%.2f us\n",
                   i, gates[i] / 1e3, reclaim[i] / 1e3, locks[i] / 1e3, publish[i] / 1e3,
                   pauses[k] / 1e3, ((int64_t)a - (int64_t)(cuts[k] + pauses[k])) / 1e3);
    }
    exposure("probe", pulse_start, 10000, pulses);
    exposure("slider", frame_start, 240, n);
    summary("pulse-wait", pulse_wait, pulses);
    summary("pulse-deadline", pulse_lag, pulses);
    summary("gate", gates, n);
    summary("heap-handoff", reclaim, n);
    summary("locks-after-entry", locks, n);
    summary("gate-and-locks", blocked, n);
    summary("publish", publish, n);
    summary("total-gc-work", charged, n);
    summary("dispatch", elapsed, n);
    summary("lateness", late, n);
    summary("deadline-to-result", wall, n);
    summary("pause", pauses, ncycles);
    summary("collection", cycles, ncycles);
    printf("alloc=%.1f MiB/s reclaimed=%.1f MiB/s highRSS=%ld KiB pending_peak=%zu pending_end=%zu "
           "verified=%lu excess=%lu reserves=%lu young=%lu\n",
           (end.allocated_total - base.allocated_total) / seconds / 1048576,
           (end.reclaimed_bytes - base.reclaimed_bytes) / seconds / 1048576, usage.ru_maxrss, backlog,
           end.pending_spans, end.verified, end.excess_bytes, end.reserve_hits, end.young_collections);
    printf("deferred=%lu max_deferred_us=%.2f\n", end.deferred, end.max_deferred_ns / 1e3);
    if (joined) {
        printf("actors=%u actor_replies=%zu intervals_with_replies=%zu collections=%zu\n",
               distinct, last - first, active, end.collections - base.collections);
        if (distinct != 500 || !both || !ncycles || end.collections - base.collections != ncycles)
            abort();
    }
    fflush(stdout);
    return NULL;
}

static void finish(void) {
    pl_store *s = session.store;
    pl_heap *h = geo->heap;
    pl_thread_free(geo);
    pl_heap_free(h);
    pl_store_gc_del_roots(s, pins, &session);
    if (joined)
        session.store = NULL;
    goo_close(&session);
}

#ifdef GC2_EDEN
/* Link only into the disposable Wisp used by the test. Eden's own Foil
 * coordinator validates the reply stream, including duplicates and generations. */
/* Match Goobase: never compile a missing law on the input thread. */
void *__real_pl_store_code_demand(pl_store *, pl_val);
void *__real_pl_store_code_demand_callee(pl_store *, pl_val);
void *__wrap_pl_store_code_demand(pl_store *s, pl_val v) {
    return gui ? NULL : __real_pl_store_code_demand(s, v);
}
void *__wrap_pl_store_code_demand_callee(pl_store *s, pl_val v) {
    return gui ? NULL : __real_pl_store_code_demand_callee(s, v);
}

void __real_pl_thread_deposit(pl_thread *, pl_val);
void __wrap_pl_thread_deposit(pl_thread *t, pl_val v) {
    if (joined && pl_heap_store(t->heap) == session.store && goo_count(v) == 2) {
        pl_val view = goo_at(v, 0);
        if (goo_count(view) == 7 && goo_at(view, 6) == 200 && goo_at(view, 0) < 500) {
            atomic_fetch_add(&members[goo_at(view, 0)], 1);
            atomic_fetch_add(&replies, 1);
        }
    }
    __real_pl_thread_deposit(t, v);
}

bool __wrap_pl_store_gc_poll(pl_store *s) {
    // Let the measurement thread account for every cycle during the test.
    return atomic_load(&exclusive) && s == session.store ? false : __real_pl_store_gc_poll(s);
}
er_drive_status __real_er_mt_executor_drive(er_mt_executor *, er_actor *);
er_drive_status __wrap_er_mt_executor_drive(er_mt_executor *exec, er_actor *root) {
    if (!getenv("GC2_GALLERY") || access("src/mounts/actors/actors.foil", R_OK))
        return __real_er_mt_executor_drive(exec, root);
    joined = true;
    session.store = pl_heap_store(er_actor_thread(root)->heap);
    prepare(getenv("GC2_GALLERY"), getenv("GC2_COUNT"), getenv("GC2_MODE"));
    atomic_store(&exclusive, true);
    pthread_t ui;
    if (pthread_create(&ui, NULL, measure, NULL)) abort();
    er_drive_status status = __real_er_mt_executor_drive(exec, root);
    pthread_join(ui, NULL);
    finish();
    return status;
}
#else
int main(int argc, char **argv) {
    if (argc != 4) return 1;
    prepare(argv[1], argv[2], argv[3]);
    measure(NULL);
    finish();
}
#endif
