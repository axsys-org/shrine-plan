// Headless Wayland input-to-observed-pixels measurement. The process times key
// submission and arrival of the first screencopy frame containing the change
// on CLOCK_MONOTONIC. This includes compositor sampling and readback.
#define _GNU_SOURCE
#include <errno.h>
#include <inttypes.h>
#include <limits.h>
#include <linux/input-event-codes.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/inotify.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon.h>
#include "keyboard.h"
#include "pointer.h"
#include "screencopy.h"

static struct wl_display *display;
static struct wl_output *output;
static struct wl_seat *seat;
static struct wl_shm *shm;
static struct zwlr_screencopy_manager_v1 *capture_manager;
static struct zwp_virtual_keyboard_manager_v1 *keyboard_manager;
static struct zwp_virtual_keyboard_v1 *keyboard;
static struct zwlr_virtual_pointer_manager_v1 *pointer_manager;
static uint32_t shift_mask;
static int omit_capture, fine_drag;
static int headless_output, output_count, seat_count, scale, output_width, output_height;
static int left, top, width, height;
static struct wl_buffer *buffer;
static uint32_t stride, format;
static uint8_t *pixels, *baseline;
static uint64_t ready_ns;
static FILE *trace;
static uint64_t request_ns, copy_ns, capture_ns, input_flush_ns;
static unsigned capture_requests;
static FILE *feedback;
static int feedback_watch;
static uint64_t expected_seq;

static void fail(const char *message) {
    fprintf(stderr, "bench-input-probe: %s\n", message);
    exit(1);
}

static uint64_t now_ns(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) fail("clock_gettime");
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static int argument(const char *s, int min, int max) {
    char *end;
    long n = strtol(s, &end, 10);
    if (!*s || *end || n < min || n > max) fail("invalid numeric argument");
    return (int)n;
}

static void geometry(void *p, struct wl_output *o, int32_t x, int32_t y, int32_t pw, int32_t ph,
                     int32_t subpixel, const char *make, const char *model, int32_t transform) {}
static void mode(void *p, struct wl_output *o, uint32_t flags, int32_t w, int32_t h, int32_t refresh) {
    if (flags & WL_OUTPUT_MODE_CURRENT) { output_width = w; output_height = h; }
}
static void done(void *p, struct wl_output *o) {}
static void description(void *p, struct wl_output *o, const char *s) {}
static void output_scale(void *p, struct wl_output *o, int32_t value) { scale = value; }
static void output_name(void *p, struct wl_output *o, const char *s) {
    headless_output = !strncmp(s, "HEADLESS-", 9);
}
static const struct wl_output_listener output_events = {
    .geometry=geometry, .mode=mode, .done=done, .scale=output_scale, .name=output_name, .description=description,
};

static void global(void *p, struct wl_registry *r, uint32_t name, const char *interface, uint32_t version) {
    if (!strcmp(interface, "wl_output")) {
        ++output_count;
        if (version >= 4 && !output) {
            output = wl_registry_bind(r, name, &wl_output_interface, 4);
            wl_output_add_listener(output, &output_events, NULL);
        }
    } else if (!strcmp(interface, "wl_shm")) {
        shm = wl_registry_bind(r, name, &wl_shm_interface, 1);
    } else if (!strcmp(interface, "wl_seat")) {
        ++seat_count;
        if (!seat) seat = wl_registry_bind(r, name, &wl_seat_interface, 1);
    } else if (!feedback && !omit_capture && !strcmp(interface, "zwlr_screencopy_manager_v1")) {
        capture_manager = wl_registry_bind(r, name, &zwlr_screencopy_manager_v1_interface, 1);
    } else if (!strcmp(interface, "zwp_virtual_keyboard_manager_v1")) {
        keyboard_manager = wl_registry_bind(r, name, &zwp_virtual_keyboard_manager_v1_interface, 1);
    } else if (!strcmp(interface, "zwlr_virtual_pointer_manager_v1") && version >= 2) {
        pointer_manager = wl_registry_bind(r, name, &zwlr_virtual_pointer_manager_v1_interface, 2);
    }
}
static void removed(void *p, struct wl_registry *r, uint32_t name) {}
static const struct wl_registry_listener globals = {.global=global, .global_remove=removed};

