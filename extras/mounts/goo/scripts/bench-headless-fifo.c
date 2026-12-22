// wp_fifo_v1 for the isolated single-output Sway benchmark on wlroots 0.20.
// Load only in the private compositor with its strict periodic headless clock.
#define _GNU_SOURCE
#define WLR_USE_UNSTABLE
#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <wayland-server-core.h>
#include <wlr/backend/headless.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/interfaces/wlr_output.h>
#include "fifo-v1-server.h"

struct fifo_commit {
    struct wl_list link;
    uint32_t seq;
    bool set, locked;
};

struct fifo_surface {
    struct wl_list link, commits;
    struct wlr_surface *surface;
    struct wl_resource *resource;
    struct wl_listener receive, apply, destroy;
    bool pending_set, pending_wait, armed;
    uint64_t armed_tick;
};

static struct wl_list surfaces;
static struct wlr_output *output;
static uint64_t tick;

static void output_gone(struct wl_listener *listener, void *data) {
    (void)data;
    wl_list_remove(&listener->link);
    output = NULL;
}

static struct wl_listener output_destroy = { .notify = output_gone };

static bool synchronized_subsurface(struct wlr_surface *surface) {
    while (surface) {
        struct wlr_subsurface *sub = wlr_subsurface_try_from_wlr_surface(surface);
        if (!sub) break;
        if (sub->synchronized) return true;
        surface = sub->parent;
    }
    return false;
}

static void receive(struct wl_listener *listener, void *data) {
    (void)data;
    struct fifo_surface *f = wl_container_of(listener, f, receive);
    if (!f->pending_set && !f->pending_wait) return;
    struct fifo_commit *c = calloc(1, sizeof(*c));
    if (!c) {
        wl_client_post_no_memory(wl_resource_get_client(f->surface->resource));
        return;
    }
    bool prior_set = f->armed;
    struct fifo_commit *prior;
    wl_list_for_each(prior, &f->commits, link) prior_set |= prior->set;
    c->seq = f->surface->pending.seq;
    c->set = f->pending_set;
    c->locked = f->pending_wait && prior_set && !synchronized_subsurface(f->surface);
    f->pending_set = f->pending_wait = false;
    wl_list_insert(f->commits.prev, &c->link);
    if (c->locked) wlr_surface_lock_pending(f->surface);
}

static void applied(struct wl_listener *listener, void *data) {
    (void)data;
    struct fifo_surface *f = wl_container_of(listener, f, apply);
    if (wl_list_empty(&f->commits)) return;
    struct fifo_commit *c = wl_container_of(f->commits.next, c, link);
    if (c->seq != f->surface->current.seq) return;
    if (c->set) {
        f->armed = true;
        f->armed_tick = tick;
        if (output) wlr_output_schedule_frame(output);
    }
    wl_list_remove(&c->link);
    free(c);
}

static void after_latch(struct fifo_surface *f) {
    if (f->armed && f->armed_tick != tick) f->armed = false;
    // An unlock can apply several cached commits synchronously. Restart at
    // the front after every unlock and honor any newly applied barrier.
    while (!f->armed) {
        struct fifo_commit *c;
        bool unlocked = false;
        wl_list_for_each(c, &f->commits, link) {
            if (c->locked) {
                c->locked = false;
                wlr_surface_unlock_cached(f->surface, c->seq);
                unlocked = true;
                break;
            }
            if (c->set) return;
        }
        if (!unlocked) return;
    }
}

void wlr_output_send_frame(struct wlr_output *current) {
    static void (*send_frame)(struct wlr_output *);
    if (!send_frame) send_frame = dlsym(RTLD_NEXT, "wlr_output_send_frame");
    if (!current->enabled) { send_frame(current); return; }
    if (!output) {
        if (!wlr_output_is_headless(current)) abort();
        output = current;
        wl_signal_add(&current->events.destroy, &output_destroy);
    } else if (output != current) {
        abort(); // This benchmark has a single latch clock.
    }
    ++tick;
    send_frame(current); // Sway latches the current visible state at this tick.
    struct fifo_surface *f;
    wl_list_for_each(f, &surfaces, link) after_latch(f);
}

