// Calibrate against the fixed 240 Hz headless output using displayed motion
// frames. The timed sweep remains open-loop and does not read any feedback.
static int compare_offsets(const void *first, const void *second) {
  int64_t a = *(const int64_t *)first, b = *(const int64_t *)second;
  return (a > b) - (a < b);
}

static void sleep_until_motion(uint64_t due) {
  struct timespec t = {.tv_sec = due / 1000000000, .tv_nsec = due % 1000000000};
  int err;
  do {
    err = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL);
  } while (err == EINTR);
  if (err) fail("scheduling motion");
}

static uint64_t motion_epoch(int x, int scale_x, int lead_us, const char *path) {
  const int64_t period = 4166667;
  FILE *stream = fopen(path, "r");
  if (!stream) fail("opening motion phase trace");
  uint64_t epoch = now_ns() + period;
  // A sweep at the measured rate warms the same selection preparation and
  // compositor path. A second sweep measures phase at the requested lead.
  for (int pass = 0; pass < 2; pass++) {
    if (fseek(stream, 0, SEEK_END)) fail("seeking motion phase trace");
    int64_t late[48];
    for (int n = 0; n < 48; n++) {
      uint64_t due = epoch + n * period;
      sleep_until_motion(due);
      late[n] = (int64_t)now_ns() - (int64_t)due;
      motion_at(x + scale_x * (n < 24 ? n + 1 : 47 - n));
    }
    // The first few samples include restart/wakeup costs. Fit using steady
    // presentations and measured wake lateness, then restore the original anchor.
    int64_t reference = 0, offsets[64];
    size_t count = 0;
    char line[512];
    while (count < 64 && fgets(line, sizeof(line), stream)) {
      uint64_t seq;
      int64_t present;
      if (sscanf(line, "{\"type\":\"presented\",\"seq\":%" SCNu64
                       ",\"presentNs\":%" SCNd64, &seq, &present) != 2 ||
          present < (int64_t)epoch + 6 * period)
        continue;
      if (!reference) reference = present;
      int64_t diff = present - reference;
      offsets[count++] = diff - ((diff + period/2) / period) * period;
    }
    if (count < 8) fail("insufficient warmup presentations for phase calibration");
    qsort(offsets, count, sizeof(*offsets), compare_offsets);
    qsort(late, 48, sizeof(*late), compare_offsets);
    reference += offsets[count / 2];
    int64_t target = (int64_t)now_ns() + period;
    int64_t lead = lead_us * INT64_C(1000) + late[24];
    int64_t interval = target - reference + lead;
    epoch = reference + (interval / period + 1) * period - lead;
  }
  fclose(stream);
  return epoch;
}

// A fixed-rate stream with no capture, acknowledgement or frame wait between
// inputs.
static void motion_sweep(char **args, int press_y) {
  int x = argument(args[0], 0, 8192), y = argument(args[1], 0, 8192);
  int scale_x = argument(args[2], 0, 12), hz = argument(args[3], 10, 2000);
  int span = argument(args[4], 2, 60), rounds = argument(args[5], 1, 64);
  omit_capture = 1;
  connect_headless(1);
  if (!pointer_manager)
    fail("missing virtual pointer");
  drag_pointer =
      zwlr_virtual_pointer_manager_v1_create_virtual_pointer_with_output(
          pointer_manager, seat, output);
  drag_y = press_y < 0 ? y : press_y;
  motion_at(x);
  usleep(120000);
  if (scale_x) {
    zwlr_virtual_pointer_v1_button(drag_pointer, now_ns() / 1000000, BTN_LEFT,
                                   WL_POINTER_BUTTON_STATE_PRESSED);
    zwlr_virtual_pointer_v1_frame(drag_pointer);
    wl_display_flush(display);
    usleep(120000);
  }
  drag_y = y;
  uint64_t epoch = now_ns() + 20000000;
  if (args[6]) {
    if (!scale_x || !args[7]) fail("phase calibration requires a held drag and a trace");
    epoch = motion_epoch(x, scale_x, argument(args[6], 1, 4166), args[7]);
  }
  // Each stroke reverses immediately. End halfway through a new stroke to test
  // release at a different position from the starting one.
  int count = 2 * rounds * span + span / 2;
  for (int n = 0; n < count; n++) {
    uint64_t due = epoch + (uint64_t)n * 1000000000 / hz;
    sleep_until_motion(due);
    int leg = n / span, pos = leg % 2 ? span - 1 - n % span : n % span + 1;
    uint64_t sent = now_ns();
    if (scale_x) {
      // y tags distinguish identical x on successive strokes.
      drag_y = y + leg;
      motion_at(x + pos * scale_x);
    } else {
      int step = leg % 2 ? -1 : 1;
      zwlr_virtual_pointer_v1_axis_source(drag_pointer,
                                          WL_POINTER_AXIS_SOURCE_WHEEL);
      zwlr_virtual_pointer_v1_axis_discrete(drag_pointer, sent / 1000000,
                                            WL_POINTER_AXIS_VERTICAL_SCROLL,
                                            wl_fixed_from_int(step * 15), step);
      zwlr_virtual_pointer_v1_frame(drag_pointer);
      if (wl_display_flush(display) < 0)
        fail("wheel flush");
    }
    printf("%d %" PRIu64 " %d %d %d\n", n, sent, x + pos * scale_x, y + leg,
           pos);
  }
  uint64_t stop = now_ns();
  if (scale_x) {
    zwlr_virtual_pointer_v1_button(drag_pointer, stop / 1000000, BTN_LEFT,
                                   WL_POINTER_BUTTON_STATE_RELEASED);
    zwlr_virtual_pointer_v1_frame(drag_pointer);
  }
  wl_display_roundtrip(display);
  printf("stop %" PRIu64 "\n", stop);
  usleep(600000);
}
