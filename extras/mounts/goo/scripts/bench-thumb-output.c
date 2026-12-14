// Private headless output only. Identify actual presented buffers by commit sequence.
// Read a three-pixel-high strip above the track after recording the presentation time.
#define _GNU_SOURCE
#define WLR_USE_UNSTABLE
#include <dlfcn.h>
#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <wlr/render/gles2.h>
#include <wlr/render/egl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <wayland-server-core.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_output.h>

static FILE *logfile;
static struct { uint32_t seq; struct wlr_buffer *buffer; } slots[16];

static uint64_t ns(struct timespec t) { return (uint64_t)t.tv_sec*1000000000+t.tv_nsec; }

// Use the compositor's cached output FBO and defer mapping until the GPU fence
// signals. A synchronous wlr_texture_read_pixels calls glFinish on every frame.
struct pending_strip { GLuint pbo; GLsync fence; uint32_t seq; int bytes; uint64_t when, cost; };
static struct pending_strip ring[32];
static struct wlr_egl *renderer_egl;
static struct wl_event_source *timer;

static int collect(void *unused) {
    (void)unused;
    if (!renderer_egl) return 0;
    EGLDisplay d=wlr_egl_get_display(renderer_egl);
    EGLContext before=eglGetCurrentContext();
    EGLSurface draw=eglGetCurrentSurface(EGL_DRAW), read=eglGetCurrentSurface(EGL_READ);
    if (!eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,wlr_egl_get_context(renderer_egl))) abort();
    GLint bound; glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&bound);
    bool pending=false;
    for (unsigned i=0;i<32;i++) {
        struct pending_strip *slot=&ring[i];
        if (!slot->fence) continue;
        GLenum result=glClientWaitSync(slot->fence,0,0);
        if (result==GL_TIMEOUT_EXPIRED) { pending=true; continue; }
        if (result==GL_WAIT_FAILED) abort();
        glBindBuffer(GL_PIXEL_PACK_BUFFER,slot->pbo);
        const uint8_t *pixels=glMapBufferRange(GL_PIXEL_PACK_BUFFER,0,slot->bytes,GL_MAP_READ_BIT);
        if (!pixels) abort();
        unsigned energy=0; uint64_t weighted=0;
        int width=slot->bytes/(4*3);
        for (int y=0;y<3;y++) {
            // The focus outline can cross both edges. The track is below this strip.
            // Take the median of five interior samples; at most one intersects the thumb.
            int bg[3];
            for (int c=0;c<3;c++) {
                int v[5];
                for (int n=0;n<5;n++) {
                    int k=n;
                    int sample=pixels[(y*width+width*(n+1)/6)*4+c];
                    while (k>0 && v[k-1]>sample) {v[k]=v[k-1]; k--;}
                    v[k]=sample;
                }
                bg[c]=v[2];
            }
            for (int x=3;x<width-3;x++) {
                int off=(y*width+x)*4;
                unsigned contrast=0;
                for (int c=0;c<3;c++) contrast+=abs((int)pixels[off+c]-bg[c]);
                if (contrast>24) {energy+=contrast; weighted+=(uint64_t)x*contrast;}
            }
        }
        int center=energy ? (int)(weighted*100/energy) : -10000;
        glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
        glDeleteSync(slot->fence);
        slot->fence=NULL;
        fprintf(logfile,"%"PRIu64",%u,%d,%"PRIu64"\n",slot->when,slot->seq,center,slot->cost);
    }
    fflush(logfile);
    glBindBuffer(GL_PIXEL_PACK_BUFFER,bound);
    eglMakeCurrent(d,draw,read,before);
    if (pending) wl_event_source_timer_update(timer,1);
    return 0;
}

void wl_display_run(struct wl_display *display) {
    void (*run)(struct wl_display *)=dlsym(RTLD_NEXT,"wl_display_run");
    timer=wl_event_loop_add_timer(wl_display_get_event_loop(display),collect,NULL);
    run(display);
}

