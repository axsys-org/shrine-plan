// The Enki evaluator is shared with the WASM build. Only rooted values may
// survive allocation. Commands are read after normalisation, before reentry.
#include "plan/build.h"
#include "axsys/ds.h"

// The native driver checks the bundle against its build-time root before
// entering here. P6 operands borrow verified, store-lifetime literals.
static bool attach_code(PinSession *s, pl_cell *rows, pl_val target, unsigned arity, const char *name) {
    // A Foil closure may already have its captured environment applied.
    pl_cell *closure = pl_as(PL_TAG_APP, target);
    if (closure) {
        arity += pl_app_n(closure);
        target = pl_app_head(closure);
    }
    pl_cell *kernel = pl_as(PL_TAG_PIN, target);
    pl_cell *function = kernel ? pl_as(PL_TAG_LAW, pl_pin_body(kernel)) : NULL;
    if (!function || pl_law_arity(function) != arity) return false;
    unsigned attached = 0;
    for (unsigned i = 0; i < pl_app_n(rows); ++i) {
        pl_cell *pair = pl_as(PL_TAG_APP, pl_app_args(rows)[i]);
        if (!pair || pl_app_head(pair) || pl_app_n(pair) != 2) return false;
        pl_cell *pin = pl_as(PL_TAG_PIN, pl_app_args(pair)[0]);
        pl_cell *law = pin ? pl_as(PL_TAG_LAW, pl_pin_body(pin)) : NULL;
        if (!law) return false;
        pl_code *code = pl_bytecode_from_val_in(s->store, pl_app_args(pair)[1]);
        if (!code) continue; // Primitives and PL_NO_BYTECODE retain their normal execution path.
        code->arity = pl_law_arity(law);
        ax_arrpush(s->store->codes, code);
        pl_store_register_lawblks(s->store, code);
        pl_pin_set_code(pin, code);
        ++attached;
    }
    if (getenv("PL_CODE_STATS"))
        fprintf(stderr, "Goo %s: %u packaged P6 laws, entry %s\n", name, attached,
                pl_pin_code(kernel) ? "bytecode" : "interpreted");
    return pl_pin_code(kernel) || getenv("PL_NO_BYTECODE");
}

int goo_gallery_open(PinSession *s, const uint8_t *payload, size_t len, const uint8_t *hash, uint8_t *program) {
#ifdef __linux__
    // Match the reusable prefix in session.nix. A 2 MiB space can fit the
    // retained table but collect twice midway through a single scroll.
    if (pin_open_sized(s, payload, len, hash, (4u << 20) / sizeof(pl_cell))) return 1;
#else
    if (goo_open(s, payload, len, hash)) return 1;
#endif
    // Silo flattens long application spines while loading. Retain the full
    // package, including code literals, while reclaiming temporary prefixes.
    pl_vpush(s->thread, s->root_pin);
    pl_store_gc_collect(s->store);
    pl_store_gc_wait(s->store);
    --s->thread->vsp;
    pl_cell *bundle = pl_as(PL_TAG_APP, s->entry);
    if (bundle && !pl_app_head(bundle) && pl_app_n(bundle) == 2) {
        pl_cell *rows = pl_as(PL_TAG_APP, pl_app_args(bundle)[1]);
        pl_cell *exports = pl_as(PL_TAG_PIN, pl_app_args(bundle)[0]);
        pl_cell *programs = exports ? pl_as(PL_TAG_APP, pl_pin_body(exports)) : NULL;
        if (!programs || pl_app_head(programs) || pl_app_n(programs) != 2) goto invalid;
        s->root_pin = pl_app_args(programs)[0];
        pl_cell *pin = pl_as(PL_TAG_PIN, s->root_pin);
        pl_cell *resident = pl_as(PL_TAG_PIN, pl_app_args(programs)[1]);
        if (pin && resident && rows && !pl_app_head(rows)) {
            s->entry = pl_pin_body(pin);
            if (attach_code(s, rows, pl_pin_body(resident), 10, "gallery")) {
                memcpy(program, pl_pin_hash_bytes(pin), 32);
                // The portable entry remains the identity exposed to reflection.
                // Root both the previous projection and the private Foil state.
                pl_vpush(s->thread, 0);
                pl_vpush(s->thread, 0);
                pl_vpush(s->thread, pl_pin_body(resident));
                return 0;
            }
        }
    }
invalid:
    snprintf(s->error, sizeof(s->error), "Invalid gallery or missing stage bytecode");
    goo_close(s);
    return 1;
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
    if (install_operations(s, 1, 8)) return 0;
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
    const size_t edit_cells = (2u << 20) / sizeof(pl_cell);
    if (pin_apply(s, pl_app_args(pl_ptr(s->entry))[0], s->base)) return 0;
    // Release generation scratch before the snapshot builds its sharing table.
    pl_gc_collect_if_pressure(s->thread, edit_cells);
    s->thread->result = pl_store_snapshot_normal(s->thread, pl_thread_result(s->thread));
    // The completed normalizer also rooted its input. Drop it before trimming.
    s->thread->resume_val = 0;
    pl_gc_trim(s->thread);
    // Ask for at least 2 MiB to avoid repeated growth on the first edit.
    pl_gc_reserve(s->thread, edit_cells);
    return stage(s, pl_thread_result(s->thread));
}

