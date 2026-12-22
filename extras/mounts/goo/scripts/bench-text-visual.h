// Timings observe the compositor output in the selected text region, including capture overhead.
static void held_text(char **args) {
    left = argument(args[0], 0, 32767);
    top = argument(args[1], 0, 32767);
    width = argument(args[2], 16, 512);
    height = argument(args[3], 2, 512);
    int hold_ms = argument(args[4], 50, 3000);
    connect_headless(1);
    if (!keyboard_manager || !capture_manager) fail("need keyboard and screencopy");
    attach_keyboard();
    capture(now_ns()+2000000000);
    memcpy(baseline, pixels, (size_t)height*stride);
    uint64_t start = now_ns();
    zwp_virtual_keyboard_v1_key(keyboard, start/1000000, KEY_W, WL_KEYBOARD_KEY_STATE_PRESSED);
    if (wl_display_flush(display)<0) fail("flushing held key");
    printf("{\"pressNs\":%" PRIu64 ",\"changesMs\":[", start);
    int changes = 0;
    while (now_ns()-start < (uint64_t)hold_ms*1000000) {
        capture(now_ns()+2000000000);
        if (changed_columns() < 5) continue; // Exclude a blinking insertion caret.
        printf("%s%.3f", changes++ ? "," : "", (ready_ns-start)/1000000.);
        memcpy(baseline, pixels, (size_t)height*stride);
    }
    zwp_virtual_keyboard_v1_key(keyboard, now_ns()/1000000, KEY_W, WL_KEYBOARD_KEY_STATE_RELEASED);
    if (wl_display_roundtrip(display)<0) fail("releasing held key");
    puts("]}");
}

static void selection_motion(char **args) {
    left = argument(args[0], 0, 32767);
    drag_y = argument(args[1], 3, 32767);
    const int extent = argument(args[2], 36, 512);
    const int trials = argument(args[3], 1, 1000);
    int anchor = left;
    left += 15;
    width = extent-24;
    top = drag_y-3;
    height = 6;
    connect_headless(1);
    if (!pointer_manager || !capture_manager) fail("need pointer and screencopy");
    drag_pointer = zwlr_virtual_pointer_manager_v1_create_virtual_pointer_with_output(pointer_manager,seat,output);
    if (wl_display_roundtrip(display)<0) fail("attaching selection pointer");
    motion_at(anchor);
    usleep(75000);
    zwlr_virtual_pointer_v1_button(drag_pointer,now_ns()/1000000,BTN_LEFT,WL_POINTER_BUTTON_STATE_PRESSED);
    zwlr_virtual_pointer_v1_frame(drag_pointer);
    motion_at(anchor+8);
    usleep(90000);
    capture(now_ns()+2000000000);
    memcpy(baseline,pixels,(size_t)height*stride);
    printf("{\"extendMs\":[");
    double *shrink = calloc(trials,sizeof(*shrink));
    if (!shrink) fail("selection samples");
    for (int n=0;n<trials;++n) {
        for (int extend=1;extend>=0;--extend) {
            phase=1664525*phase+1013904223;
            usleep(phase%16667);
            uint64_t start=now_ns();
            motion_at(anchor+(extend?extent:8));
            for (;;) {
                capture(start+2000000000);
                int different=0;
                for (int y=0;y<height;++y) for (int x=0;x<width;++x) {
                    size_t at=(size_t)y*stride+x*4;
                    int delta=0;
                    for (int c=0;c<3;++c) delta+=abs((int)pixels[at+c]-baseline[at+c]);
                    different+=delta>30;
                }
                if ((different>width*height/5)==extend) break;
            }
            double ms=(ready_ns-start)/1000000.;
            if (extend) printf("%s%.3f",n?",":"",ms);
            else shrink[n]=ms;
        }
    }
    zwlr_virtual_pointer_v1_button(drag_pointer,now_ns()/1000000,BTN_LEFT,WL_POINTER_BUTTON_STATE_RELEASED);
    zwlr_virtual_pointer_v1_frame(drag_pointer);
    if (wl_display_roundtrip(display)<0) fail("releasing selection");
    printf("],\"shrinkMs\":[");
    for (int n=0;n<trials;++n) printf("%s%.3f",n?",":"",shrink[n]);
    puts("]}");
    free(shrink);
}

// Replay with no screencopy binding. The runner joins each timestamp to a matching
// application event and wp_presentation feedback, before the next offered input.
static void edit_present_inputs(int count, char **selection) {
    omit_capture=1;
    connect_headless(1);
    int anchor=0,extent=0;
    if (selection) {
        anchor=argument(selection[0],0,32767);
        drag_y=argument(selection[1],1,32767);
        extent=argument(selection[2],36,512);
        if (!pointer_manager) fail("missing virtual pointer");
        drag_pointer=zwlr_virtual_pointer_manager_v1_create_virtual_pointer_with_output(pointer_manager,seat,output);
        motion_at(anchor);
        usleep(80000);
        zwlr_virtual_pointer_v1_button(drag_pointer,now_ns()/1000000,BTN_LEFT,WL_POINTER_BUTTON_STATE_PRESSED);
        zwlr_virtual_pointer_v1_frame(drag_pointer);
        motion_at(anchor+8);
    } else {
        if (!keyboard_manager) fail("missing virtual keyboard");
        attach_keyboard();
    }
    usleep(150000);
    printf("[");
    for (int n=0;n<count*2;++n) {
        phase=1664525*phase+1013904223;
        usleep(65000+phase%16667);
        uint64_t start=now_ns();
        if (selection) motion_at(anchor+(n%2?8:extent));
        else {
            uint32_t key=n%2?KEY_BACKSPACE:KEY_W;
            zwp_virtual_keyboard_v1_key(keyboard,start/1000000,key,WL_KEYBOARD_KEY_STATE_PRESSED);
            zwp_virtual_keyboard_v1_key(keyboard,start/1000000,key,WL_KEYBOARD_KEY_STATE_RELEASED);
            if (wl_display_flush(display)<0) fail("flushing key");
        }
        printf("%s%" PRIu64,n?",":"",start);
    }
    if (selection) {
        usleep(100000);
        zwlr_virtual_pointer_v1_button(drag_pointer,now_ns()/1000000,BTN_LEFT,WL_POINTER_BUTTON_STATE_RELEASED);
        zwlr_virtual_pointer_v1_frame(drag_pointer);
    }
    if (wl_display_roundtrip(display)<0) fail("finishing input");
    puts("]");
}
