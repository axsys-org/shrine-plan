// Compile the exported closure in the temporary Wisp store, before it becomes
// a read-only bundle. Keep the original pin as the root for reflection.
#include "plan/build.h"
#include "plan/eval.h"
#include "plan/plangrm.h"
#include "plan/store.h"
#include "axsys/ds.h"
#include <stdio.h>
#include <string.h>

static struct visited {
    pl_val key;
    int value;
} *seen;

// Import the last successful bundle into this same temporary store. Its
// immutable law pins are the cache keys. Rewalk the new roots so removals
// and dependency order are identical to a clean pack.
static struct { pl_val key, value; } *prior;
static unsigned reused;

static bool index_bundle(pl_store *s, const char *path, const char *hex) {
    uint8_t hash[32];
    if (strlen(hex) != 64) return false;
    for (unsigned i = 0; i < 32; ++i)
        if (sscanf(hex + 2*i, "%2hhx", &hash[i]) != 1) return false;
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    long n = fseek(f, 0, SEEK_END) ? -1 : ftell(f);
    rewind(f);
    uint8_t *bytes = n > 0 ? malloc(n) : NULL;
    char error[256];
    pl_val entry;
    bool ok = bytes && fread(bytes, 1, n, f) == (size_t)n &&
        pl_store_import_bundle(s, bytes, n, hash, &entry, error, sizeof(error));
    free(bytes);
    fclose(f);
    if (!ok) return false;
    pl_cell *body = pl_as(PL_TAG_APP, pl_pin_body(pl_ptr(entry)));
    if (!body || pl_app_n(body) != 2) return false;
    pl_cell *rows = pl_as(PL_TAG_APP, pl_app_args(body)[1]);
    if (!rows) return false;
    for (unsigned i = 0; i < pl_app_n(rows); ++i) {
        pl_val row = pl_app_args(rows)[i];
        pl_cell *pair = pl_as(PL_TAG_APP, row);
        if (!pair || pl_app_n(pair) != 2) return false;
        ax_hmput(prior, pl_app_args(pair)[0], row);
    }
    return true;
}

static void compile(pl_thread *t, pl_val pin) {
    if (ax_hmgeti(seen, pin) >= 0) return;
    ax_hmput(seen, pin, 1);
    pl_cell *p = pl_ptr(pin);
    for (unsigned i = 0; i < pl_pin_npins(p); ++i)
        compile(t, pl_pin_subpins(p)[i]);
    if (!pl_as(PL_TAG_LAW, pl_pin_body(p))) return;
    ptrdiff_t at = ax_hmgeti(prior, pin);
    if (at >= 0) {
        pl_vpush(t, prior[at].value);
        ++reused;
        return;
    }
    pl_val code;
    pl_plangrm_status status = pl_plangrm_compile_p6(t, pin, &code);
    if (status == PL_PLANGRM_OOM) {
        fprintf(stderr, "Out of memory compiling P6\n");
        exit(1);
    }
    if (status != PL_PLANGRM_OK) return; // Enki interprets unsupported laws.
    pl_vpush(t, code);
    pl_gc_reserve(t, PL_APP_CELLS(2));
    pl_val pair[] = {pin, t->vstack[t->vsp - 1]};
    t->vstack[t->vsp - 1] = pl_mk_app_from(t, 0, 2, pair);
}

static int write_pin(pl_val pin, const char *path, char *error, size_t cap) {
    uint8_t *bytes;
    size_t len;
    if (!pl_store_bundle_encode(pin, &bytes, &len, error, cap)) return 0;
    FILE *file = fopen(path, "wb");
    int ok = file && fwrite(bytes, 1, len, file) == len;
    if (file && fclose(file)) ok = 0;
    free(bytes);
    if (!ok) { perror(path); return 0; }
    const uint8_t *hash = pl_pin_hash_bytes(pl_ptr(pin));
    for (unsigned i = 0; i < 32; ++i) printf("%02x", hash[i]);
    putchar('\n');
    return 1;
}

int main(int argc, char **argv) {
    if (argc != 3 && argc != 4 && argc != 6) return 2;
    char error[256] = "invalid publication";
    uint8_t hash[32];
    pl_store *s = pl_store_new_native(argv[1], error, sizeof(error));
    if (!s || !pl_store_get_root(s, hash)) goto failed;
    pl_store_disable_compiler(s);
    if (argc == 6 && !index_bundle(s, argv[4], argv[5])) {
        pl_store_free(s);
        ax_hmfree(prior);
        return 3;
    }
    pl_heap *h = pl_heap_new(1u << 21, s);
    pl_thread *t = pl_thread_new(h);
    pl_val program = pl_store_load(t, hash);
    pl_cell *root = pl_as(PL_TAG_PIN, program);
    if (!root) goto failed;
    if (argc == 3) {
        if (!write_pin(program, argv[2], error, sizeof(error))) goto failed;
        goto done;
    }
    const bool kernel = !strcmp(argv[3], "--bytecode");
    pl_cell *entries = pl_as(PL_TAG_APP, pl_pin_body(root));
    if (!entries || pl_app_n(entries) != 2) goto failed;
    if (kernel) {
        pl_val closure = pl_app_args(entries)[1];
        if (!pl_as(PL_TAG_PIN, closure)) goto failed;
        compile(t, closure);
    } else {
        if (!pl_as(PL_TAG_PIN, pl_app_args(entries)[0]) ||
            !write_pin(pl_app_args(entries)[0], argv[2], error, sizeof(error))) goto failed;
        for (unsigned i = 0; i < 2; ++i) {
            pl_val fn = pl_app_args(entries)[i];
            if (!pl_as(PL_TAG_PIN, fn)) return 1;
            compile(t, fn);
        }
    }
    fprintf(stderr, "P6 reused %u of %zu laws\n", reused, (size_t)t->vsp);
    ax_hmfree(prior);
    ax_hmfree(seen);
    pl_gc_reserve(t, PL_APP_CELLS(t->vsp) + PL_APP_CELLS(2));
    pl_val rows = pl_mk_app_from(t, 0, t->vsp, t->vstack);
    pl_val ops = kernel ? pl_app_args(entries)[0] : program;
    pl_val bundle = pl_pin(t, pl_mk_app_from(t, 0, 2, (pl_val[]){ops, rows}));
    if (!pl_store_save_pin(s, bundle, hash, error, sizeof(error)) ||
        !write_pin(bundle, argv[kernel ? 2 : 3], error, sizeof(error))) goto failed;
done:
    pl_thread_free(t);
    pl_heap_free(h);
    pl_store_free(s);
    return 0;
failed:
    fprintf(stderr, "Packaging Foil bytecode: %s\n", error);
    return 1;
}
