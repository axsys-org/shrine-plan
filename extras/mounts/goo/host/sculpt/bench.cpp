#include "session.hpp"
#include "brush.h"
#include <cstring>
#include <vector>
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

// Compare the Slang preview equation against actual Foil releases. The
// full-mesh comparison is outside both the release and undo timers.
static bool brush(unsigned side) {
    constexpr unsigned samples = 64, warmups = 8, drag = 2048;
    Plan runtime{goo_create()};
    PinSession* vm = runtime.get();
    Value reply = start(vm, 64, side);
    if (!reply) return false;
    std::vector<unsigned> initial;
    const Value pages = goo_at(reply, 2);
    for (unsigned i = 0; i < goo_count(pages); ++i) {
        Value page = goo_unpin(goo_at(pages, i));
        for (unsigned j = 0; j < goo_count(page); ++j) initial.push_back(point_height(goo_at(page, j)));
    }
    if (initial.size() != side*side) return false;
    auto current = initial;
    unsigned writes = 0;
    auto apply = [&](Value r) {
        if (!r || override_vertex(r) || goo_count(goo_at(r,2)) || goo_count(goo_at(r,3))) return false;
        Value patch = upload_vertex(r);
        writes = 0;
        return patch && visit_positions(patch, current.size(), [&](unsigned i, Value point) {
            const unsigned y = point_height(point);
            writes += current[i] != y;
            current[i] = y;
        });
    };
    for (unsigned radius : {0u, 2u, 4u, 8u, 16u, 20u, 24u, 28u, 32u, 64u}) {
        const unsigned center = side*(side/2) + side/2;
        if (!step(vm,Select,center,radius)) return false;
        double motion[drag], commit[samples], undo[samples];
        for (unsigned n = 0; n < drag; ++n) {
            auto begin = Clock::now();
            Value frame = step(vm, Preview, center, n%769);
            motion[n] = micros(begin);
            if (!frame || upload_vertex(frame) || goo_count(goo_at(frame,2)) || goo_count(goo_at(frame,3))) return false;
            Value tip = override_vertex(frame);
            if (!matches(tip,center,n%769) || goo_at(tip,2)!=radius || goo_count(goo_at(tip,3))) return false;
        }
        if (!step(vm,Cancel)) return false;
        unsigned misses = 0;
        for (unsigned n = 0; n < warmups + samples; ++n) {
            // Include all four grid edges, a downward stroke and saturation.
            const unsigned edge[] = {0, side-1, side*(side-1), side*side-1, center, center, center, center};
            const unsigned index = n < warmups ? edge[n] : center;
            const unsigned from = initial[index];
            const unsigned to = n == 4 && from ? 0 : (n == 5 ? 768 : from + 384);
            if (!step(vm,Select,index,radius) || !step(vm,Preview,index,to)) return false;
            auto begin = Clock::now();
            if (!apply(step(vm,Commit,index,to))) return false;
            const double elapsed = micros(begin);
            const unsigned changed = writes;
            for (unsigned i = 0; i < current.size(); ++i) {
                const int x = int(i%side) - int(index%side), z = int(i/side) - int(index/side);
                const unsigned y = i == index ? to : brush_height(initial[i],int(to)-int(from),radius*radius,x*x+z*z);
                if (current[i] != y) {
                    fprintf(stderr,"radius=%u center=%u vertex=%u preview=%u committed=%u\n",radius,index,i,y,current[i]);
                    return false;
                }
            }
            begin = Clock::now();
            if (!apply(step(vm,Undo))) return false;
            const double back = micros(begin);
            if (current != initial || writes != changed) return false;
            if (n < warmups) continue;
            commit[n-warmups] = elapsed;
            undo[n-warmups] = back;
            misses += elapsed > 1e6/240;
        }
        std::sort(motion,motion+drag);
        std::sort(commit,commit+samples);
        std::sort(undo,undo+samples);
        constexpr unsigned p95=(samples*95+99)/100-1;
        printf("radius=%u changed=%u drag_p95=%.2fus drag_max=%.2fus commit_p95=%.2fus commit_max=%.2fus undo_p95=%.2fus over_240Hz=%u/%u\n",
               radius,writes,motion[(drag*95+99)/100-1],motion[drag-1],commit[p95],commit[samples-1],undo[p95],misses,samples);
        fflush(stdout);
    }
    return true;
}

int main(int argc, char** argv) {
    if (argc > 1 && !strcmp(argv[1], "--brush")) {
        const unsigned side = argc == 3 ? std::atoi(argv[2]) : 317;
        if (argc > 3 || side < 33 || side > 513) return 2;
        return brush(side) ? 0 : 1;
    }
    unsigned side = argc == 2 ? std::atoi(argv[1]) : 129;
    if (side < 33 || side > 513) return 2;
    for (unsigned width : {128u, 64u, 64u, 128u}) {
        const bool ok = measure(width, side);
        if (!ok) return 1;
    }
}