static int memory_fd(size_t size) {
    int fd = memfd_create("input-probe", MFD_CLOEXEC);
    if (fd < 0 || ftruncate(fd, (off_t)size)) fail("allocating shared memory");
    return fd;
}

static void attach_keyboard(void) {
    struct xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    if (!ctx) fail("xkb context");
    const struct xkb_rule_names names = {.layout="us"};
    struct xkb_keymap *map = xkb_keymap_new_from_names(ctx, &names, XKB_KEYMAP_COMPILE_NO_FLAGS);
    if (!map) fail("xkb US keymap");
    char *text = xkb_keymap_get_as_string(map, XKB_KEYMAP_FORMAT_TEXT_V1);
    if (!text) fail("serializing keymap");
    const size_t len = strlen(text) + 1;
    int fd = memory_fd(len);
    void *mem = mmap(NULL, len, PROT_WRITE, MAP_SHARED, fd, 0);
    if (mem == MAP_FAILED) fail("mapping keymap");
    memcpy(mem, text, len);
    munmap(mem, len);
    const xkb_mod_index_t shift = xkb_keymap_mod_get_index(map, XKB_MOD_NAME_SHIFT);
    if (shift >= 32) fail("missing shift modifier");
    shift_mask = 1u << shift;
    keyboard = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(keyboard_manager, seat);
    zwp_virtual_keyboard_v1_keymap(keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, (uint32_t)len);
    close(fd);
    free(text);
    xkb_keymap_unref(map);
    xkb_context_unref(ctx);
    if (wl_display_roundtrip(display) < 0) fail("attaching virtual keyboard");
    usleep(250000);
}

static void on_buffer(void *p, struct zwlr_screencopy_frame_v1 *f, uint32_t fmt,
                      uint32_t w, uint32_t h, uint32_t row) {
    if (w != (uint32_t)width || h != (uint32_t)height || row < w*4 || row > 65536)
        fail("capture rectangle is clipped or scaled");
    if (fmt != WL_SHM_FORMAT_ARGB8888 && fmt != WL_SHM_FORMAT_XRGB8888 &&
        fmt != WL_SHM_FORMAT_ABGR8888 && fmt != WL_SHM_FORMAT_XBGR8888)
        fail("output requires an unsupported pixel format");
    if (!buffer) {
        stride = row;
        format = fmt;
        const size_t count = (size_t)h * stride;
        int fd = memory_fd(count);
        pixels = mmap(NULL, count, PROT_READ, MAP_SHARED, fd, 0);
        if (pixels == MAP_FAILED) fail("mapping capture");
        struct wl_shm_pool *pool = wl_shm_create_pool(shm, fd, (int)count);
        buffer = wl_shm_pool_create_buffer(pool, 0, width, height, row, fmt);
        wl_shm_pool_destroy(pool);
        close(fd);
        baseline = malloc(count);
        if (!baseline) fail("allocating baseline");
    } else if (row != stride || fmt != format) fail("output changed during measurement");
    if (trace) copy_ns = now_ns();
    zwlr_screencopy_frame_v1_copy(f, buffer);
}
static void flags(void *p, struct zwlr_screencopy_frame_v1 *f, uint32_t flags) {}
static void captured(void *p, struct zwlr_screencopy_frame_v1 *f, uint32_t hi, uint32_t lo, uint32_t nsec) {
    ready_ns = now_ns();
    capture_ns = (((uint64_t)hi << 32) | lo) * UINT64_C(1000000000) + nsec;
}
static void failed(void *p, struct zwlr_screencopy_frame_v1 *f) { fail("compositor rejected screencopy"); }
static const struct zwlr_screencopy_frame_v1_listener captures = {
    .buffer=on_buffer, .flags=flags, .ready=captured, .failed=failed,
};

