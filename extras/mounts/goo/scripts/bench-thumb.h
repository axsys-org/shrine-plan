// Matched held-drag benchmark. The input thread runs independently of display readback.
// Capture a thin strip above the track, calibrate each thumb position, and retain all
// frames and injection times so skipped positions are visible in the replay report.
#include <pthread.h>
enum { thumb_positions = 11 };
static struct zwlr_virtual_pointer_v1 *drag_pointer;
static int drag_y, xs[thumb_positions], direction;
static uint64_t epoch, interval_ns, sent[thumb_positions-1];

static void motion_at(int x) {
    zwlr_virtual_pointer_v1_motion_absolute(drag_pointer, now_ns()/1000000, x, drag_y, output_width, output_height);
    zwlr_virtual_pointer_v1_frame(drag_pointer);
    if (wl_display_flush(display) < 0) fail("flushing pointer");
}

static void *inject_sweep(void *unused) {
    for (int n=0; n<thumb_positions-1; ++n) {
        uint64_t due = epoch+n*interval_ns;
        struct timespec when = {.tv_sec=due/1000000000, .tv_nsec=due%1000000000};
        int err;
        do { err=clock_nanosleep(CLOCK_MONOTONIC,TIMER_ABSTIME,&when,NULL); } while (err==EINTR);
        if (err) fail("scheduling pointer");
        sent[n]=now_ns();
        motion_at(xs[direction>0 ? n+1 : thumb_positions-2-n]);
    }
    return NULL;
}

static unsigned strip_distance(const uint8_t *a, const uint8_t *b) {
    unsigned total=0;
    for (int y=0; y<height; ++y)
        for (int x=0; x<width*4; ++x)
            if (x%4 != 3) total += abs(a[y*stride+x]-b[y*stride+x]);
    return total;
}

static void thumb_benchmark(char **args) {
    left=argument(args[0],0,32767);
    drag_y=argument(args[1],7,32767);
    width=argument(args[2],120,2048);
    int sweeps=argument(args[3],1,1000), hz=argument(args[4],1,2000);
    interval_ns=1000000000ULL/hz;
    height=3; top=drag_y-6;
    connect_headless(1);
    if (!pointer_manager || (!omit_capture && !capture_manager)) fail("missing pointer or screencopy");
    drag_pointer=zwlr_virtual_pointer_manager_v1_create_virtual_pointer_with_output(pointer_manager,seat,output);
    if (wl_display_roundtrip(display)<0) fail("attaching pointer");
    usleep(160000);
    motion_at(left+4);
    usleep(80000);
    zwlr_virtual_pointer_v1_button(drag_pointer,now_ns()/1000000,BTN_LEFT,WL_POINTER_BUTTON_STATE_PRESSED);
    zwlr_virtual_pointer_v1_frame(drag_pointer);
    wl_display_flush(display);
    usleep(80000);
    // GPUI crosses its drag threshold on the first motion. Do this before
    // calibration, then approach every measured position with the button held.
    motion_at(left+width/2); usleep(160000);
    motion_at(left+width/3); usleep(160000);
    uint8_t *samples[thumb_positions];
    for (int i=0; i<thumb_positions; ++i) {
        xs[i]=left+width*(i+1)/12;
        uint64_t start=now_ns();
        motion_at(xs[i]); usleep(250000);
        if (omit_capture) {
            printf("calibrate,%d,%"PRIu64",%"PRIu64"\n",i,start,now_ns());
            continue;
        }
        capture(now_ns()+2000000000);
        samples[i]=malloc(stride*height);
        memcpy(samples[i],pixels,stride*height);
        for (int j=0; j<i; ++j)
            if (strip_distance(samples[i],samples[j])<700) {
                fprintf(stderr,"positions %d and %d indistinguishable at strip %d,%d\n",i,j,left,top);
                fail("thumb calibration");
            }
    }
    for (int trial=0; trial<sweeps; ++trial) {
        direction=(trial%2) ? 1 : -1;
        epoch=now_ns()+16000000+((trial*971)%4100)*1000;
        if (fine_drag) {
            int from=direction>0 ? xs[0] : xs[thumb_positions-1];
            int to=direction>0 ? xs[thumb_positions-1] : xs[0];
            for (int x=from+direction;x!=to+direction;x+=direction) {
                uint64_t due=epoch+(abs(x-from)-1)*interval_ns;
                struct timespec when={due/1000000000,due%1000000000};
                int err;
                do {err=clock_nanosleep(CLOCK_MONOTONIC,TIMER_ABSTIME,&when,NULL);} while (err==EINTR);
                if (err) fail("pacing fine pointer motion");
                uint64_t start=now_ns();
                motion_at(x);
                printf("fine,%d,%"PRIu64",%d\n",trial,start,x-left);
            }
            usleep(50000);
            continue;
        }
        if (omit_capture) {
            inject_sweep(NULL);
            usleep(50000);
        } else {
        pthread_t injector;
        if (pthread_create(&injector,NULL,inject_sweep,NULL)) fail("starting motion thread");
        do {
            capture(now_ns()+2000000000);
            unsigned best=UINT_MAX; int id=-1;
            for (int i=0; i<thumb_positions; ++i) {
                unsigned diff=strip_distance(samples[i],pixels);
                if (diff<best) {best=diff; id=i;}
            }
            if (capture_ns>ready_ns || ready_ns-capture_ns>1000000000) fail("incompatible compositor timestamp");
            printf("frame,%d,%"PRIu64",%"PRIu64",%d,%u\n",trial,capture_ns,ready_ns,id,best);
        } while (now_ns()<epoch+interval_ns*(thumb_positions-2)+40000000);
        pthread_join(injector,NULL);
        }
        for (int n=0; n<thumb_positions-1; ++n)
            printf("motion,%d,%"PRIu64",%d\n",trial,sent[n],direction>0?n+1:thumb_positions-2-n);
    }
    zwlr_virtual_pointer_v1_button(drag_pointer,now_ns()/1000000,BTN_LEFT,WL_POINTER_BUTTON_STATE_RELEASED);
    zwlr_virtual_pointer_v1_frame(drag_pointer);
    wl_display_roundtrip(display);
    for (int i=0; i<thumb_positions; ++i) if (!omit_capture) free(samples[i]);
}
