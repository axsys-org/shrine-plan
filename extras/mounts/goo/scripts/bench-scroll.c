// Load as PETAFAB_PRESENT_LIBRARY in one isolated native window. The producer
// never waits for drawing. Correlate actual offsets with feedback, not frame count.
#define petafab_trace_present record_feedback
#include "bench-presentation-trace.c"
#undef petafab_trace_present
#include <SDL3/SDL.h>
#include <errno.h>

static SDL_WindowID window;
static int pump(void *unused) {
    const char *path = getenv("SCROLL_CLOCK");
    int count = atoi(getenv("SCROLL_COUNT"));
    float step = strtof(getenv("SCROLL_STEP"), NULL);
    // Reverse after N events for a bounded sweep of a short document.
    int leg = getenv("SCROLL_LEG") ? atoi(getenv("SCROLL_LEG")) : 0;
    FILE *file = fopen(path, "w");
    if (!file) abort();
    uint64_t start = now_ns() + 1500000000;
    for (int i = 0; i < count; ++i) {
        uint64_t due = start + (uint64_t)i * 1000000000 / 240;
        struct timespec ts = {due / 1000000000, due % 1000000000};
        int rc;
        do rc = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL); while (rc == EINTR);
        if (rc) abort();
        SDL_Event e = {0};
        e.type = SDL_EVENT_MOUSE_WHEEL;
        e.wheel.windowID = window;
        e.wheel.mouse_x = 610;
        e.wheel.mouse_y = 420;
        e.wheel.y = (leg > 0 && (i / leg) % 2 ? step : -step) / 32.f;
        uint64_t sent = now_ns();
        if (!SDL_PushEvent(&e)) abort();
        fprintf(file, "%d,%" PRIu64 ",%" PRIu64 "\n", i+1, sent, due);
    }
    fclose(file);
    return 0;
}

void petafab_trace_present(struct wl_display *d, struct wl_surface *s, uint64_t seq) {
    record_feedback(d, s, seq);
    if (!seq || window || !getenv("SCROLL_COUNT") || !getenv("SCROLL_CLOCK") || !getenv("SCROLL_STEP")) return;
    int n = 0;
    SDL_Window **windows = SDL_GetWindows(&n);
    if (n != 1) abort();
    window = SDL_GetWindowID(windows[0]);
    SDL_free(windows);
    SDL_Thread *thread = SDL_CreateThread(pump, "wheel", NULL);
    if (!thread) abort();
    SDL_DetachThread(thread);
}