static void capture(uint64_t deadline) {
    ++capture_requests;
    ready_ns = 0;
    if (trace) request_ns = now_ns();
    struct zwlr_screencopy_frame_v1 *frame =
        zwlr_screencopy_manager_v1_capture_output_region(capture_manager, 0, output, left, top, width, height);
    zwlr_screencopy_frame_v1_add_listener(frame, &captures, NULL);
    while (!ready_ns) {
        if (wl_display_dispatch_pending(display) < 0) fail("dispatch");
        if (ready_ns) break;
        if (wl_display_flush(display) < 0) fail("flush");
        if (trace && !input_flush_ns) input_flush_ns = now_ns();
        const uint64_t now = now_ns();
        if (now >= deadline) fail("timed out waiting for a glyph change; verify focus and rectangle");
        struct pollfd fd = {.fd=wl_display_get_fd(display), .events=POLLIN};
        int count = poll(&fd, 1, (int)((deadline - now + 999999)/1000000));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0 || !(fd.revents & POLLIN) || wl_display_dispatch(display) < 0)
            fail("screencopy did not complete before deadline");
    }
    zwlr_screencopy_frame_v1_destroy(frame);
}

static int different_pixel(int x, int y) {
    const size_t offset = (size_t)y * stride + x * 4;
    int delta = 0;
    for (int c=0; c<3; ++c) delta += abs((int)pixels[offset+c] - baseline[offset+c]);
    return delta >= 135;
}

static int changed_columns(void) {
    int columns = 0;
    for (int x=0; x<width; ++x) {
        for (int y=0; y<height; ++y) {
            if (different_pixel(x,y)) {
                ++columns;
                break;
            }
        }
    }
    return columns;
}

// A forward sample crops the text in five editable 48px rows starting
// four pixels inside the viewport. Ignore their top/bottom focus outlines
// and require changed glyph strokes in two nonadjacent rows.
static int page_advanced(void) {
    int first_band = -1;
    for (int band = 0; band * 48 + 5 < height; ++band) {
        int columns = 0;
        for (int x = 2; x < width - 2; ++x) {
            for (int y = band * 48 + 5; y < height && y < band * 48 + 29; ++y) {
                if (different_pixel(x,y)) {
                    ++columns;
                    break;
                }
            }
            if (columns >= 2) break;
        }
        if (columns >= 2) {
            if (first_band < 0) first_band = band;
            if (band >= first_band + 2) return 1;
        }
    }
    return 0;
}

static unsigned phase = 29123;
enum workload { TEXT, TOGGLE, PAGE, FORWARD };

// Open-loop input. A late or discarded presentation must not slow the sender.
static void paced_pages(int n, int warmups) {
    if (!trace) fail("paced workload requires PETAFAB_PROBE_TRACE");
    const uint64_t epoch = now_ns() + 10000000;
    for (int i = 0; i < n + warmups; ++i) {
        const uint64_t due = epoch + (uint64_t)i * 1000000000 / 240;
        struct timespec deadline = {.tv_sec=due/1000000000, .tv_nsec=due%1000000000};
        int error;
        do { error = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &deadline, NULL); } while (error == EINTR);
        if (error) fail("waiting for planned input");
        uint64_t start = now_ns();
        zwp_virtual_keyboard_v1_key(keyboard, start/1000000, KEY_PAGEDOWN, WL_KEYBOARD_KEY_STATE_PRESSED);
        zwp_virtual_keyboard_v1_key(keyboard, start/1000000, KEY_PAGEDOWN, WL_KEYBOARD_KEY_STATE_RELEASED);
        if (wl_display_flush(display) < 0) fail("flushing paced input");
        fprintf(trace, "{\"seq\":%d,\"sample\":%d,\"dueNs\":%" PRIu64 ",\"inputNs\":%" PRIu64 "}\n",
                i+1, i-warmups, due, start);
    }
    // Drain feedback for every offered key, including discarded commits.
    uint64_t end = now_ns() + UINT64_C(15000000000);
    for (int received = 0; received < n + warmups;) {
        char line[512];
        clearerr(feedback);
        if (fgets(line, sizeof(line), feedback)) {
            if (!strstr(line, "\"type\":\"presented\"") && !strstr(line, "\"type\":\"discarded\""))
                fail("unexpected surface feedback");
            ++received;
        } else {
            if (now_ns() > end) fail("incomplete paced feedback");
            usleep(1000);
        }
    }
    printf("{\"steps\":%d,\"warmup_steps\":%d,\"offeredHz\":240,\"captureRequests\":%u,\"screencopyBound\":%s}\n",
           n, warmups, capture_requests, capture_manager ? "true" : "false");
}

