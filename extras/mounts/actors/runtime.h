// Native host for /stdlib/runtime/shared. A runtime borrows one rooted program
// and one passive thread. Workers own the actor heaps. One reader drains all
// replies, even if another actor never becomes idle.
#pragma once
#include <enki/actor.h>
#include <plan/build.h>
#include <stdlib.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>

typedef struct ShrineRuntime ShrineRuntime;
typedef struct ShrinePort ShrinePort;
typedef void (*ShrineReceive)(void *, pl_val);
typedef struct Publication {
    pl_val value;
    struct Publication *next;
} Publication;

struct ShrinePort {
    ShrineRuntime *runtime;
    size_t slot;
    void *context;
    ShrineReceive done, wake;
    void (*dispatch)(ShrinePort *);
    void (*pump)(void *);
    pl_val reply, current;
    Publication *first, *last, *before_reply;
    unsigned receiving; // Includes a returning worker until its acknowledgement is enqueued.
    bool waiting;
    const char *address; // Optional, borrowed until detach on the owner thread.
    uint64_t replies;
};

struct ShrineRuntime {
    pl_store *store;
    er_scheduler *scheduler;
    er_mt_executor *executor;
    er_actor *inbox, *service;
    int fd;
    pthread_t reader;
    pthread_mutex_t lock;
    pthread_cond_t changed;
    ShrinePort **ports;
    size_t count;
};

// The mailbox holds its payload through take. Before the next take, transfer
// the result into this root set. Never hold lock while entering a mutator.
static void shrine_roots(pl_root_visit visit, void *gc, void *ctx) {
    ShrineRuntime *r = ctx;
    pthread_mutex_lock(&r->lock);
    for (size_t i = 0; i < r->count; ++i) {
        ShrinePort *p = r->ports[i];
        if (!p) continue;
        pl_visit_delivery(visit, gc, PL_ROOT_REPLY, &p->reply);
        pl_visit_delivery(visit, gc, PL_ROOT_CURRENT, &p->current);
        for (Publication *v = p->first; v; v = v->next)
            pl_visit_delivery(visit, gc, PL_ROOT_QUEUED, &v->value);
    }
    pthread_mutex_unlock(&r->lock);
}

static void *shrine_reader(void *ctx) {
    ShrineRuntime *r = ctx;
    struct pollfd fd = { .fd = r->fd, .events = POLLIN };
    for (;;) {
        if (poll(&fd, 1, -1) < 0) {
            if (errno == EINTR) continue;
            abort();
        }
        pl_val envelope;
        while (er_mailbox_take(r->inbox, &envelope)) {
            if (!envelope) return NULL; // final host injection after joining workers
            pl_cell *row = pl_as(PL_TAG_APP, envelope);
            if (!row || pl_app_n(row) != 3) abort();
            pl_val *fields = pl_app_args(row);
            size_t slot = fields[0];
            pl_val value = fields[2];
            pthread_mutex_lock(&r->lock);
            ShrinePort *p = slot < r->count ? r->ports[slot] : NULL;
            if (p && p->dispatch) {
                // The owner acknowledges return over the same immutable
                // port. Keep the inbox free even when the device blocks.
                if (p->waiting && !fields[1] && value == p->replies + 1) {
                    p->waiting = false;
                    ++p->receiving;
                    pthread_mutex_unlock(&r->lock);
                    p->dispatch(p);
                    pthread_mutex_lock(&r->lock);
                }
            } else if (p) {
                ShrineReceive callback;
                if (fields[1]) {
                    Publication *v = malloc(sizeof(*v));
                    if (!v) abort();
                    *v = (Publication){ .value = value };
                    if (p->last) p->last->next = v;
                    else p->first = v;
                    p->last = v;
                    callback = p->wake;
                } else {
                    // Preserve the cut between publications preceding a
                    // synchronous host response and later edits.
                    p->before_reply = p->last;
                    // The passive inbox roots the envelope through the callback.
                    // Only a synchronous borrower needs it after the next take.
                    p->reply = p->done ? 0 : value;
                    ++p->replies;
                    p->waiting = false;
                    callback = p->done;
                    p->done = NULL;
                }
                if (callback) {
                    p->receiving = true;
                    pthread_mutex_unlock(&r->lock);
                    callback(p->context, value);
                    pthread_mutex_lock(&r->lock);
                    p->receiving = false;
                }
                pthread_cond_broadcast(&r->changed);
            }
            pthread_mutex_unlock(&r->lock);
        }
        er_mailbox_release(r->inbox);
    }
}

// Host calls are serialized per port. Slot zero belongs to the Eden prompt.
static ShrinePort *shrine_attach(ShrineRuntime *r, void *ctx, ShrineReceive wake) {
    ShrinePort *p = calloc(1, sizeof(*p));
    if (!p) return NULL;
    p->runtime = r;
    p->context = ctx;
    p->wake = wake;
    pthread_mutex_lock(&r->lock);
    ShrinePort **ports = realloc(r->ports, (r->count + 1) * sizeof(*ports));
    if (!ports) {
        pthread_mutex_unlock(&r->lock);
        free(p);
        return NULL;
    }
    r->ports = ports;
    p->slot = r->count;
    r->ports[r->count++] = p;
    pthread_mutex_unlock(&r->lock);
    return p;
}