static void surface_gone(struct wl_listener *listener, void *data) {
    (void)data;
    struct fifo_surface *f = wl_container_of(listener, f, destroy);
    if (f->resource) wl_resource_set_user_data(f->resource, NULL);
    struct fifo_commit *c, *tmp;
    wl_list_for_each_safe(c, tmp, &f->commits, link) {
        wl_list_remove(&c->link);
        free(c);
    }
    wl_list_remove(&f->receive.link);
    wl_list_remove(&f->apply.link);
    wl_list_remove(&f->destroy.link);
    wl_list_remove(&f->link);
    free(f);
}

static void resource_gone(struct wl_resource *r) {
    struct fifo_surface *f = wl_resource_get_user_data(r);
    if (f) f->resource = NULL; // Existing surface state survives object destruction.
}

static void destroy_request(struct wl_client *client, struct wl_resource *r) {
    (void)client;
    wl_resource_destroy(r);
}

static struct fifo_surface *live_surface(struct wl_resource *r) {
    struct fifo_surface *f = wl_resource_get_user_data(r);
    if (!f) wl_resource_post_error(r, WP_FIFO_V1_ERROR_SURFACE_DESTROYED, "surface destroyed");
    return f;
}

static void set_barrier(struct wl_client *client, struct wl_resource *r) {
    (void)client;
    struct fifo_surface *f = live_surface(r);
    if (f) f->pending_set = true;
}

static void wait_barrier(struct wl_client *client, struct wl_resource *r) {
    (void)client;
    struct fifo_surface *f = live_surface(r);
    if (f) f->pending_wait = true;
}

static const struct wp_fifo_v1_interface fifo_impl = {
    .set_barrier = set_barrier, .wait_barrier = wait_barrier, .destroy = destroy_request,
};

static void get_fifo(struct wl_client *client, struct wl_resource *manager, uint32_t id, struct wl_resource *target) {
    struct wlr_surface *surface = wlr_surface_from_resource(target);
    struct fifo_surface *f = NULL, *it;
    wl_list_for_each(it, &surfaces, link) {
        if (it->surface == surface) { f = it; break; }
    }
    if (f && f->resource) {
        wl_resource_post_error(manager, WP_FIFO_MANAGER_V1_ERROR_ALREADY_EXISTS, "surface already has a fifo");
        return;
    }
    struct wl_resource *r = wl_resource_create(client, &wp_fifo_v1_interface, 1, id);
    if (!r) { wl_client_post_no_memory(client); return; }
    if (!f) {
        f = calloc(1, sizeof(*f));
        if (!f) { wl_client_post_no_memory(client); return; }
        f->surface = surface;
        wl_list_init(&f->commits);
        wl_list_insert(&surfaces, &f->link);
        f->receive.notify = receive;
        f->apply.notify = applied;
        f->destroy.notify = surface_gone;
        wl_signal_add(&surface->events.client_commit, &f->receive);
        wl_signal_add(&surface->events.commit, &f->apply);
        wl_signal_add(&surface->events.destroy, &f->destroy);
    }
    f->resource = r;
    wl_resource_set_implementation(r, &fifo_impl, f, resource_gone);
}

static const struct wp_fifo_manager_v1_interface manager_impl = { .destroy = destroy_request, .get_fifo = get_fifo };

static void bind_manager(struct wl_client *client, void *data, uint32_t version, uint32_t id) {
    (void)data;
    struct wl_resource *manager = wl_resource_create(client, &wp_fifo_manager_v1_interface, version, id);
    if (!manager) { wl_client_post_no_memory(client); return; }
    wl_resource_set_implementation(manager, &manager_impl, NULL, NULL);
}

struct wlr_compositor *wlr_compositor_create(struct wl_display *display, uint32_t version, struct wlr_renderer *renderer) {
    struct wlr_compositor *(*create)(struct wl_display *, uint32_t, struct wlr_renderer *);
    create = dlsym(RTLD_NEXT, "wlr_compositor_create");
    wl_list_init(&surfaces);
    struct wlr_compositor *compositor = create(display, version, renderer);
    if (compositor && !wl_global_create(display, &wp_fifo_manager_v1_interface, 1, NULL, bind_manager))
        abort();
    return compositor;
}