// The presentation hook writes one complete line per committed page, flushing
// after the callback. Waiting here permits one outstanding key at a time and
// makes no Wayland requests to capture or wake the output.
static void follow_presentations(void) {
    const char *path = getenv("PETAFAB_PRESENT_TRACE");
    if (!path || !(feedback = fopen(path, "r"))) fail("opening application presentation trace");
    feedback_watch = inotify_init1(IN_CLOEXEC);
    if (feedback_watch < 0 || inotify_add_watch(feedback_watch, path, IN_MODIFY | IN_CLOSE_WRITE) < 0)
        fail("watching presentation trace");
    char line[512];
    if (!fgets(line, sizeof(line), feedback) || !strstr(line, "\"monotonic\":true"))
        fail("application presentation feedback requires CLOCK_MONOTONIC");
}

static uint64_t await_presentation(uint64_t deadline) {
    char line[512];
    ++expected_seq;
    for (;;) {
        clearerr(feedback);
        if (fgets(line, sizeof(line), feedback)) {
            uint64_t seq, present;
            if (sscanf(line, "{\"type\":\"presented\",\"seq\":%" SCNu64 ",\"presentNs\":%" SCNu64,
                       &seq, &present) != 2 || seq != expected_seq)
                fail("presentation was discarded or the page sequence does not match");
            return present;
        }
        const uint64_t now = now_ns();
        if (now >= deadline) fail("timed out waiting for application presentation");
        struct pollfd fd = {.fd=feedback_watch, .events=POLLIN};
        int count = poll(&fd, 1, (int)((deadline-now+999999)/1000000));
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0 || !(fd.revents & POLLIN)) fail("presentation trace did not advance");
        char events[4096];
        if (read(feedback_watch, events, sizeof(events)) < 0 && errno != EINTR)
            fail("reading presentation notifications");
    }
}

