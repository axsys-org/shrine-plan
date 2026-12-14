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

size_t goobase_store_capacity;
static pl_store *store;
static pl_heap *heap;
static pl_thread *thread;
static pl_val root_pin;
static pl_val entry; // The immutable bundle store owns and roots this pin.
static char error[256];
static uint8_t *out;
static size_t out_size;

void pin_close(void) {
    if (thread) pl_thread_free(thread);
    if (heap) pl_heap_free(heap);
    if (store) pl_store_free(store);
    thread = NULL;
    heap = NULL;
    store = NULL;
    entry = root_pin = 0;
    free(out);
    out = NULL;
    out_size = 0;
}

static int pin_open_sized(const uint8_t *payload, size_t len, const uint8_t *hash, size_t cells) {
    pin_close();
    // Verification reports an undersized region without publishing a partial store.
    // Retry only this allocation error, up to Enki's normal WASM region size.
    for (goobase_store_capacity = 8u << 20; ; goobase_store_capacity *= 2) {
        store = pl_store_new_bundle(payload, len, hash, &entry, error, sizeof(error));
        if (store) break;
        if (goobase_store_capacity >= (64u << 20) || !strstr(error, "exceeds gc2 capacity")) return 1;
    }
    root_pin = entry;
    // No on-demand P6 compilation on an input thread. The native workspace
    // separately installs its verified, ahead-of-time viewport code.
    pl_store_disable_compiler(store);
    // A compiled Foil closure can be a partial application or nested pin.
    // Unwrap its storage envelope as Wisp does in boot_repl_fun.
    pl_cell *pin;
    while ((pin = pl_as(PL_TAG_PIN, entry)) && !pl_as(PL_TAG_LAW, pl_pin_body(pin)))
        entry = pl_pin_body(pin);
    heap = pl_heap_new(cells, store);
    thread = pl_thread_new(heap);
    return 0;
}

int pin_open(const uint8_t *payload, size_t len, const uint8_t *hash) {
    return pin_open_sized(payload, len, hash, 1u << 17);
}

const char *pin_error(void) { return error; }
const uint8_t *pin_output(void) { return out; }
size_t pin_output_size(void) { return out_size; }

// Read immutable, verified bundle objects only. Follow child ordinals, never
// pointers supplied by the caller. This runs no PLAN code and retains no heap roots.
int pin_inspect(size_t depth, const uint32_t *path, uint32_t start) {
    if (!thread || depth > 256) {
        snprintf(error, sizeof(error), "Invalid pin inspection");
        return 1;
    }
    pl_val v = root_pin;
    for (size_t i = 0; i < depth; i++) {
        pl_cell *p = pl_as(PL_TAG_PIN, v);
        if (!p || path[i] >= pl_pin_npins(p)) {
            snprintf(error, sizeof(error), "No pin at this path");
            return 1;
        }
        v = pl_pin_subpins(p)[path[i]];
    }
    pl_cell *p = pl_as(PL_TAG_PIN, v);
    if (!p || start > pl_pin_npins(p)) {
        snprintf(error, sizeof(error), "Pin page out of range");
        return 1;
    }
    // A page is [self hash, count, body kind, effective arity, child hashes...].
    const uint32_t count = pl_pin_npins(p);
    const uint32_t length = count - start > 32 ? 32 : count - start;
    const size_t size = 44 + length * 32;
    uint8_t *buffer = realloc(out, size);
    if (!buffer) { snprintf(error, sizeof(error), "No memory for pin page"); return 1; }
    out = buffer;
    out_size = size;
    memcpy(out, pl_pin_hash_bytes(p), 32);
    pl_val body = pl_pin_body(p);
    while (pl_as(PL_TAG_PIN, body)) body = pl_pin_body(pl_ptr(body));
    uint32_t kind = 0, arity = 0;
    if (pl_as(PL_TAG_LAW, body)) { kind = 1; arity = pl_law_arity(pl_ptr(body)); }
    if (pl_as(PL_TAG_APP, body)) { kind = 2; arity = pl_app_need(pl_ptr(body)); }
    memcpy(out+32,&count,4);
    memcpy(out+36,&kind,4);
    memcpy(out+40,&arity,4);
    for (uint32_t i = 0; i < length; i++) {
        pl_cell *child = pl_ptr(pl_pin_subpins(p)[start+i]);
        memcpy(out + 44 + i*32, pl_pin_hash_bytes(child), 32);
    }
    return 0;
}

static int pin_apply(pl_val fn, size_t base) {
    pl_thread_start_apply(thread, fn, thread->vsp - base, thread->vstack + base);
    pl_run_status status;
    do { status = pl_thread_run(thread, 10000000); } while (status == PL_RUN_YIELDED);
    if (status == PL_RUN_DONE && !pl_is_nat(pl_thread_result(thread))) {
        pl_thread_start_nf(thread, pl_thread_result(thread));
        do { status = pl_thread_run(thread, 10000000); } while (status == PL_RUN_YIELDED);
    }
    if (status == PL_RUN_BLOCKED) pl_thread_abandon(thread);
    thread->vsp = base;
    if (status != PL_RUN_DONE) {
        snprintf(error, sizeof(error), "PLAN call failed: %s",
                 status == PL_RUN_BLOCKED ? "unexpected effect" :
                 thread->exn_msg ? thread->exn_msg : "exception");
        return 1;
    }
    return 0;
}

static int pin_run(size_t base) {
    return pin_apply(entry, base);
}

#ifdef ENKI_WASM
static int pin_write(pl_val reply) {
    if (!pl_is_nat(reply)) {
        char *data = NULL;
        size_t size = 0;
        FILE *stream = open_memstream(&data, &size);
        if (!stream) { snprintf(error, sizeof(error), "No memory for result"); return 1; }
        bool valid = foil_json_write(stream, reply);
        if (fclose(stream) || !valid) {
            free(data);
            snprintf(error, sizeof(error), "Expected a Foil JSON value");
            return 1;
        }
        free(out);
        out = (uint8_t *)data;
        out_size = size;
        return 0;
    }
    size_t len = pl_nat_byte_len(reply);
    uint8_t *buffer = realloc(out, len ? len : 1);
    if (!buffer) { snprintf(error, sizeof(error), "No memory for result"); return 1; }
    out = buffer;
    out_size = len;
    for (size_t i = 0; i < len; i++) out[i] = pl_nat_byte_at(reply, i);
    return 0;
}

int pin_call(size_t argc, const char **argv) {
    if (!thread) { snprintf(error, sizeof(error), "No open PLAN pin"); return 1; }
    size_t base = thread->vsp;
    for (size_t i = 0; i < argc; i++)
        pl_vpush(thread, pl_nat_from_bytes(thread, (const uint8_t *)argv[i], strlen(argv[i])));
    if (pin_run(base)) return 1;
    return pin_write(pl_thread_result(thread));
}

#endif