// goo_workspace/place returns some [pages, placement] on valid geometry.
// The proposed state stays in the staging slot until the page is available.
bool goo_placement(PinSession *s, unsigned *out) {
    pl_val place = pl_app_args(pl_ptr(s->entry))[1];
    if (pin_apply(s, pl_pin_body(pl_ptr(place)), s->base)) return false;
    pl_cell *some = pl_as(PL_TAG_APP, pl_resolve(pl_thread_result(s->thread)));
    if (!some || pl_app_head(some) != 1 || pl_app_n(some) != 1) return false;
    pl_cell *bounds = pl_as(PL_TAG_APP, stage(s, pl_app_args(some)[0]));
    if (!bounds || pl_app_head(bounds) || pl_app_n(bounds) != 7) return false;
    for (unsigned i = 0; i < 7; ++i) {
        pl_val value = pl_resolve(pl_app_args(bounds)[i]);
        if (value > INT32_MAX) return false;
        out[i] = value;
    }
    return out[6] <= 1;
}

// Borrow immutable data from a loaded Silo until goo_close().
uint64_t goo_entry(PinSession *s) { return s->entry; }
uint64_t goo_unpin(pl_val v) {
    pl_cell *pin = pl_as(PL_TAG_PIN, v);
    return pin ? pl_pin_body(pin) : 0;
}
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
    if (dst)
        for (size_t i = 0; i < n; i++)
            dst[i] = pl_nat_byte_at(v, i);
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

// Query a resident stage without disturbing the workspace's rooted slots.
uint64_t goo_call(PinSession *s, unsigned argc, const char **argv) {
    size_t mark = s->thread->vsp;
    bool resident = mark == 3 && argc == 9 && argv[8][0] && strcmp(argv[1], "@surface") &&
                    strcmp(argv[1], "project") && !getenv("GOO_FULL_PROJECTION");
    if (resident) pl_vpush(s->thread, s->thread->vstack[1]);
    for (unsigned i = 0; i < argc; ++i)
        goo_str(s, argv[i], strlen(argv[i]));
    if (resident) {
        if (pin_apply(s, s->thread->vstack[2], mark)) return 0;
        pl_val reply = pl_resolve(pl_thread_result(s->thread));
        if (goo_count(reply) != 2) {
            snprintf(s->error, sizeof(s->error), "Invalid retained Foil step");
            return 0;
        }
        s->thread->vstack[1] = goo_at(reply, 0);
        return goo_at(reply, 1);
    }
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
