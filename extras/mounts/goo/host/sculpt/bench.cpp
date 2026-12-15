#include "session.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>

using Clock = std::chrono::steady_clock;
static double micros(Clock::time_point t) {
    return std::chrono::duration<double, std::micro>(Clock::now() - t).count();
}

static bool matches(Value patch, unsigned index, unsigned height) {
    if (!patch || goo_at(patch, 0) != index) return false;
    Value point = goo_at(patch, 1);
    return goo_at(goo_at(point, 1), 0) == 2*height;
}

// A continuous stroke keeps its subscriptions, unlike the new picks below.
static bool continuous(PinSession *vm, unsigned vertex) {
    constexpr unsigned samples = 2048;
    double elapsed[samples];
    for (Action op : {Preview, Orbit}) {
        if (!step(vm, op == Preview ? Select : Cancel, vertex)) return false;
        for (unsigned i = 0; i < samples; ++i) {
            auto begin = Clock::now();
            Value reply = op == Preview ? step(vm, Preview, vertex, i % 769) : step(vm, Orbit, 2000);
            elapsed[i] = micros(begin);
            if (!reply || upload_vertex(reply) || goo_count(goo_at(reply, 2)) || goo_count(goo_at(reply, 3))) return false;
            Value tip = override_vertex(reply);
            if (op == Preview ? !matches(tip, vertex, i % 769) : tip != 0) return false;
        }
        std::sort(elapsed, elapsed + samples);
        printf(" %s p95/max=%.2f/%.2fus", op == Preview ? "drag" : "orbit",
               elapsed[(samples * 95 + 99)/100 - 1], elapsed[samples-1]);
    }
    return true;
}

static bool measure(unsigned width, unsigned side) {
    constexpr unsigned samples = 1024, warmups = 64;
    double preview[samples], commit[samples];
    double worstPreview = 0, worstCommit = 0, worstPair = 0;
    unsigned misses = 0;
    Plan runtime{goo_create()};
    PinSession *vm = runtime.get();
    auto begin = Clock::now();
    Value opened = start(vm, width, side);
    if (!opened) return false;
    const double ms = micros(begin) / 1000;
    const unsigned pages = goo_count(goo_at(opened, 2)), faces = goo_count(goo_at(opened, 3));
    const unsigned count = side * side;
    if (pages != (count + width - 1) / width || faces != (2*(side-1)*(side-1) + width-1) / width) return false;
    for (unsigned n = 0; n < samples + warmups; ++n) {
        unsigned index = (n * 65537u + 17) % count, height = 301 + n % 650;
        double pair = 0;
        for (Action action : {Preview, Commit}) {
            begin = Clock::now();
            Value reply = step(vm, action, index, height);
            double us = micros(begin);
            pair += us;
            double &worst = action == Preview ? worstPreview : worstCommit;
            worst = std::max(worst, us);
            // Include the first edit in the maxima. Keep the existing warm p95s.
            if (n >= warmups) (action == Preview ? preview : commit)[n-warmups] = us;
            Value patch = action == Preview ? override_vertex(reply) : upload_vertex(reply);
            if (action == Preview ? upload_vertex(reply) : override_vertex(reply)) return false;
            if (!matches(patch, index, height) ||
                goo_count(goo_at(reply, 2)) || goo_count(goo_at(reply, 3))) return false;
        }
        worstPair = std::max(worstPair, pair);
        if (pair > 1e6 / 240) ++misses;
    }
    std::sort(preview, preview + samples);
    std::sort(commit, commit + samples);
    constexpr unsigned p95 = (samples * 95 + 99)/100 - 1;
    printf("%u points %u triangles width=%u pages=%u+%u open=%.1fms preview p50/p95=%.2f/%.2fus commit p50/p95=%.2f/%.2fus "
           "max preview/commit/pair=%.2f/%.2f/%.2fus over_240Hz=%u/%u",
           count, 2*(side-1)*(side-1), width, pages, faces, ms, preview[samples/2], preview[p95], commit[samples/2], commit[p95],
           worstPreview, worstCommit, worstPair, misses, samples + warmups);
    if (!continuous(vm, count / 2)) return false;
    puts("");
    fflush(stdout);
    return true;
}

int main(int argc, char** argv) {
    unsigned side = argc == 2 ? std::atoi(argv[1]) : 129;
    if (side < 33 || side > 513) return 2;
    for (unsigned width : {128u, 64u, 64u, 128u}) {
        const bool ok = measure(width, side);
        if (!ok) return 1;
    }
}
