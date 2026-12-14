// Trace-only callback invoked by Petafab before Vulkan commits a new page.
#define _POSIX_C_SOURCE 200809L
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wayland-client.h>
#include "presentation-time.h"

static FILE *output;
static struct wp_presentation *presentation;
static int clock_id = -1;
static int initialized;
static int audit_commits;

static uint64_t now_ns(void) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now)) abort();
    return now.tv_sec * UINT64_C(1000000000) + now.tv_nsec;
}

static void advertised_clock(void *data, struct wp_presentation *p, uint32_t id) {
    clock_id = (int)id;
}

static const struct wp_presentation_listener clock_events = {.clock_id = advertised_clock};

static void global(void *data, struct wl_registry *registry, uint32_t name,
                   const char *interface, uint32_t version) {
    if (!presentation && !strcmp(interface, wp_presentation_interface.name)) {
        presentation = wl_registry_bind(registry, name, &wp_presentation_interface, 1);
        wp_presentation_add_listener(presentation, &clock_events, NULL);
    }
}

static void removed(void *data, struct wl_registry *registry, uint32_t name) {}
static const struct wl_registry_listener globals = {.global = global, .global_remove = removed};

static void setup(struct wl_display *display, struct wl_surface *surface) {
    const char *path = getenv("PETAFAB_PRESENT_TRACE");
    if (!path) return;
    audit_commits = getenv("WAYLAND_DEBUG") != NULL;
    if (!(output = fopen(path, "a"))) { perror(path); abort(); }
    // Only the first application frame performs roundtrips, before input trials.
    struct wl_event_queue *queue = wl_display_create_queue(display);
    struct wl_display *local = wl_proxy_create_wrapper(display);
    if (!queue || !local) abort();
    wl_proxy_set_queue((struct wl_proxy *)local, queue);
    struct wl_registry *registry = wl_display_get_registry(local);
    wl_proxy_wrapper_destroy(local);
    wl_registry_add_listener(registry, &globals, NULL);
    if (wl_display_roundtrip_queue(display, queue) < 0 ||
        wl_display_roundtrip_queue(display, queue) < 0) abort();
    if (presentation) {
        // The SDL event loop drains the queue that owns this actual window.
        wl_proxy_set_queue((struct wl_proxy *)presentation, wl_proxy_get_queue((struct wl_proxy *)surface));
    }
    wl_registry_destroy(registry);
    wl_event_queue_destroy(queue);
    fprintf(output, "{\"type\":\"clock\",\"clockId\":%d,\"monotonic\":%s}\n",
            clock_id, clock_id == CLOCK_MONOTONIC ? "true" : "false");
    fflush(output);
}

static void sync_output(void *data, struct wp_presentation_feedback *f, struct wl_output *o) {}

static void presented(void *data, struct wp_presentation_feedback *feedback,
                      uint32_t hi, uint32_t lo, uint32_t nsec, uint32_t refresh,
                      uint32_t seq_hi, uint32_t seq_lo, uint32_t flags) {
    uint64_t receipt = now_ns();
    uint64_t present = (((uint64_t)hi << 32) | lo) * UINT64_C(1000000000) + nsec;
    uint64_t sequence = ((uint64_t)seq_hi << 32) | seq_lo;
    fprintf(output, "{\"type\":\"presented\",\"seq\":%" PRIuPTR ",\"presentNs\":%" PRIu64
            ",\"receiptNs\":%" PRIu64 ",\"refreshNs\":%u,\"outputSequence\":%" PRIu64
            ",\"flags\":%u}\n", (uintptr_t)data, present, receipt, refresh, sequence, flags);
    fflush(output);
    wp_presentation_feedback_destroy(feedback);
}

static void discarded(void *data, struct wp_presentation_feedback *feedback) {
    fprintf(output, "{\"type\":\"discarded\",\"seq\":%" PRIuPTR ",\"receiptNs\":%" PRIu64 "}\n",
            (uintptr_t)data, now_ns());
    fflush(output);
    wp_presentation_feedback_destroy(feedback);
}

static const struct wp_presentation_feedback_listener events = {
    .sync_output = sync_output, .presented = presented, .discarded = discarded
};

void petafab_trace_present(struct wl_display *display, struct wl_surface *surface, uint64_t seq) {
    if (!display || !surface) return;
    if (!initialized) {
        initialized = 1;
        setup(display, surface);
    }
    if (!presentation || !seq) return;
    struct wp_presentation_feedback *feedback = wp_presentation_feedback(presentation, surface);
    if (audit_commits)
        fprintf(stderr, "page-feedback seq=%" PRIu64 " surface=%u feedback=%u\n", seq,
                wl_proxy_get_id((struct wl_proxy *)surface), wl_proxy_get_id((struct wl_proxy *)feedback));
    wp_presentation_feedback_add_listener(feedback, &events, (void *)(uintptr_t)seq);
}