static void shrine_detach(ShrinePort *p) {
    if (!p) return;
    ShrineRuntime *r = p->runtime;
    pthread_mutex_lock(&r->lock);
    if (p->dispatch) p->waiting = false;
    while (p->receiving) pthread_cond_wait(&r->changed, &r->lock);
    r->ports[p->slot] = NULL;
    pthread_mutex_unlock(&r->lock);
    while (p->first) {
        Publication *v = p->first;
        p->first = v->next;
        free(v);
    }
    free(p);
}

static void shrine_free(ShrineRuntime *r) {
    if (!r) return;
    if (r->executor) {
        // Stop granting new borrows before shutdown. A reader may still
        // have deliveries queued after the executor joins its workers.
        for (size_t i = 1; i < r->count; ++i)
            if (r->ports[i] && r->ports[i]->dispatch) shrine_detach(r->ports[i]);
        er_mt_executor_free(r->executor);
        er_scheduler_inject(r->scheduler, r->inbox, 0);
        pthread_join(r->reader, NULL);
    }
    for (size_t i = 0; i < r->count; ++i) shrine_detach(r->ports[i]);
    pl_store_gc_del_roots(r->store, shrine_roots, r);
    er_scheduler_free(r->scheduler);
    pthread_cond_destroy(&r->changed);
    pthread_mutex_destroy(&r->lock);
    free(r->ports);
    free(r);
}

static ShrineRuntime *shrine_start(pl_thread *host, pl_val start, pl_val prompts, unsigned workers) {
    ShrineRuntime *r = calloc(1, sizeof(*r));
    if (!r) return NULL;
    pthread_mutex_init(&r->lock, NULL);
    pthread_cond_init(&r->changed, NULL);
    r->store = pl_heap_store(host->heap);
    r->scheduler = er_scheduler_new(r->store, (er_config){.heap_cells = 1u << 17});
    pl_store_gc_add_roots(r->store, shrine_roots, r);
    r->inbox = er_scheduler_adopt(r->scheduler, host);
    r->fd = er_mailbox_watch(r->inbox);
    if (r->fd < 0 || !shrine_attach(r, NULL, NULL)) goto failed;
    pl_store_mutator_enter(r->store);
    r->service = er_scheduler_actor(r->scheduler);
    pl_thread *t = er_actor_thread(r->service);
    pl_cell *closure = pl_as(PL_TAG_APP, start);
    unsigned n = closure ? pl_app_n(closure) : 0;
    pl_gc_reserve(t, PL_APP_CELLS(n + 1) + PL_APP_CELLS(n + 2));
    pl_vpush(t, pl_mk_app_snoc(t, start, prompts));
    pl_val reply = er_actor_handle(r->service, r->inbox);
    pl_val fn = pl_mk_app_snoc(t, t->vstack[t->vsp - 1], reply);
    --t->vsp;
    er_actor_start(r->service, fn);
    pl_store_mutator_leave(r->store);
    if (pthread_create(&r->reader, NULL, shrine_reader, r)) goto failed;
    r->executor = er_mt_executor_new(r->scheduler, (er_mt_config){.workers = workers});
    er_mt_executor_listen(r->executor);
    return r;
failed:
    shrine_free(r);
    return NULL;
}

// Call inside the sending thread's mutator scope. Leave before waiting.
static void shrine_post(ShrinePort *p, pl_val message, ShrineReceive done) {
    ShrineRuntime *r = p->runtime;
    pthread_mutex_lock(&r->lock);
    if (p->waiting) abort();
    p->waiting = true;
    p->done = done;
    p->reply = 0;
    pthread_mutex_unlock(&r->lock);
    er_scheduler_inject(r->scheduler, r->service, message);
}

static pl_val shrine_wait(ShrinePort *p) {
    ShrineRuntime *r = p->runtime;
    pthread_mutex_lock(&r->lock);
    while (p->waiting) {
        // An embedded evaluator may ask the waiting owner for a sample.
        // Never enter the owner or PLAN while holding the mailbox lock.
        if (p->pump && p->first) {
            pthread_mutex_unlock(&r->lock);
            p->pump(p->context);
            pthread_mutex_lock(&r->lock);
        } else pthread_cond_wait(&r->changed, &r->lock);
    }
    pl_val reply = p->reply;
    pthread_mutex_unlock(&r->lock);
    return reply;
}

static pl_val shrine_next(ShrinePort *p, bool prior) {
    ShrineRuntime *r = p->runtime;
    pthread_mutex_lock(&r->lock);
    Publication *v = prior && !p->before_reply ? NULL : p->first;
    if (v == p->before_reply) p->before_reply = NULL;
    p->current = v ? v->value : 0;
    if (v) {
        p->first = v->next;
        if (!p->first) p->last = NULL;
        free(v);
    }
    pthread_mutex_unlock(&r->lock);
    return p->current;
}
