#pragma once
#include <cstdint>
#include <cstdio>
#include "sculpt.h"

using Value = uint64_t;
extern "C" {
int goo_kernel_open(const unsigned char*, size_t, const unsigned char*, unsigned);
void pin_close();
const char* pin_error();
void goo_begin(unsigned);
void goo_nat(Value);
Value goo_run();
Value goo_run_snapshot();
void goo_commit(unsigned);
Value goo_at(Value, unsigned);
Value goo_unpin(Value);
unsigned goo_count(Value);
}

enum Action { Open, Preview, Commit, Undo };

// The reply is borrowed only until the next call. Enki roots the current version.
inline Value step(Action op, unsigned a = 0, unsigned b = 0) {
    goo_begin(0);
    goo_nat(op);
    goo_nat(a);
    goo_nat(b);
    Value result = op == Open ? goo_run_snapshot() : goo_run();
    if (!result) fprintf(stderr, "Foil operation %d failed: %s\n", op, pin_error());
    Value reply = goo_at(result, 0);
    if (reply) goo_commit(0);
    return reply;
}

inline Value start(unsigned width, unsigned side) {
    if (goo_kernel_open(bundle, sizeof(bundle), hash, 4)) {
        fprintf(stderr, "%s\n", pin_error());
        return 0;
    }
    return step(Open, width, side);
}