static double sample(int changed, enum workload work, int index) {
    // The same reproducible jitter covers different points in a refresh cycle on both hosts.
    phase = 1664525 * phase + 1013904223;
    usleep(phase % 16667);
    uint32_t key = changed ? KEY_W : KEY_BACKSPACE;
    if (work == TOGGLE) key = KEY_SPACE;
    if (work == PAGE || work == FORWARD) key = changed ? KEY_PAGEDOWN : KEY_PAGEUP;
    zwp_virtual_keyboard_v1_modifiers(keyboard, work == TEXT && changed ? shift_mask : 0, 0, 0, 0);
    uint64_t start = now_ns();
    input_flush_ns = 0;
    uint32_t ms = (uint32_t)(start / 1000000);
    zwp_virtual_keyboard_v1_key(keyboard, ms, key, WL_KEYBOARD_KEY_STATE_PRESSED);
    zwp_virtual_keyboard_v1_key(keyboard, ms, key, WL_KEYBOARD_KEY_STATE_RELEASED);
    zwp_virtual_keyboard_v1_modifiers(keyboard, 0, 0, 0, 0);
    // A first visit includes serving the prepared Foil page. Long requests
    // belong in the sample distribution and keep their original start time.
    const uint64_t timeout = work == FORWARD || work == PAGE ? UINT64_C(15000000000) : UINT64_C(2000000000);
    const uint64_t deadline = start + timeout;
    if (feedback) {
        if (wl_display_flush(display) < 0) fail("flushing presentation-only input");
        const uint64_t flushed = now_ns();
        const uint64_t presented = await_presentation(deadline);
        if (presented < start) fail("presentation timestamp precedes its matching key");
        if (trace)
            fprintf(trace, "{\"sample\":%d,\"key\":%u,\"inputNs\":%" PRIu64
                    ",\"inputFlushNs\":%" PRIu64 ",\"seq\":%" PRIu64 ",\"presentNs\":%" PRIu64 "}\n",
                    index, key, start, flushed, expected_seq, presented);
        return (double)(presented - start) / 1000;
    }
    do {
        capture(deadline);
        int match = work == FORWARD ? page_advanced() : ((changed_columns() >= 5) == changed);
        if (trace)
            fprintf(trace, "{\"sample\":%d,\"key\":%u,\"inputNs\":%" PRIu64
                    ",\"inputFlushNs\":%" PRIu64 ",\"requestNs\":%" PRIu64
                    ",\"copyNs\":%" PRIu64 ",\"captureNs\":%" PRIu64
                    ",\"readyNs\":%" PRIu64 ",\"matched\":%s}\n",
                    index, key, start, input_flush_ns, request_ns, copy_ns,
                    capture_ns, ready_ns, match ? "true" : "false");
        if (match) return (double)(ready_ns-start) / 1000;
    } while (now_ns() < deadline);
    if (work == FORWARD) fail("PageDown did not change two separate rows; check start, row count and crop");
    if (work == PAGE) fail(changed ? "PageDown did not show the next page" : "PageUp did not restore the original rows");
    if (work == TOGGLE) fail(changed ? "Space did not check control" : "Space did not restore unchecked control");
    fail(changed ? "W did not appear in focused field" : "Backspace did not restore empty field");
    return 0;
}

static int compare_double(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x>y) - (x<y);
}
static void report(const char *name, double *values, int n) {
    printf("\"%s\":{\"samples_us\":[", name);
    for (int i=0; i<n; ++i) printf("%s%.3f", i ? "," : "", values[i]);
    qsort(values, (size_t)n, sizeof(*values), compare_double);
    printf("],\"p50_us\":%.3f,\"p95_us\":%.3f}", values[(n*50+99)/100-1], values[(n*95+99)/100-1]);
}

static void connect_headless(int require_scale_one) {
    display=wl_display_connect(NULL);
    if (!display) fail("could not connect to the private Wayland display");
    struct wl_registry *registry=wl_display_get_registry(display);
    wl_registry_add_listener(registry, &globals, NULL);
    if (wl_display_roundtrip(display)<0 || wl_display_roundtrip(display)<0) fail("Wayland registry");
    if (output_count!=1 || seat_count!=1 || !headless_output || scale<1 || (require_scale_one && scale!=1))
        fail("requires one headless output and one seat; measurements require scale 1");
}