static void present(struct wl_listener *listener, void *data) {
    (void)listener;
    struct wlr_output_event_present *ev=data;
    unsigned i=ev->commit_seq%16;
    if (slots[i].seq!=ev->commit_seq || !slots[i].buffer) return;
    struct wlr_buffer *b=slots[i].buffer;
    slots[i].buffer=NULL;
    int x,y,w;
    FILE *region=fopen(getenv("PETAFAB_THUMB_REGION"),"r");
    if (region && fscanf(region,"%d%d%d",&x,&y,&w)==3 && ev->presented &&
        x>=0 && y>=0 && w>0 && w<=2048 && x+w<=b->width && y+3<=b->height) {
        struct timespec start,end;
        clock_gettime(CLOCK_MONOTONIC,&start);
        renderer_egl=wlr_gles2_renderer_get_egl(ev->output->renderer);
        EGLDisplay d=wlr_egl_get_display(renderer_egl);
        EGLContext before=eglGetCurrentContext();
        EGLSurface draw=eglGetCurrentSurface(EGL_DRAW),read=eglGetCurrentSurface(EGL_READ);
        GLuint fbo=wlr_gles2_renderer_get_buffer_fbo(ev->output->renderer,b);
        if (!fbo || !eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,wlr_egl_get_context(renderer_egl))) abort();
        GLint prev_fbo,prev_pbo;
        glGetIntegerv(GL_FRAMEBUFFER_BINDING,&prev_fbo);
        glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING,&prev_pbo);
        struct pending_strip *slot=&ring[ev->commit_seq%32];
        if (slot->fence) abort();
        if (!slot->pbo) glGenBuffers(1,&slot->pbo);
        slot->seq=ev->commit_seq; slot->when=ns(ev->when); slot->bytes=w*3*4;
        glBindBuffer(GL_PIXEL_PACK_BUFFER,slot->pbo);
        glBufferData(GL_PIXEL_PACK_BUFFER,slot->bytes,NULL,GL_STREAM_READ);
        glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        glReadPixels(x,y,w,3,GL_RGBA,GL_UNSIGNED_BYTE,NULL);
        slot->fence=glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE,0);
        if (!slot->fence || glGetError()!=GL_NO_ERROR) abort();
        glFlush();
        glBindFramebuffer(GL_FRAMEBUFFER,prev_fbo);
        glBindBuffer(GL_PIXEL_PACK_BUFFER,prev_pbo);
        eglMakeCurrent(d,draw,read,before);
        clock_gettime(CLOCK_MONOTONIC,&end);
        slot->cost=ns(end)-ns(start);
        wl_event_source_timer_update(timer,1);
    }
    if (region) fclose(region);
    wlr_buffer_unlock(b);
}
static struct wl_listener presented={.notify=present};
static void unobserve(struct wl_listener *listener, void *data) {
    (void)data;
    wl_list_remove(&presented.link);
    wl_list_remove(&listener->link);
    for (int i=0;i<16;i++) if (slots[i].buffer) {wlr_buffer_unlock(slots[i].buffer); slots[i].buffer=NULL;}
}
static struct wl_listener done={.notify=unobserve};

bool wlr_output_commit_state(struct wlr_output *out,const struct wlr_output_state *state) {
    static bool (*commit)(struct wlr_output *,const struct wlr_output_state *);
    if (!commit) commit=dlsym(RTLD_NEXT,"wlr_output_commit_state");
    if (!logfile && getenv("PETAFAB_THUMB_REGION")) {
        logfile=fopen(getenv("PETAFAB_COMPOSITOR_TRACE"),"w");
        if (!logfile) abort();
        wl_signal_add(&out->events.present,&presented);
        wl_signal_add(&out->events.destroy,&done);
    }
    uint32_t seq=out->commit_seq+1;
    unsigned i=seq%16;
    if (logfile && state->buffer) {
        if (slots[i].buffer) abort();
        slots[i].seq=seq;
        slots[i].buffer=wlr_buffer_lock(state->buffer);
    }
    bool ok=commit(out,state);
    if (!ok && slots[i].buffer) {wlr_buffer_unlock(slots[i].buffer); slots[i].buffer=NULL;}
    return ok;
}
