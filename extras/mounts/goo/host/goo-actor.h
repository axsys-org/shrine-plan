// One packaged Shrine program per application. Only the main thread builds
// messages on input. The Enki workers never borrow a caller's working heap.
#include "shrine-runtime.h"

typedef struct {
    PinSession *input;
    ShrineRuntime *live;
    void *context;
    unsigned (*sample)(void *, PinSession *, pl_val);
    void (*wake)(void *);
} GooRuntime;

typedef struct {
    PinSession *input;
    ShrinePort *port;
    char *name;
    void *context;
    void (*call)(void *);
} GooActor;

// Acknowledge on the original port. No access to the owner thread's VM.
static void return_foot(void *ctx) {
    ShrinePort *p = ctx;
    GooActor *a = p->context;
    ShrineRuntime *r = p->runtime;
    a->call(a->context);
    pthread_mutex_lock(&r->lock);
    ++p->replies;
    pthread_mutex_unlock(&r->lock);
    er_scheduler_inject(r->scheduler, r->service, p->reply);
    pthread_mutex_lock(&r->lock);
    --p->receiving;
    pthread_cond_broadcast(&r->changed);
    pthread_mutex_unlock(&r->lock);
}

static void dispatch_foot(ShrinePort *p) {
    er_mt_executor_blocking(p->runtime->executor, return_foot, p);
}

// Report only on demand. Never allocate PLAN data under the mailbox lock.
unsigned goo_runtime_jobs(GooRuntime *r, PinSession *s) {
    unsigned count = 0;
    pthread_mutex_lock(&r->live->lock);
    // The owner cannot detach a port during this sample. Count publications
    // only on request, keeping a read-only inspector off the event path.
    for (size_t i = 1; i < r->live->count; ++i) {
        ShrinePort *p = r->live->ports[i];
        if (!p || !p->address) continue;
        uint64_t replies = p->replies, waiting = p->dispatch ? p->receiving != 0 : p->waiting;
        uint64_t queued = p->dispatch && p->waiting;
        for (Publication *v = p->first; v; v = v->next) ++queued;
        pthread_mutex_unlock(&r->live->lock);
        goo_str(s, p->address, strlen(p->address));
        goo_nat(s, waiting); goo_nat(s, queued); goo_nat(s, replies);
        goo_wrap(s, 0, 4);
        ++count;
        pthread_mutex_lock(&r->live->lock);
    }
    pthread_mutex_unlock(&r->live->lock);
    return count;
}

void goo_runtime_close(GooRuntime *r) {
    if (!r) return;
    shrine_free(r->live);
    if (r->input) goo_destroy(r->input);
    free(r);
}

GooRuntime *goo_runtime_open(const uint8_t *payload, size_t len, const uint8_t *hash) {
    GooRuntime *r = calloc(1, sizeof(*r));
    if (!r) return NULL;
    PinSession *s = r->input = goo_create();
    if (!s || goo_open(s, payload, len, hash)) goto failed;
    pl_val ops = goo_at(s->entry, 0), start = goo_at(ops, 0);
    pl_cell *rows = pl_as(PL_TAG_APP, goo_at(s->entry, 1));
    // The optional Eden compiler evaluates new expressions. Permit lazy P6
    // for that closure before attaching the precompiled model program.
    if (goo_count(goo_at(ops, 1))) pl_store_use_native_compiler(s->store);
    if (!rows || goo_count(ops) != 2 || !attach_code(s, rows, start, 3, "runtime")) goto failed;
    pl_vpush(s->thread, s->root_pin);
    r->live = shrine_start(s->thread, start, goo_at(ops, 1), 4);
    if (r->live) return r;
failed:
    goo_runtime_close(r);
    return NULL;
}

GooActor *goo_actor_open(GooRuntime *r, const char *name, void *context, ShrineReceive wake) {
    GooActor *a = calloc(1, sizeof(*a));
    if (!a) return NULL;
    a->input = r->input;
    a->name = strdup(name);
    if (a->name && (a->port = shrine_attach(r->live, context, wake))) return a;
    free(a->name);
    free(a);
    return NULL;
}

void goo_actor_close(GooActor *a) {
    if (!a) return;
    shrine_detach(a->port);
    free(a->name);
    free(a);
}

PinSession *goo_actor_begin(GooActor *a) {
    PinSession *s = a->input;
    pl_store_mutator_enter(s->store);
    goo_nat(s, a->port->slot);
    if (!a->port->address) {
        a->port->address = a->name;
        goo_str(s, a->name, strlen(a->name));
    } else goo_nat(s, 0);
    return s;
}

static pl_val freeze_input(PinSession *s) {
    pl_thread *t = s->thread;
    goo_wrap(s, 0, 3);
    t->result = pl_nf(t, t->vstack[t->vsp - 1]);
    pl_val message = pl_store_snapshot_normal(t, t->result);
    --t->vsp;
    t->result = 0;
    return message;
}

