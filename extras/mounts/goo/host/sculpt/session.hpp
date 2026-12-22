#pragma once
#include <cstdint>
#include <cstdio>
#include "sculpt.h"

#include "patch.hpp"

enum Action { Open, Preview, Commit, Undo, Select, Cancel, Orbit, Zoom, Material, Inspect, Sample };

// The reply is borrowed only until the next call. Enki roots the current version.
inline Value step(PinSession *vm, Action op, unsigned a = 0, unsigned b = 0) {
    goo_begin(vm, 0);
    goo_nat(vm, op);
    goo_nat(vm, a);
    goo_nat(vm, b);
    Value result = op == Open ? goo_run_snapshot(vm) : goo_run(vm);
    if (!result) fprintf(stderr, "Foil operation %d failed: %s\n", op, goo_error(vm));
    Value reply = goo_at(result, 0);
    if (reply && op < Inspect) goo_commit(vm, 0);
    return reply;
}

// Terrain heights are nonnegative PLAN signed integers in mesh-local ticks.
inline unsigned point_height(Value point) {
    return unsigned(goo_at(goo_at(point, 1), 0) / 2);
}

inline Value override_vertex(Value reply) {
    return goo_at(goo_at(goo_at(reply, 4), 0), 0);
}
inline Value upload_vertex(Value reply) {
    return goo_at(goo_at(reply, 1), 0);
}

inline Value start(PinSession *vm, unsigned width, unsigned side) {
    if (goo_kernel_open(vm, bundle, sizeof(bundle), hash, 4)) {
        fprintf(stderr, "%s\n", goo_error(vm));
        return 0;
    }
    return step(vm, Open, width, side);
}
