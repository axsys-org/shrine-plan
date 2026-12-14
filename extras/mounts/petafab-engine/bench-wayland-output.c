// Instrument only a private single-output Pixman Sway. Read one pixel from
// the committed output when wlroots reports presentation, never a screenshot.
#define _GNU_SOURCE
#define WLR_USE_UNSTABLE
#include <dlfcn.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wayland-server-core.h>
#include <wlr/render/pixman.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_output.h>

static FILE *output, *protocol;
static struct { uint32_t seq; struct wlr_buffer *buffer; } slots[16];

static uint64_t ns(struct timespec t) {
    return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;
}

static uint64_t now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return ns(t);
}

static void present(struct wl_listener *listener, void *data) {
    (void)listener;
    struct wlr_output_event_present *ev=data;
    unsigned i=ev->commit_seq%16;
    struct wlr_buffer *b=slots[i].buffer;
    if (!b || slots[i].seq!=ev->commit_seq) return;
    slots[i].buffer=NULL;
    if (ev->presented) {
        uint64_t start=now();
        pixman_image_t *im=wlr_pixman_renderer_get_buffer_image(ev->output->renderer,b);
        if (!im || b->width<=128 || b->height<=128) abort();
        uint32_t v=pixman_image_get_data(im)[128*pixman_image_get_stride(im)/4+128];
        uint8_t r=v>>16,g=v>>8,blue=v;
        int id=(blue==(r^g^0xa5)) ? 256*r+g : -1;
        fprintf(output,"%"PRIu64",%u,%d,%"PRIu64"\n",ns(ev->when),ev->commit_seq,id,now()-start);
        fflush(output);
    }
    wlr_buffer_unlock(b);
}
static struct wl_listener presented={.notify=present};
static void unobserve(struct wl_listener *listener, void *data) {
    (void)data;
    wl_list_remove(&presented.link);
    wl_list_remove(&listener->link);
    for (int i=0;i<16;i++) if (slots[i].buffer) wlr_buffer_unlock(slots[i].buffer);
}
static struct wl_listener done={.notify=unobserve};

bool wlr_output_commit_state(struct wlr_output *out,const struct wlr_output_state *state) {
    static bool (*commit)(struct wlr_output *,const struct wlr_output_state *);
    if (!commit) commit=dlsym(RTLD_NEXT,"wlr_output_commit_state");
    if (!output) {
        output=fopen(getenv("PETAFAB_COMPOSITOR_TRACE"),"w");
        if (!output || !wlr_renderer_is_pixman(out->renderer)) abort();
        wl_signal_add(&out->events.present,&presented);
        wl_signal_add(&out->events.destroy,&done);
    }
    uint32_t seq=out->commit_seq+1;
    unsigned i=seq%16;
    if (state->buffer) {
        if (slots[i].buffer) abort();
        slots[i].seq=seq;
        slots[i].buffer=wlr_buffer_lock(state->buffer);
    }
    bool ok=commit(out,state);
    if (!ok && slots[i].buffer) {wlr_buffer_unlock(slots[i].buffer); slots[i].buffer=NULL;}
    return ok;
}

// Match Wayland feedback objects to the next commit on the requested surface.
// Recording only protocol IDs and monotonic timestamps avoids tracing input.
static void log_protocol(void *data, enum wl_protocol_logger_type type,
                         const struct wl_protocol_logger_message *msg) {
    (void)data;
    const char *iface=wl_resource_get_class(msg->resource),*name=msg->message->name;
    uint32_t id=wl_resource_get_id(msg->resource);
    if (!strcmp(iface,"xdg_toplevel") && !strcmp(name,"configure")) {
        fprintf(protocol,"size %d %d %"PRIu64"\n",msg->arguments[0].i,msg->arguments[1].i,now());
    } else if (!strcmp(iface,"xdg_surface") && (!strcmp(name,"configure") || !strcmp(name,"ack_configure"))) {
        fprintf(protocol,"%s %u %"PRIu64"\n",name,msg->arguments[0].u,now());
    } else if (type==WL_PROTOCOL_LOGGER_REQUEST) {
        if (!strcmp(iface,"wp_presentation") && !strcmp(name,"feedback")) {
            struct wl_resource *surface=(struct wl_resource *)msg->arguments[0].o;
            fprintf(protocol,"request %u %u\n",wl_resource_get_id(surface),msg->arguments[1].n);
        } else if (!strcmp(iface,"wl_surface") && !strcmp(name,"commit")) {
            fprintf(protocol,"commit %u %"PRIu64"\n",id,now());
        }
    } else if (!strcmp(iface,"wp_presentation_feedback") && !strcmp(name,"presented")) {
        uint64_t sec=((uint64_t)msg->arguments[0].u<<32)|msg->arguments[1].u;
        fprintf(protocol,"present %u %"PRIu64" %u\n",id,sec*1000000000+msg->arguments[2].u,msg->arguments[3].u);
        fflush(protocol);
    }
}

void wl_display_run(struct wl_display *display) {
    void (*run)(struct wl_display *)=dlsym(RTLD_NEXT,"wl_display_run");
    protocol=fopen(getenv("PETAFAB_PROTOCOL_TRACE"),"w");
    if (!protocol) abort();
    struct wl_protocol_logger *logger=wl_display_add_protocol_logger(display,log_protocol,NULL);
    run(display);
    wl_protocol_logger_destroy(logger);
    fclose(protocol);
}