// The immutable envelope is rooted once. A wake may come from a shader
// subscription on the reader thread, which cannot use the owner's VM.
GooActor *goo_foot_open(GooRuntime *r, const char *name, void *ctx, void (*call)(void *)) {
    if (!r) return NULL;
    char address[128];
    int n = snprintf(address, sizeof address, "/io/foot/%s/%zu", name, r->live->count);
    if (n < 0 || (size_t)n >= sizeof address) return NULL;
    GooActor *a = goo_actor_open(r, address, ctx, NULL);
    if (!a) return NULL;
    PinSession *s = goo_actor_begin(a);
    goo_nat(s, 1);
    a->context = ctx;
    a->call = call;
    a->port->context = a;
    a->port->dispatch = dispatch_foot;
    a->port->current = freeze_input(s);
    pl_store_mutator_leave(s->store);
    goo_actor_begin(a);
    goo_nat(s, 2);
    a->port->reply = freeze_input(s);
    pl_store_mutator_leave(s->store);
    return a;
}

bool goo_foot_signal(GooActor *a, bool check_only) {
    if (!a) return false;
    ShrinePort *p = a->port;
    ShrineRuntime *r = p->runtime;
    pthread_mutex_lock(&r->lock);
    bool busy = p->waiting || p->receiving;
    bool post = !check_only && !p->waiting;
    if (post) p->waiting = true;
    pthread_mutex_unlock(&r->lock);
    if (post) er_scheduler_inject(r->scheduler, r->service, p->current);
    return check_only ? busy : true;
}

// Session-owned services outlive their subscribers. A private service
// instead receives a final 0, ordered after any pending request. Never wait
// for a network reply on close. Ports are monotonic within a runtime.
void goo_actor_detach(GooActor *a) {
    if (a && a->port->address) {
        PinSession *s = a->input;
        pl_store_mutator_enter(s->store);
        goo_nat(s, 0);
        goo_str(s, "detach", 6);
        goo_nat(s, a->port->slot);
        er_scheduler_inject(a->port->runtime->scheduler, a->port->runtime->service, freeze_input(s));
        pl_store_mutator_leave(s->store);
    }
    goo_actor_close(a);
}

static pl_val post_input(PinSession *s, ShrinePort *port, ShrineReceive done) {
    shrine_post(port, freeze_input(s), done);
    pl_store_mutator_leave(s->store);
    return done ? 0 : shrine_wait(port);
}

// Probe requests use the prompt's publication lane. Only the owner thread
// reads native allocations and builds the reply, never the mailbox reader.
static void probe_event(GooRuntime *r, pl_val request) {
    PinSession *s = r->input;
    pl_store_mutator_enter(s->store);
    goo_nat(s, 0);
    if (request) {
        goo_str(s, "resources", 9);
        goo_wrap(s, 0, r->sample(r->context, s, request));
    } else {
        goo_str(s, "observe", 7);
        goo_nat(s, 0);
    }
    er_scheduler_inject(r->live->scheduler, r->live->service, freeze_input(s));
    pl_store_mutator_leave(s->store);
}

void goo_runtime_poll(GooRuntime *r) {
    if (!r->sample) return;
    pl_val request = shrine_next(r->live->ports[0], false);
    if (request) probe_event(r, request);
}

static void probe_pump(void *ctx) { goo_runtime_poll(ctx); }
static void probe_wake(void *ctx, pl_val ignored) {
    (void)ignored;
    GooRuntime *r = ctx;
    if (r->wake) r->wake(r->context);
}

void goo_runtime_observe(GooRuntime *r, void *ctx, unsigned (*sample)(void *, PinSession *, pl_val), void (*wake)(void *)) {
    r->context = ctx;
    r->sample = sample;
    r->wake = wake;
    ShrinePort *p = r->live->ports[0];
    p->context = r;
    p->wake = probe_wake;
    p->pump = probe_pump;
    probe_event(r, 0);
}

pl_val goo_actor_send(GooActor *a, unsigned fields, ShrineReceive done) {
    goo_wrap(a->input, 0, fields);
    return post_input(a->input, a->port, done);
}

pl_val goo_actor_next(GooActor *a, bool prior) { return shrine_next(a->port, prior); }

pl_val goo_runtime_eval(GooRuntime *r, const char *source) {
    PinSession *s = r->input;
    pl_store_mutator_enter(s->store);
    goo_nat(s, 0);
    if (source) goo_nat(s, 0);
    else goo_str(s, "stdin", 5);
    if (source) goo_str(s, source, strlen(source));
    else goo_nat(s, 0);
    return post_input(s, r->live->ports[0], NULL);
}

void goo_runtime_collect(GooRuntime *r) {
    pl_store_gc_collect(r->input->store);
    pl_store_gc_wait(r->input->store);
}

// Let the shared executor start collection at a safe boundary. Explicit
// full collections and waiting for the sweep belong outside the frame loop.
void goo_runtime_request_gc(GooRuntime *r) {
    pl_store_gc_request(r->input->store);
}

uint64_t goo_runtime_drain_gc(GooRuntime *r) {
    pl_store_gc_wait(r->input->store);
    return pl_store_gc_stats(r->input->store).collections;
}
