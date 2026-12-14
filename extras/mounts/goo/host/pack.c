// Compile the exported closure in the temporary Wisp store, before it becomes
// a read-only bundle. Keep the original pin as the root for reflection.
#include "plan/build.h"
#include "plan/eval.h"
#include "plan/plangrm.h"
#include "plan/store.h"
#include "axsys/ds.h"
#include <stdio.h>

static struct visited {
    pl_val key;
    int value;
} *seen;

static void compile(pl_thread *t, pl_val pin) {
    if (ax_hmgeti(seen, pin) >= 0) return;
    ax_hmput(seen, pin, 1);
    pl_cell *p = pl_ptr(pin);
    for (unsigned i = 0; i < pl_pin_npins(p); ++i)
        compile(t, pl_pin_subpins(p)[i]);
    if (!pl_as(PL_TAG_LAW, pl_pin_body(p))) return;
    pl_val code;
    if (pl_plangrm_compile_p6(t, pin, &code) != PL_PLANGRM_OK) return;
    pl_vpush(t, code);
    pl_gc_reserve(t, PL_APP_CELLS(2));
    pl_val pair[] = {pin, t->vstack[t->vsp - 1]};
    t->vstack[t->vsp - 1] = pl_mk_app_from(t, 0, 2, pair);
}

int main(int argc, char **argv) {
    if (argc != 3) return 2;
    char error[256] = {0};
    uint8_t hash[32], *bytes;
    size_t len;
    pl_store *s = pl_store_new_native(argv[1], error, sizeof(error));
    if (!s || !pl_store_get_root(s, hash)) goto failed;
    pl_store_disable_compiler(s);
    pl_heap *h = pl_heap_new(1u << 21, s);
    pl_thread *t = pl_thread_new(h);
    pl_val program = pl_store_load(t, hash);
    pl_cell *root = pl_as(PL_TAG_PIN, program);
    pl_cell *entries = root ? pl_as(PL_TAG_APP, pl_pin_body(root)) : NULL;
    if (!entries || pl_app_n(entries) != 2) return 1;
    for (unsigned i = 0; i < 2; ++i) {
        pl_val fn = pl_app_args(entries)[i];
        if (!pl_as(PL_TAG_PIN, fn)) return 1;
        compile(t, fn);
    }
    ax_hmfree(seen);
    pl_gc_reserve(t, PL_APP_CELLS(t->vsp) + PL_APP_CELLS(2));
    pl_val rows = pl_mk_app_from(t, 0, t->vsp, t->vstack);
    pl_val bundle = pl_pin(t, pl_mk_app_from(t, 0, 2, (pl_val[]){program, rows}));
    if (!pl_store_save_pin(s, bundle, hash, error, sizeof(error)) ||
        !pl_store_bundle_encode(bundle, &bytes, &len, error, sizeof(error))) goto failed;
    FILE *file = fopen(argv[2], "wb");
    if (!file || fwrite(bytes, 1, len, file) != len || fclose(file)) return 1;
    for (unsigned i = 0; i < 32; ++i) printf("%02x", hash[i]);
    putchar(' ');
    const uint8_t *portable = pl_pin_hash_bytes(pl_ptr(pl_app_args(entries)[0]));
    for (unsigned i = 0; i < 32; ++i) printf("%02x", portable[i]);
    puts("");
    free(bytes);
    pl_thread_free(t);
    pl_heap_free(h);
    pl_store_free(s);
    return 0;
failed:
    fprintf(stderr, "Packaging Foil bytecode: %s\n", error);
    return 1;
}