static void pointer_event(const char *operation, const char *x, const char *y, char **drag) {
    connect_headless(0);
    if (!pointer_manager || output_width < 1 || output_height < 1) fail("virtual pointer or output size unavailable");
    struct zwlr_virtual_pointer_v1 *pointer =
        zwlr_virtual_pointer_manager_v1_create_virtual_pointer_with_output(pointer_manager, seat, output);
    if (wl_display_roundtrip(display) < 0) fail("virtual pointer creation");
    usleep(120000); // let the target bind the seat's newly advertised pointer capability
    uint32_t ms = now_ns()/1000000;
    zwlr_virtual_pointer_v1_motion_absolute(pointer, ms, argument(x, 0, output_width - 1),
                                           argument(y, 0, output_height - 1), output_width, output_height);
    zwlr_virtual_pointer_v1_frame(pointer);
    if (wl_display_roundtrip(display) < 0) fail("virtual pointer motion");
    usleep(80000);
    ms = now_ns()/1000000;
    const int stop_after_drag = !strcmp(operation, "--drag");
    if (drag) {
        const int start = argument(x, 0, output_width-1), end = argument(drag[0], 0, output_width-1);
        const int row = argument(y, 0, output_height-1);
        const int end_row = stop_after_drag ? argument(drag[1], 0, output_height-1) : row;
        const int steps = stop_after_drag ? 12 : 192;
        zwlr_virtual_pointer_v1_button(pointer, ms, BTN_LEFT, WL_POINTER_BUTTON_STATE_PRESSED);
        zwlr_virtual_pointer_v1_frame(pointer);
        for (int n=1; n<=steps; ++n) {
            zwlr_virtual_pointer_v1_motion_absolute(pointer, now_ns()/1000000, start+(end-start)*n/steps,
                                                   row+(end_row-row)*n/steps, output_width, output_height);
            zwlr_virtual_pointer_v1_frame(pointer);
            wl_display_flush(display);
            usleep(1000);
        }
        uint64_t release = now_ns();
        ms = release/1000000;
        zwlr_virtual_pointer_v1_button(pointer, ms, BTN_LEFT, WL_POINTER_BUTTON_STATE_RELEASED);
        zwlr_virtual_pointer_v1_frame(pointer);
        if (!stop_after_drag) {
            zwlr_virtual_pointer_v1_motion_absolute(pointer, ms, argument(drag[1],0,output_width-1),
                                                    argument(drag[2],0,output_height-1), output_width, output_height);
            zwlr_virtual_pointer_v1_frame(pointer);
            printf("%llu\n", (unsigned long long)release);
        }
    }
    if ((drag && !stop_after_drag) || !strcmp(operation, "--click") || !strcmp(operation, "--right-click")) {
        const uint32_t button = !strcmp(operation, "--right-click") ? BTN_RIGHT : BTN_LEFT;
        zwlr_virtual_pointer_v1_button(pointer, ms, button, WL_POINTER_BUTTON_STATE_PRESSED);
        zwlr_virtual_pointer_v1_frame(pointer);
        zwlr_virtual_pointer_v1_button(pointer, ms + 1, button, WL_POINTER_BUTTON_STATE_RELEASED);
    } else if (!drag) {
        const int steps = !strcmp(operation, "--wheel-up") || !strcmp(operation, "--wheel-left") ? -1 : 1;
        const uint32_t axis = !strcmp(operation, "--wheel-left") || !strcmp(operation, "--wheel-right") ?
                              WL_POINTER_AXIS_HORIZONTAL_SCROLL : WL_POINTER_AXIS_VERTICAL_SCROLL;
        zwlr_virtual_pointer_v1_axis_source(pointer, WL_POINTER_AXIS_SOURCE_WHEEL);
        zwlr_virtual_pointer_v1_axis_discrete(pointer, ms, axis,
                                              wl_fixed_from_int(15 * steps), steps);
    }
    zwlr_virtual_pointer_v1_frame(pointer);
    if (wl_display_roundtrip(display) < 0) fail("virtual pointer input");
    usleep(60000);
    zwlr_virtual_pointer_v1_destroy(pointer);
    wl_display_flush(display);
}

#include "bench-thumb.h"

