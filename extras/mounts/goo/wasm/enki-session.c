// A resident pure PLAN call boundary, linked with the same evaluator as Wisp.
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "plan/eval.h"
#include "plan/nat.h"
#include "plan/store.h"

bool foil_json_write(FILE *f, pl_val v);

typedef struct PinSession {
    pl_store *store;
    pl_heap *heap;
    pl_thread *thread;
    pl_val root_pin, entry;
    size_t base;
    unsigned current;
    char error[256];
    uint8_t *out;
    size_t out_size;
} PinSession;

#ifdef ENKI_WASM
size_t goobase_store_capacity;
#endif

static void goo_close(PinSession *s) {
    if (s->thread) pl_thread_free(s->thread);
    if (s->heap) pl_heap_free(s->heap);
    if (s->store) pl_store_free(s->store);
    s->thread = NULL;
    s->heap = NULL;
    s->store = NULL;
    s->entry = s->root_pin = 0;
    free(s->out);
    s->out = NULL;
    s->out_size = 0;
}

static int pin_open_sized(PinSession *s, const uint8_t *payload, size_t len, const uint8_t *hash, size_t cells) {
    goo_close(s);
    s->base = s->current = 0;
    s->error[0] = 0;
#ifdef ENKI_WASM
    // Only the WASM allocator has a configurable region cap.
    for (goobase_store_capacity = 8u << 20; ; goobase_store_capacity *= 2) {
        s->store = pl_store_new_bundle(payload, len, hash, &s->entry, s->error, sizeof(s->error));
        if (s->store) break;
        if (goobase_store_capacity >= (64u << 20) || !strstr(s->error, "exceeds gc2 capacity")) return 1;
    }
#else
    s->store = pl_store_new_bundle(payload, len, hash, &s->entry, s->error, sizeof(s->error));
    if (!s->store) return 1;
#endif
    s->root_pin = s->entry;
    // No on-demand P6 compilation on an input thread. The native workspace
    // separately installs its verified, ahead-of-time viewport code.
    pl_store_disable_compiler(s->store);
    // A compiled Foil closure can be a partial application or nested pin.
    // Unwrap its storage envelope as Wisp does in boot_repl_fun.
    pl_cell *pin;
    while ((pin = pl_as(PL_TAG_PIN, s->entry)) && !pl_as(PL_TAG_LAW, pl_pin_body(pin)))
        s->entry = pl_pin_body(pin);
    s->heap = pl_heap_new(cells, s->store);
    s->thread = pl_thread_new(s->heap);
    return 0;
}

int goo_open(PinSession *s, const uint8_t *payload, size_t len, const uint8_t *hash) {
    return pin_open_sized(s, payload, len, hash, 1u << 17);
}

const char *goo_error(const PinSession *s) { return s->error; }
const uint8_t *goo_output(const PinSession *s) { return s->out; }
size_t goo_output_size(const PinSession *s) { return s->out_size; }

// Read immutable, verified bundle objects only. Follow child ordinals, never
// pointers supplied by the caller. This runs no PLAN code and retains no heap roots.
int goo_inspect(PinSession *s, size_t depth, const uint32_t *path, uint32_t start) {
    if (!s->thread || depth > 256) {
        snprintf(s->error, sizeof(s->error), "Invalid pin inspection");
        return 1;
    }
    pl_val v = s->root_pin;
    for (size_t i = 0; i < depth; i++) {
        pl_cell *p = pl_as(PL_TAG_PIN, v);
        if (!p || path[i] >= pl_pin_npins(p)) {
            snprintf(s->error, sizeof(s->error), "No pin at this path");
            return 1;
        }
        v = pl_pin_subpins(p)[path[i]];
    }
    pl_cell *p = pl_as(PL_TAG_PIN, v);
    if (!p || start > pl_pin_npins(p)) {
        snprintf(s->error, sizeof(s->error), "Pin page out of range");
        return 1;
    }
    // A page is [self hash, count, body kind, effective arity, child hashes...].
    const uint32_t count = pl_pin_npins(p);
    const uint32_t length = count - start > 32 ? 32 : count - start;
    const size_t size = 44 + length * 32;
    uint8_t *buffer = realloc(s->out, size);
    if (!buffer) { snprintf(s->error, sizeof(s->error), "No memory for pin page"); return 1; }
    s->out = buffer;
    s->out_size = size;
    memcpy(s->out, pl_pin_hash_bytes(p), 32);
    pl_val body = pl_pin_body(p);
    while (pl_as(PL_TAG_PIN, body)) body = pl_pin_body(pl_ptr(body));
    uint32_t kind = 0, arity = 0;
    if (pl_as(PL_TAG_LAW, body)) { kind = 1; arity = pl_law_arity(pl_ptr(body)); }
    if (pl_as(PL_TAG_APP, body)) { kind = 2; arity = pl_app_need(pl_ptr(body)); }
    memcpy(s->out+32,&count,4);
    memcpy(s->out+36,&kind,4);
    memcpy(s->out+40,&arity,4);
    for (uint32_t i = 0; i < length; i++) {
        pl_cell *child = pl_ptr(pl_pin_subpins(p)[start+i]);
        memcpy(s->out + 44 + i*32, pl_pin_hash_bytes(child), 32);
    }
    return 0;
}

