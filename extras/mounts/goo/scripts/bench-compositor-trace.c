// Diagnostic hooks for the private, single-output Sway test compositor.
#define _GNU_SOURCE
#define WLR_USE_UNSTABLE
#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wayland-server-core.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_output.h>
#include <wlr/types/wlr_scene.h>
static FILE *logfile;

static void mark(const char *event, uint32_t object, uint32_t arg) {
    if (!logfile) return;
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    fprintf(logfile, "%lld %s %u %u\n", (long long)t.tv_sec * 1000000000 + t.tv_nsec, event, object, arg);
}

// This private replay has one output and one measured application surface.
// Prepend the frame listener so the timestamp precedes Sway's repaint handler.
static void frame(struct wl_listener *listener, void *data) {
    (void)listener;
    (void)data;
    mark("outputFrame", 0, 0);
}

static void applied(struct wl_listener *listener, void *data) {
    (void)listener;
    const struct wlr_surface *surface = data;
    mark("applied", wl_resource_get_id(surface->resource), 0);
}

static struct wl_listener frame_listener = {.notify = frame};
static struct wl_listener apply_listener = {.notify = applied};

static struct wl_listener surface_destroy, output_destroy;

static void detach_surface(struct wl_listener *listener, void *data) {
    (void)data;
    wl_list_remove(&apply_listener.link);
    apply_listener.link.next = NULL;
    wl_list_remove(&listener->link);
}

static void detach_output(struct wl_listener *listener, void *data) {
    (void)data;
    wl_list_remove(&frame_listener.link);
    frame_listener.link.next = NULL;
    wl_list_remove(&listener->link);
}

static void protocol(void *data, enum wl_protocol_logger_type type, const struct wl_protocol_logger_message *msg) {
    (void)data;
    const char *interface = wl_resource_get_class(msg->resource);
    const char *method = msg->message->name;
    if (type == WL_PROTOCOL_LOGGER_REQUEST && !strcmp(interface, "zwlr_virtual_pointer_v1") &&
        !strcmp(method, "motion_absolute")) {
        mark("virtualMotion", wl_resource_get_id(msg->resource), msg->arguments[0].u);
    } else if (type == WL_PROTOCOL_LOGGER_EVENT && !strcmp(interface, "wl_pointer") &&
               !strcmp(method, "motion")) {
        mark("clientMotion", wl_resource_get_id(msg->resource), msg->arguments[0].u);
    }
    if (type == WL_PROTOCOL_LOGGER_REQUEST && !strcmp(interface, "wp_presentation") && !strcmp(method, "feedback")) {
        struct wl_resource *resource = (struct wl_resource *)msg->arguments[0].o;
        if (!apply_listener.link.next) {
            struct wlr_surface *surface = wlr_surface_from_resource(resource);
            wl_list_insert(&surface->events.commit.listener_list, &apply_listener.link);
            surface_destroy.notify = detach_surface;
            wl_signal_add(&surface->events.destroy, &surface_destroy);
        }
        mark("request", wl_resource_get_id(resource), msg->arguments[1].n);
    } else if (type == WL_PROTOCOL_LOGGER_REQUEST && !strcmp(interface, "wl_surface") &&
               (!strcmp(method, "commit") || !strcmp(method, "attach"))) {
        mark(method, wl_resource_get_id(msg->resource), 0);
    } else if (type == WL_PROTOCOL_LOGGER_REQUEST && !strcmp(interface, "wp_fifo_v1")) {
        mark(method, wl_resource_get_id(msg->resource), 0);
    } else if (type == WL_PROTOCOL_LOGGER_EVENT && !strcmp(interface, "wp_presentation_feedback") &&
               !strcmp(method, "presented")) {
        mark("presented", wl_resource_get_id(msg->resource), msg->arguments[2].u);
        // The last page may be followed by an idle output and compositor shutdown.
        fflush(logfile);
    }
}

void wl_display_run(struct wl_display *display) {
    void (*run)(struct wl_display *) = dlsym(RTLD_NEXT, "wl_display_run");
    const char *path = getenv("PETAFAB_COMPOSITOR_TRACE");
    struct wl_protocol_logger *logger = NULL;
    if (path) {
        logfile = fopen(path, "w");
        if (!logfile || !(logger = wl_display_add_protocol_logger(display, protocol, NULL))) abort();
    }
    run(display);
    if (logger) wl_protocol_logger_destroy(logger);
    if (logfile) fclose(logfile);
    logfile = NULL;
}

bool wlr_scene_output_build_state(struct wlr_scene_output *output, struct wlr_output_state *state,
                                  const struct wlr_scene_output_state_options *options) {
    static bool (*build)(struct wlr_scene_output *, struct wlr_output_state *, const struct wlr_scene_output_state_options *);
    if (!build) build = dlsym(RTLD_NEXT, "wlr_scene_output_build_state");
    if (logfile && !frame_listener.link.next) {
        wl_list_insert(&output->output->events.frame.listener_list, &frame_listener.link);
        output_destroy.notify = detach_output;
        wl_signal_add(&output->output->events.destroy, &output_destroy);
    }
    mark("buildBegin", 0, 0);
    bool result = build(output, state, options);
    mark("buildEnd", 0, result);
    return result;
}

bool wlr_output_commit_state(struct wlr_output *output, const struct wlr_output_state *state) {
    static bool (*commit)(struct wlr_output *, const struct wlr_output_state *);
    if (!commit) commit = dlsym(RTLD_NEXT, "wlr_output_commit_state");
    mark("outputCommit", 0, 0);
    bool result = commit(output, state);
    mark("outputReturn", 0, result);
    if (logfile) fflush(logfile);
    return result;
}