// Stay attached while the native clients paint their hover states. Each input
// line gives an absolute position, button transition or wheel step. EOF releases the seat.
static void pointer_session(void) {
    connect_headless(0);
    if (!pointer_manager || output_width < 1 || output_height < 1) fail("headless pointer unavailable");
    struct zwlr_virtual_pointer_v1 *pointer =
        zwlr_virtual_pointer_manager_v1_create_virtual_pointer_with_output(pointer_manager, seat, output);
    if (wl_display_roundtrip(display) < 0) fail("headless pointer creation");
    usleep(120000);
    char line[128];
    while (fgets(line, sizeof(line), stdin)) {
        int x, y;
        const char *reply = "moved";
        int wheel;
        if (!strcmp(line, "down\n") || !strcmp(line, "up\n")) {
            zwlr_virtual_pointer_v1_button(pointer, now_ns()/1000000, BTN_LEFT,
                line[0] == 'd' ? WL_POINTER_BUTTON_STATE_PRESSED : WL_POINTER_BUTTON_STATE_RELEASED);
            reply = "button";
        } else if (sscanf(line, "wheel %d", &wheel) == 1 && wheel >= -32 && wheel <= 32) {
            zwlr_virtual_pointer_v1_axis_source(pointer, WL_POINTER_AXIS_SOURCE_WHEEL);
            zwlr_virtual_pointer_v1_axis_discrete(pointer, now_ns()/1000000, WL_POINTER_AXIS_VERTICAL_SCROLL,
                wl_fixed_from_int(15 * wheel), wheel);
            reply = "scrolled";
        } else {
            if (sscanf(line, "%d %d", &x, &y) != 2) fail("expected x y, down or up");
            if (x < 0 || x >= output_width || y < 0 || y >= output_height) fail("pointer outside output");
            zwlr_virtual_pointer_v1_motion_absolute(pointer, now_ns()/1000000, x, y, output_width, output_height);
        }
        zwlr_virtual_pointer_v1_frame(pointer);
        if (wl_display_roundtrip(display) < 0) fail("headless pointer motion");
        puts(reply);
        fflush(stdout);
    }
    zwlr_virtual_pointer_v1_destroy(pointer);
    wl_display_flush(display);
}

#include "bench-text-visual.h"
#include "bench-motion-sweep.h"

