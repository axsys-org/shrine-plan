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
unsigned goo_count(pl_val v) {
    pl_cell *app = pl_as(PL_TAG_APP, v);
    return app ? pl_app_n(app) : 0;
}
uint64_t goo_at(pl_val v, unsigned i) {
    pl_cell *app = pl_as(PL_TAG_APP, v);
    if (!app || i >= pl_app_n(app)) return 0;
    return pl_resolve(pl_app_args(app)[i]);
}
unsigned goo_tag(pl_val v) {
    pl_cell *app = pl_as(PL_TAG_APP, v);
    return app ? pl_app_head(app) : UINT32_MAX;
}
size_t goo_text(pl_val v, char *dst) {
    if (!pl_is_nat(v)) return 0;
    size_t n = pl_nat_byte_len(v);
    if (dst && n) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
        // Packed PLAN bytes already have the host byte order on these targets.
        const void *bytes = pl_is_nat63(v) ? (const void *)&v : (const void *)pl_nat_limb_ptr(pl_ptr(v));
        memcpy(dst, bytes, n);
#else
        for (size_t i = 0; i < n; i++)
            dst[i] = pl_nat_byte_at(v, i);
#endif
    }
    return n;
}

// The item decoder probes many optional fields. One bit per hash rules out
// absent keys. Collisions still go through the exact, last-binding-wins lookup.
static uint64_t field_bit(uint64_t prefix) {
    return UINT64_C(1) << ((prefix * UINT64_C(0x9e3779b97f4a7c15)) >> 58);
}
uint64_t goo_keys(pl_val row) {
    uint64_t keys = 0;
    for (unsigned i = goo_count(row); i; --i) {
        pl_val name = goo_at(goo_at(row, i - 1), 0);
        if (pl_is_nat(name)) keys |= field_bit(pl_nat_limb_at(name, 0));
    }
    return keys;
}

// Borrow an object field without allocating an atom or moving the PLAN heap.
// Later bindings shadow earlier ones, including when the value is null.
uint64_t goo_lookup(pl_val row, const char *key, uint64_t keys) {
    size_t len = strlen(key);
    uint64_t prefix = 0;
    for (size_t j = 0; j < len && j < 8; ++j)
        prefix |= (uint64_t)(unsigned char)key[j] << (8 * j);
    if (!(keys & field_bit(prefix))) return 0;
    for (unsigned i = goo_count(row); i; --i) {
        pl_val pair = goo_at(row, i - 1);
        pl_val name = goo_at(pair, 0);
        if (len < 8) {
            if (name == prefix) return goo_at(pair, 1);
        } else if (pl_is_nat(name) && pl_nat_limb_at(name, 0) == prefix && pl_nat_byte_len(name) == len) {
            size_t j = 8;
            while (j < len && pl_nat_byte_at(name, j) == (unsigned char)key[j])
                ++j;
            if (j == len) return goo_at(pair, 1);
        }
    }
    return 0;
}


typedef struct PinSession {
    pl_store *store;
    pl_heap *heap;
    pl_thread *thread;
    pl_val root_pin, entry;
#if !defined(ENKI_WASM) || defined(GOO_NATIVE_SESSION)
    pl_val document;
#endif
    size_t base;
    unsigned current;
    char error[256];
    uint8_t *out;
    size_t out_size;
} PinSession;

#ifdef ENKI_WASM
// In this reactor pl_store_new_bundle opens its destination first, then
// verification scratch for the encoded byte strings. Only the destination
// needs room for the expanded PLAN graph. The two regions coexist at load.
static size_t next_region, scratch_region;
size_t goobase_store_capacity(void) {
    size_t bytes = next_region;
    next_region = scratch_region;
    return bytes;
}
#endif

static void goo_close(PinSession *s) {
    if (s->thread) pl_thread_free(s->thread);
    if (s->heap) pl_heap_free(s->heap);
    if (s->store) pl_store_free(s->store);
    s->thread = NULL;
    s->heap = NULL;
    s->store = NULL;
    s->entry = s->root_pin = 0;
#if !defined(ENKI_WASM) || defined(GOO_NATIVE_SESSION)
    s->document = 0;
#endif
    free(s->out);
    s->out = NULL;
    s->out_size = 0;
}

