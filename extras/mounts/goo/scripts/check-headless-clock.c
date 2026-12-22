// Exercise the headless backend clock independently of GPU or input availability.
#define _POSIX_C_SOURCE 200809L
#define WLR_USE_UNSTABLE
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <wayland-server-core.h>
#include <wlr/backend/headless.h>
#include <wlr/types/wlr_output.h>

struct test {
    struct wl_listener frame;
    struct wlr_output *output;
    uint64_t count, first, last, work;
    int idle;
};

static uint64_t now_ns(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) abort();
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static void on_frame(struct wl_listener *listener, void *data) {
    struct test *test = wl_container_of(listener, test, frame);
    (void)data;
    uint64_t begin = now_ns();
    if (test->idle) abort();
    if (!test->count++) test->first = begin;
    test->last = begin;
    if (test->count == 1025) return;
    // Model the observed frame-to-commit work, recording the actual cost.
    struct timespec work = {.tv_nsec = 350000};
    while (nanosleep(&work, &work) < 0 && errno == EINTR) {}
    struct wlr_output_state state;
    wlr_output_state_init(&state);
    test->work += now_ns() - begin;
    if (!wlr_output_commit_state(test->output, &state)) abort();
    wlr_output_state_finish(&state);
}

int main(void) {
    struct wl_event_loop *loop = wl_event_loop_create();
    if (!loop) return 1;
    struct wlr_backend *backend = wlr_headless_backend_create(loop);
    if (!backend) return 1;
    struct test test = {.output = wlr_headless_add_output(backend, 640, 760), .frame.notify = on_frame};
    if (!test.output || !wlr_backend_start(backend)) return 1;
    wl_signal_add(&test.output->events.frame, &test.frame);
    struct wlr_output_state state;
    wlr_output_state_init(&state);
    wlr_output_state_set_enabled(&state, true);
    wlr_output_state_set_custom_mode(&state, 640, 760, 240000);
    if (!wlr_output_commit_state(test.output, &state)) return 1;
    wlr_output_state_finish(&state);
    uint64_t timeout = now_ns() + 15000000000;
    while (test.count < 1025) {
        if (wl_event_loop_dispatch(loop, 100) < 0 || now_ns() > timeout) return 1;
    }
    printf("{\"intervals\":1024,\"hz\":%.4f,\"meanWorkNs\":%.0f}\n",
           1024e9 / (test.last - test.first), test.work / 1024.0);
    // Finishing the last tick without a commit must let the backend sleep.
    test.idle = 1;
    uint64_t until = now_ns() + 50000000;
    while (now_ns() < until) {
        if (wl_event_loop_dispatch(loop, 10) < 0) return 1;
    }
    wl_list_remove(&test.frame.link);
    wlr_backend_destroy(backend);
    wl_event_loop_destroy(loop);
    return 0;
}