int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1], "--keyboard-seat")) {
        connect_headless(1);
        if (!keyboard_manager) fail("missing virtual keyboard");
        attach_keyboard();
        while (wl_display_dispatch(display) >= 0) {}
        return 0;
    }
    if ((argc == 8 || argc == 10) && !strcmp(argv[1], "--motion-sweep")) {
        motion_sweep(argv+2, -1);
        return 0;
    }
    if (argc == 9 && !strcmp(argv[1], "--captured-motion-sweep")) {
        motion_sweep(argv+3, argument(argv[2], 0, 8192));
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "--held-present-input")) {
        int duration_ms = argument(argv[2],50,3000);
        omit_capture = 1;
        connect_headless(1);
        if (!keyboard_manager) fail("missing virtual keyboard");
        attach_keyboard();
        uint64_t start = now_ns();
        zwp_virtual_keyboard_v1_key(keyboard,start/1000000,KEY_W,WL_KEYBOARD_KEY_STATE_PRESSED);
        if (wl_display_flush(display)<0) fail("flushing held key");
        usleep(duration_ms*1000);
        uint64_t end = now_ns();
        zwp_virtual_keyboard_v1_key(keyboard,end/1000000,KEY_W,WL_KEYBOARD_KEY_STATE_RELEASED);
        if (wl_display_roundtrip(display)<0) fail("releasing held key");
        printf("[%" PRIu64 ",%" PRIu64 "]\n",start,end);
        return 0;
    }
    if ((argc == 3 || argc == 6) && !strcmp(argv[1], "--edit-present-inputs")) {
        edit_present_inputs(argument(argv[2],1,10000),argc == 6 ? argv+3 : NULL);
        return 0;
    }
    if (argc == 7 && !strcmp(argv[1], "--hold-text")) {
        held_text(argv+2);
        return 0;
    }
    if (argc == 6 && !strcmp(argv[1], "--selection-motion")) {
        selection_motion(argv+2);
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--pointer-session")) {
        pointer_session();
        return 0;
    }
    if (argc == 7 && (!strcmp(argv[1], "--thumb") || !strcmp(argv[1], "--thumb-present") || !strcmp(argv[1], "--thumb-fine"))) {
        fine_drag = !strcmp(argv[1], "--thumb-fine");
        omit_capture = fine_drag || !strcmp(argv[1], "--thumb-present");
        thumb_benchmark(argv+2);
        return 0;
    }
    if ((argc == 7 && !strcmp(argv[1], "--scrub")) || (argc == 6 && !strcmp(argv[1], "--drag"))) {
        pointer_event(argv[1], argv[2], argv[3], argv+4);
        return 0;
    }
    if (argc == 4 && (!strcmp(argv[1], "--click") || !strcmp(argv[1], "--right-click") ||
                      !strcmp(argv[1], "--wheel-up") || !strcmp(argv[1], "--wheel-down") ||
                      !strcmp(argv[1], "--wheel-left") || !strcmp(argv[1], "--wheel-right"))) {
        pointer_event(argv[1], argv[2], argv[3], NULL);
        return 0;
    }
    enum workload work = TEXT;
    if (argc > 1 && !strcmp(argv[argc - 1], "--toggle")) work = TOGGLE;
    if (argc > 1 && !strcmp(argv[argc - 1], "--page")) work = PAGE;
    if (argc > 1 && !strcmp(argv[argc - 1], "--page-forward")) work = FORWARD;
    int paced = argc > 1 && !strcmp(argv[argc - 1], "--page-paced-240");
    if (paced || (argc > 1 && !strcmp(argv[argc - 1], "--page-present-only"))) {
        work = FORWARD;
        follow_presentations();
    }
    if (work != TEXT) --argc;
    if (argc<5 || argc>7) {
        fprintf(stderr, "Usage: %s X Y WIDTH HEIGHT [COUNT] [WARMUPS] [--toggle|--page|--page-forward]\n"
                        "       %s --click|--wheel-up|--wheel-down|--wheel-left|--wheel-right X Y\n", argv[0], argv[0]);
        return 2;
    }
    left=argument(argv[1], 0, 65535); top=argument(argv[2], 0, 65535);
    width=argument(argv[3], 5, 512); height=argument(argv[4], 1, 512);
    int n=argc>=6 ? argument(argv[5],1,100000) : 100;
    int warmups=argc>=7 ? argument(argv[6],0,10000) : 10;
    if (work == FORWARD && height < 125) fail("forward crop must cover at least three 48px rows");
    const char *trace_path = getenv("PETAFAB_PROBE_TRACE");
    if (trace_path && !(trace = fopen(trace_path, "a"))) fail("opening probe trace");
    connect_headless(1);
    if (!keyboard_manager || (!feedback && (!shm || !capture_manager)))
        fail("virtual keyboard, shared memory or screencopy unavailable");
    attach_keyboard();
    if (paced) {
        paced_pages(n, warmups);
        if (fclose(trace)) fail("writing paced input");
        fclose(feedback);
        close(feedback_watch);
        return 0;
    }
    if (!feedback) {
        capture(now_ns()+2000000000);
        memcpy(baseline, pixels, (size_t)height*stride);
    }
    double *insert=calloc((size_t)n, sizeof(*insert)), *erase=calloc((size_t)n, sizeof(*erase));
    if (!insert || !erase) fail("allocating samples");
    for (int i=-warmups; i<n; ++i) {
        double a=sample(1,work,i);
        if (i>=0) insert[i]=a;
        if (work == FORWARD) {
            if (!feedback) memcpy(baseline, pixels, (size_t)height*stride);
        } else {
            double b=sample(0,work,i);
            if (i>=0) erase[i]=b;
        }
    }
    printf("{\"endpoint\":\"%s\",", feedback ? "virtual-key submission to application surface presentation" :
           "virtual-key submission to first matching headless screencopy ready");
    printf(work == FORWARD ? "\"steps\":%d,\"warmup_steps\":%d," : "\"pairs\":%d,\"warmup_pairs\":%d,", n,warmups);
    if (feedback) printf("\"captureRequests\":%u,\"screencopyBound\":%s,",
                         capture_requests, capture_manager ? "true" : "false");
    else printf("\"region\":[%d,%d,%d,%d],",left,top,width,height);
    if (work == FORWARD) {
        report("forward",insert,n);
    } else {
        report(work == PAGE ? "down" : work == TOGGLE ? "check" : "insert",insert,n); printf(",");
        report(work == PAGE ? "up" : work == TOGGLE ? "uncheck" : "backspace",erase,n);
    }
    puts("}");
    free(insert); free(erase); free(baseline);
    if (trace && fclose(trace)) fail("writing probe trace");
    if (feedback) { fclose(feedback); close(feedback_watch); }
    return 0;
}
