#include "session.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>

using Clock = std::chrono::steady_clock;
static double micros(Clock::time_point t) {
    return std::chrono::duration<double, std::micro>(Clock::now() - t).count();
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
            Value patch = goo_at(goo_at(reply, 1), 0);
            Value y = goo_at(goo_at(patch, 1), 1);
            if (!reply || goo_at(patch, 0) != index || goo_at(y, 0) != 2*height ||
                goo_count(goo_at(reply, 2)) || goo_count(goo_at(reply, 3))) return false;
        }
        worstPair = std::max(worstPair, pair);
        if (pair > 1e6 / 240) ++misses;
    }
    std::sort(preview, preview + samples);
    std::sort(commit, commit + samples);
    constexpr unsigned p95 = (samples * 95 + 99)/100 - 1;
    printf("%u points %u triangles width=%u pages=%u+%u open=%.1fms preview p50/p95=%.2f/%.2fus commit p50/p95=%.2f/%.2fus "
           "max preview/commit/pair=%.2f/%.2f/%.2fus over_240Hz=%u/%u\n",
           count, 2*(side-1)*(side-1), width, pages, faces, ms, preview[samples/2], preview[p95], commit[samples/2], commit[p95],
           worstPreview, worstCommit, worstPair, misses, samples + warmups);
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
