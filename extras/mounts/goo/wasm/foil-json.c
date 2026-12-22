// Marshal the normalized stdlib/json sum directly at the PLAN host boundary.
// Foil assigns sum tags in name order. A row is zero or (0 member ...).
#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include "internal.h" // Enki's arbitrary-precision pl_nat_decimal
#include "plan/nat.h"

enum json_tag { J_ARRAY, J_BOOLEAN, J_NULL, J_NUMBER, J_OBJECT, J_REAL, J_STRING };

static bool write_cord(FILE *f, pl_val v, bool quoted) {
    v = pl_resolve(v);
    if (!pl_is_nat(v)) return false;
    if (quoted) fputc('"', f);
    size_t size = pl_nat_byte_len(v);
    for (size_t i = 0; i < size; i++) {
        unsigned c = pl_nat_byte_at(v, i);
        if (quoted && (c == '"' || c == '\\')) fputc('\\', f);
        if (quoted && c < 32) fprintf(f, "\\u%04x", c);
        else fputc((int)c, f);
    }
    if (quoted) fputc('"', f);
    return true;
}

static bool write_json(FILE *f, pl_val v, unsigned depth) {
    pl_cell *node = pl_as(PL_TAG_APP, pl_resolve(v));
    if (!node || depth > 512) return false;
    pl_val tag = pl_app_head(node);
    size_t n = pl_app_n(node);
    if (n != (tag == J_NUMBER ? 2u : 1u)) return false;
    pl_val arg = pl_resolve(pl_app_args(node)[0]);
    switch (tag) {
    case J_NULL:
        fputs("null", f);
        return true;
    case J_BOOLEAN:
        if (arg > 1) return false;
        fputs(arg ? "true" : "false", f);
        return true;
    case J_NUMBER: {
        pl_val magnitude = pl_resolve(pl_app_args(node)[1]);
        if (arg > 1 || !pl_is_nat(magnitude)) return false;
        if (arg) fputc('-', f);
        if (pl_is_nat63(magnitude)) fprintf(f, "%" PRIu64, magnitude);
        else {
            size_t size;
            const ax_allocator *allocator = ax_allocator_system();
            char *digits = pl_nat_decimal(allocator, magnitude, &size);
            fwrite(digits, 1, size, f);
            ax_free(allocator, digits);
        }
        return true;
    }
    case J_REAL:
    case J_STRING:
        return write_cord(f, arg, tag == J_STRING);
    case J_ARRAY:
    case J_OBJECT: {
        pl_cell *row = pl_as(PL_TAG_APP, arg);
        if (arg && (!row || pl_app_head(row) != 0)) return false;
        bool object = tag == J_OBJECT;
        fputc(object ? '{' : '[', f);
        for (size_t i = 0; row && i < pl_app_n(row); i++) {
            pl_val child = pl_resolve(pl_app_args(row)[i]);
            if (i) fputc(',', f);
            if (object) {
                pl_cell *pair = pl_as(PL_TAG_APP, child);
                if (!pair || pl_app_head(pair) != 0 || pl_app_n(pair) != 2 ||
                    !write_cord(f, pl_app_args(pair)[0], true)) return false;
                fputc(':', f);
                child = pl_app_args(pair)[1];
            }
            if (!write_json(f, child, depth + 1)) return false;
        }
        fputc(object ? '}' : ']', f);
        return true;
    }
    default:
        return false;
    }
}

bool foil_json_write(FILE *f, pl_val v) {
    return write_json(f, v, 0) && !ferror(f);
}
