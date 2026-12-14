// The Enki evaluator is shared with the WASM build. Only rooted values may
// survive allocation. Commands are read after normalisation, before reentry.
#include "plan/build.h"
#include "axsys/ds.h"

static size_t base;
static unsigned current;

// The native driver checks the bundle against its build-time root before
// entering here. P6 operands borrow verified, store-lifetime literals.
static bool install_operations(unsigned slot, unsigned arity) {
    pl_cell *bundle = pl_as(PL_TAG_APP, entry);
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
        pl_code *code = pl_bytecode_from_val_in(store, pl_app_args(pair)[1]);
        if (!code) continue; // Primitives and PL_NO_BYTECODE retain their normal execution path.
        code->arity = pl_law_arity(law);
        ax_arrpush(store->codes, code);
        pl_store_register_lawblks(store, code);
        pl_pin_set_code(pin, code);
        ++attached;
    }
    if (getenv("PL_CODE_STATS"))
        fprintf(stderr, "Goo %s: %u packaged P6 laws, entry %s\n", slot ? "viewport" : "kernel", attached,
                pl_pin_code(kernel) ? "bytecode" : "interpreted");
    entry = pl_app_args(bundle)[0];
    return pl_pin_code(kernel) || getenv("PL_NO_BYTECODE");
}

int goo_workspace_open(const uint8_t *payload, size_t len, const uint8_t *hash) {
    if (pin_open_sized(payload, len, hash, 1u << 15)) return 1;
    if (install_operations(1, 8)) return 0;
    snprintf(error, sizeof(error), "Invalid Goo workspace or missing viewport bytecode");
    pin_close();
    return 1;
}

int goo_kernel_open(const uint8_t *payload, size_t len, const uint8_t *hash, unsigned arity) {
    if (pin_open(payload, len, hash)) return 1;
    if (install_operations(0, arity)) return 0;
    snprintf(error, sizeof(error), "Invalid Goo kernel or missing bytecode");
    pin_close();
    return 1;
}

void goo_begin(unsigned slot) {
    current = 2 * slot;
    while (thread->vsp <= current + 1)
        pl_vpush(thread, 0);
    base = thread->vsp;
    pl_vpush(thread, thread->vstack[current]);
}

void goo_cancel(void) {
    thread->vsp = base;
}
void goo_release(unsigned slot) {
    if (slot * 2 + 1 < thread->vsp) thread->vstack[slot * 2] = thread->vstack[slot * 2 + 1] = 0;
}
void goo_commit(unsigned slot) {
    thread->vstack[slot * 2] = thread->vstack[slot * 2 + 1];
}
void goo_nat(uint64_t n) {
    pl_vpush(thread, n);
}
void goo_str(const char *p, size_t n) {
    pl_vpush(thread, pl_nat_from_bytes(thread, (const uint8_t *)p, n));
}

void goo_wrap(unsigned tag, unsigned n) {
    if (!n) {
        pl_vpush(thread, 0);
        return;
    }
    pl_gc_reserve(thread, PL_APP_CELLS(n));
    pl_val value = pl_mk_app_from(thread, tag, n, thread->vstack + thread->vsp - n);
    thread->vsp -= n;
    pl_vpush(thread, value);
}

static pl_val stage(pl_val result) {
    pl_cell *pair = pl_as(PL_TAG_APP, pl_resolve(result));
    if (!pair || pl_app_n(pair) != 2 || pl_app_head(pair)) return 0;
    thread->vstack[current + 1] = pl_resolve(pl_app_args(pair)[0]);
    return pl_resolve(pl_app_args(pair)[1]);
}
uint64_t goo_run(void) {
    return pin_apply(pl_app_args(pl_ptr(entry))[0], base) ? 0 : stage(pl_thread_result(thread));
}

// Snapshot the normalized opening result once. Copy state and reply together
// so exported pages and the retained tree share the same non-moving values.
uint64_t goo_run_snapshot(void) {
    const size_t edit_cells = (2u << 20) / sizeof(pl_cell);
    if (pin_apply(pl_app_args(pl_ptr(entry))[0], base)) return 0;
    // Release generation scratch before the snapshot builds its sharing table.
    pl_gc_collect_if_pressure(thread, edit_cells);
    thread->result = pl_store_snapshot_normal(thread, pl_thread_result(thread));
    // The completed normalizer also rooted its input. Drop it before trimming.
    thread->resume_val = 0;
    pl_gc_trim(thread);
    // Ask for at least 2 MiB to avoid repeated growth on the first edit.
    pl_gc_reserve(thread, edit_cells);
    return stage(pl_thread_result(thread));
}

// goo_workspace/place returns some [pages, placement] on valid geometry.
// The proposed state stays in the staging slot until the page is available.
bool goo_placement(unsigned *out) {
    pl_val place = pl_app_args(pl_ptr(entry))[1];
    if (pin_apply(pl_pin_body(pl_ptr(place)), base)) return false;
    pl_cell *some = pl_as(PL_TAG_APP, pl_resolve(pl_thread_result(thread)));
    if (!some || pl_app_head(some) != 1 || pl_app_n(some) != 1) return false;
    pl_cell *bounds = pl_as(PL_TAG_APP, stage(pl_app_args(some)[0]));
    if (!bounds || pl_app_head(bounds) || pl_app_n(bounds) != 7) return false;
    for (unsigned i = 0; i < 7; ++i) {
        pl_val value = pl_resolve(pl_app_args(bounds)[i]);
        if (value > INT32_MAX) return false;
        out[i] = value;
    }
    return out[6] <= 1;
}

// Borrow immutable data from a loaded Silo until pin_close().
uint64_t goo_entry(void) { return entry; }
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

// Borrow an object field without allocating an atom or moving the PLAN heap.
// Later bindings shadow earlier ones, including when the value is null.
uint64_t goo_field(pl_val row, const char *key) {
    size_t len = strlen(key);
    uint64_t prefix = 0;
    for (size_t j = 0; j < len && j < 8; ++j)
        prefix |= (uint64_t)(unsigned char)key[j] << (8 * j);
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
uint64_t goo_call(unsigned argc, const char **argv) {
    size_t mark = thread->vsp;
    for (unsigned i = 0; i < argc; ++i)
        goo_str(argv[i], strlen(argv[i]));
    if (pin_run(mark)) return 0;
    return pl_resolve(pl_thread_result(thread));
}

// The gallery retains a single normalized row. Look up its current address
// after each call, never keep a pointer across a moving collection.
uint64_t goo_previous(void) {
    return thread->vsp ? thread->vstack[0] : 0;
}
void goo_retain(pl_val row) {
    if (thread->vsp)
        thread->vstack[0] = row;
    else
        pl_vpush(thread, row);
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