static int pin_apply(PinSession *s, pl_val fn, size_t base) {
    pl_thread_start_apply(s->thread, fn, s->thread->vsp - base, s->thread->vstack + base);
    pl_run_status status;
    do { status = pl_thread_run(s->thread, 10000000); } while (status == PL_RUN_YIELDED);
    if (status == PL_RUN_DONE && !pl_is_nat(pl_thread_result(s->thread))) {
        pl_thread_start_nf(s->thread, pl_thread_result(s->thread));
        do { status = pl_thread_run(s->thread, 10000000); } while (status == PL_RUN_YIELDED);
    }
    if (status == PL_RUN_BLOCKED) pl_thread_abandon(s->thread);
    s->thread->vsp = base;
    if (status != PL_RUN_DONE) {
        snprintf(s->error, sizeof(s->error), "PLAN call failed: %s",
                 status == PL_RUN_BLOCKED ? "unexpected effect" :
                 s->thread->exn_msg ? s->thread->exn_msg : "exception");
        return 1;
    }
    return 0;
}

static int pin_run(PinSession *s, size_t base) {
    return pin_apply(s, s->entry, base);
}

#ifndef ENKI_WASM
PinSession *goo_create(void) { return calloc(1, sizeof(PinSession)); }

void goo_destroy(PinSession *s) {
    if (!s) return;
    goo_close(s);
    free(s);
}
#else
// One independent linear memory per WebAssembly instance. Keep the reactor ABI.
static PinSession module;
int pin_open(const uint8_t *p, size_t n, const uint8_t *hash) { return goo_open(&module, p, n, hash); }
void pin_close(void) { goo_close(&module); }
int pin_inspect(size_t n, const uint32_t *path, uint32_t start) { return goo_inspect(&module, n, path, start); }
const char *pin_error(void) { return goo_error(&module); }
const uint8_t *pin_output(void) { return goo_output(&module); }
size_t pin_output_size(void) { return goo_output_size(&module); }

static int pin_write(PinSession *s, pl_val reply) {
    if (!pl_is_nat(reply)) {
        char *data = NULL;
        size_t size = 0;
        FILE *stream = open_memstream(&data, &size);
        if (!stream) { snprintf(s->error, sizeof(s->error), "No memory for result"); return 1; }
        bool valid = foil_json_write(stream, reply);
        if (fclose(stream) || !valid) {
            free(data);
            snprintf(s->error, sizeof(s->error), "Expected a Foil JSON value");
            return 1;
        }
        free(s->out);
        s->out = (uint8_t *)data;
        s->out_size = size;
        return 0;
    }
    size_t len = pl_nat_byte_len(reply);
    uint8_t *buffer = realloc(s->out, len ? len : 1);
    if (!buffer) { snprintf(s->error, sizeof(s->error), "No memory for result"); return 1; }
    s->out = buffer;
    s->out_size = len;
    for (size_t i = 0; i < len; i++) s->out[i] = pl_nat_byte_at(reply, i);
    return 0;
}

int pin_call(size_t argc, const char **argv) {
    PinSession *s = &module;
    if (!s->thread) { snprintf(s->error, sizeof(s->error), "No open PLAN pin"); return 1; }
    size_t base = s->thread->vsp;
    for (size_t i = 0; i < argc; i++)
        pl_vpush(s->thread, pl_nat_from_bytes(s->thread, (const uint8_t *)argv[i], strlen(argv[i])));
    if (pin_run(s, base)) return 1;
    return pin_write(s, pl_thread_result(s->thread));
}

#endif
