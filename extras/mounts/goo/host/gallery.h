#include "plan/build.h"
#include "axsys/ds.h"

// The native driver checks the bundle against its build-time root before
// entering here. P6 operands borrow verified, store-lifetime literals.
static bool attach_code_from(PinSession *s, pl_cell *rows, pl_val target, unsigned arity, const char *name,
                             uintptr_t first) {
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
        // An embedding host owns the compiler policy of its pre-existing laws.
        if ((uintptr_t)pin < first) continue;
        pl_code *code = pl_bytecode_from_val_in(s->store, pl_app_args(pair)[1]);
        if (!code) continue; // Primitives and PL_NO_BYTECODE retain their normal execution path.
        code->arity = pl_law_arity(law);
        ax_arrpush(s->store->codes, code);
        pl_store_register_lawblks(s->store, code);
        pl_pin_set_code(pin, code);
        ++attached;
    }
#ifndef ENKI_WASM
    if (getenv("PL_CODE_STATS"))
        fprintf(stderr, "Goo %s: %u packaged P6 laws, entry %s\n", name, attached,
                pl_pin_code(kernel) ? "bytecode" : "interpreted");
    if (getenv("PL_NO_BYTECODE")) return true;
#endif
    return pl_pin_code(kernel) != NULL;
}

static bool attach_code(PinSession *s, pl_cell *rows, pl_val target, unsigned arity, const char *name) {
    return attach_code_from(s, rows, target, arity, name, 0);
}

static int gallery_install(PinSession *s, uint8_t *program, uintptr_t first) {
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
            if (attach_code_from(s, rows, pl_pin_body(resident), 10, "gallery", first)) {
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
    return 1;
}

int goo_gallery_open(PinSession *s, const uint8_t *payload, size_t len, const uint8_t *hash, uint8_t *program) {
#ifdef __linux__
    // Give the native gallery 4 MiB for retained editing and scrolling.
    if (pin_open_sized(s, payload, len, hash, (4u << 20) / sizeof(pl_cell))) return 1;
#else
    if (goo_open(s, payload, len, hash)) return 1;
#endif
    if (!gallery_install(s, program, 0)) return 0;
    goo_close(s);
    return 1;
}

// The private frame and the last complete projection live on the traced value stack.
static pl_val gallery_apply(PinSession *s, size_t mark) {
    if (pin_apply(s, s->thread->vstack[2], mark)) return 0;
    pl_val reply = pl_resolve(pl_thread_result(s->thread));
    if (goo_count(reply) != 2) {
        snprintf(s->error, sizeof(s->error), "Invalid retained Foil step");
        return 0;
    }
    s->thread->vstack[1] = goo_at(reply, 0);
    return goo_at(reply, 1);
}