static int pin_open_sized(PinSession *s, const uint8_t *payload, size_t len, const uint8_t *hash, size_t cells) {
    goo_close(s);
    s->base = s->current = 0;
    s->error[0] = 0;
#ifdef ENKI_WASM
    // GC2 requires powers of two. Estimate four bytes per packed byte,
    // retry only a capacity failure and never relax bundle validation.
    const size_t limit = 128u << 20;
    size_t region = 8u << 20;
    while (region < limit && len > region / 4) region *= 2;
    scratch_region = region > (8u << 20) ? region / 2 : region;
    for (;;) {
        next_region = region;
        s->store = pl_store_new_bundle(payload, len, hash, &s->entry, s->error, sizeof(s->error));
        if (s->store) break;
        if (scratch_region == limit || !strstr(s->error, "exceeds gc2 capacity")) return 1;
        if (region < limit) region *= 2;
        scratch_region *= 2;
        s->entry = 0;
        s->error[0] = 0;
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
#if defined(__linux__) && !defined(ENKI_WASM)
    // Retain faulted pages on interactive heaps, not every actor in the store.
    pl_heap_set_reuse_limit(s->heap, (4u << 20) / sizeof(pl_cell));
#endif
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

#if !defined(ENKI_WASM) || defined(GOO_NATIVE_SESSION)
PinSession *goo_create(void) { return calloc(1, sizeof(PinSession)); }

void goo_destroy(PinSession *s) {
    if (!s) return;
    goo_close(s);
    free(s);
}
#else
// One independent linear memory per WebAssembly instance. Keep the reactor ABI.
static PinSession module;
#ifdef GOO_STREAM
#include <math.h>
#include "gallery.h"
#include "scene.h"
#endif
int pin_open(const uint8_t *p, size_t n, const uint8_t *hash) {
#ifdef GOO_STREAM
    if (!hash) {
        static const uint8_t package[32] = {
#include "gallery-root.h"
        };
        uint8_t program[32];
        int status=goo_gallery_open(&module, p, n, package, program);
        if (!status) pl_vpush(module.thread,0); // Alternate projection, traced like the active one.
        return status;
    }
#endif
    return goo_open(&module, p, n, hash);
}
void pin_close(void) {
#ifdef GOO_STREAM
    trim_groups(0,0);
    trim_groups(1,0);
    free(spans); spans=NULL; bank=0;
    free(parked); parked=NULL; parked_capacity=0;
    free(commands); commands=NULL; used=capacity=0;
    free(previous_commands); previous_commands=NULL; previous_capacity=0;
#endif
    goo_close(&module);
}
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

#ifdef GOO_STREAM
// The public entry remains available for queries, exports and the full
// projection oracle. Only a surface update advances the private Foil frame.
__attribute__((export_name("pin_frame")))
Ref pin_frame(size_t argc, const char **argv, int mode) {
    PinSession *s = &module;
    if (!s->thread) { snprintf(s->error, sizeof(s->error), "No open PLAN pin"); return failed(); }
    const size_t mark = s->thread->vsp;
    // Read the mounted scope through the resident closure, preserving both
    // the previous display stream and its rooted projection on inspection.
    bool resident = mark == 4 && argc == 9 &&
        (mode ? strstr(argv[8], "|binding|") != NULL : !strcmp(argv[1], "@dependencies"));
    if (resident) pl_vpush(s->thread, s->thread->vstack[1]);
    for (size_t i = 0; i < argc; ++i)
        pl_vpush(s->thread, pl_nat_from_bytes(s->thread, (const uint8_t *)argv[i], strlen(argv[i])));
    pl_val reply;
    if (resident) {
        reply = gallery_apply(s, mark);
        if (!reply) return failed();
    } else {
        if (pin_run(s, mark)) return failed();
        reply = pl_thread_result(s->thread);
    }
    Ref scene=scene_value(reply,mode);
    if (mode && mark==4) s->thread->vstack[0] = resident ? reply : 0;
    return scene;
}
#endif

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
