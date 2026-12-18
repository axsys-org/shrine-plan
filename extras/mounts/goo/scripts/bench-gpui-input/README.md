# GPUI Kit input comparison

This development fixture opens a real GPUI Kit window with the two notes,
two single-line inputs and Save control from the Hello Grove editor. Content
starts focused. The fixture exercises Kit's own input handling, shaping and
Wayland rendering. Its Save control is display-only. The Shrine and Explorer
replay separately verifies the domain write.

Run from the Shrine checkout with Cargo and rustc available.

```sh
GPUI_KIT_ROOT=../gpui-kit extras/mounts/goo/scripts/bench-gpui-input/build.sh
PETAFAB_FONT_DIR="$PWD/extras/mounts/explorer" .check/gpui-kit-target/release/petafab-kit-input
```

The script extracts upstream revision
`d43226f5a7be968e640e9362e0c6c775a142fed7` into a private build directory
and uses the published input example's dependencies and Cargo.lock. On this
machine Cargo and rustc were both 1.99.0. Two crates at that revision require
unstable standard-library methods with this toolchain. The included compiler
wrapper enables `drop_guard` for `gpui` and `trim_prefix_suffix` for
`gpui_linux`. Pass `--offline` when dependencies are cached.

For the paired replay, use a 640×760 Wayland output at scale 1. The window
title is `Kit input benchmark`. The content field starts at (12, 118) and is
290×38 logical pixels. Use the same (17, 123, 40, 28) crop in both hosts to
observe the glyph change after clearing the field. Both load the same bundled
Goo Inter font files. Compare observations taken on the same compositor and
GPU, with the same warmup and insert/backspace sequence.

Set `PETAFAB_KIT_CONTROL=checkbox` to run a second fixture with Kit's
Checkbox, Slider, Button, Progress and Switch. **Snap to grid** starts
unchecked. One Tab focuses it. Space changes its controlled value through
Kit's public callback. At 640×760 and scale 1 the shared marker crop is
(18, 150, 12, 12). The on/off sweep observes the fill change inside the
indicator, outside the focus ring and label.

For the editable fixed-pitch list, set `PETAFAB_KIT_CONTROL=virtual-list`
and `PETAFAB_LIST_ROWS`. Set `PETAFAB_LIST_START` to a zero-based first
visible index for a deep starting page. The fixture uses the public Kit
`v_virtual_list` with fixed 48 px row sizes, one Kit Input per mounted row,
and a scroll handle. The 240 px viewport begins at (12, 12). Page Down and
Page Up move five rows. The reference keeps each edited input's state by row
identity and restores keyboard focus when paging an editor back into view.
Kit precomputes a size entry for each row at startup.

On a private 640×760 Wayland output at scale 1, use the common probe’s
`--click 48 30` to focus the first visible field. Replace its value with
`Retained draft` and wait for the edit to appear. For a paired page sweep,
run `probe 20 19 52 23 100 12 --page`. It measures the disappearance and
return of the draft in the first input's text area. For first visits on a
fresh window, run `probe 16 16 140 220 60 0 --page-forward` with at least
305 rows available from the initial index. Each of the 60 pages must visibly
change the glyphs in two nonadjacent rows. Both runs report raw samples in
microseconds. Use `--wheel-down X Y` and `--wheel-up X Y` for independent
one-notch pointer checks.

The companion preparation sweep runs headlessly against the live Foil mount.
It publishes the [Foil workload](../../workspace_tests.foil) and drives the
[native window ABI](../workspace-probe.cpp) used by Petafab. Build the host
first, or set `GOO_HOST_BUILD` to the matching native package directory.
It tries randomly selected, previously unvisited interior windows and repeats
two cached windows. Every measured window contains five visible rows and
four overscan rows. A separate eviction sequence checks the four-page limit.
The default sweep tests 100, 1,000, 10,000 and 100,000 rows at 616 px and
366 px pane widths. Run it separately from compositor benchmarks.

```sh
python3 extras/mounts/goo/scripts/bench_virtual_prepare.py \
    http://127.0.0.1:8137/virtual-ledger .check/petafab-gui/virtual-list/preparation
```

`summary.json` reports nearest-rank percentiles in nanoseconds.
`workloads.json` holds the deterministic Foil replay. `windows.jsonl` records
intervals, hit status and timings for each viewport. `prepareNs` includes
placement, row preparation, projection and any provider calls. `windowNs` also
includes driver event processing and the page report write. Neither includes
the test protocol, GPU submission or presentation.

For a locally executable ledger recipe, add `--local-pin` to
`check_virtual_pane.py`. A loopback test server forwards bootstrap requests and
rejects page reads from startup. After the first paint it rejects every request.
Each Petafab session records its origin audit alongside the screen captures.
The separate oracle replay compares local and HTTP window items, mounted row
identities and scroll panes, and records the full Eden page digest.
Before changing a recipe, capture the original publisher's full-layout digests.
Replay the new publisher against that file to check both implementations.

```sh
python3 extras/mounts/goo/scripts/check_virtual_pin.py \
    "$ORIGINAL_LEDGER_URL" .check/petafab-gui/local-pin/original-foil-layout.json --snapshot
python3 extras/mounts/goo/scripts/check_virtual_pin.py \
    "$NEW_LEDGER_URL" .check/petafab-gui/local-pin/oracle.json \
    --compare-snapshot .check/petafab-gui/local-pin/original-foil-layout.json
```

On local misses, `localRecipeNs` measures the recipe call and `pageFetchNs`
stays zero. The setup for the paired screen benchmark and the cache eviction
sequence are identical for local and remotely prepared pages.

### Trace a fresh Page Down

The probe can record every capture attempt for a key, including those that
still showed the old page. Build its optional Linux presentation hook alongside
the probe in a writable directory.

```sh
extras/mounts/goo/scripts/bench-input-probe-build.sh "$out/probe" "$out/present.so"
```

In a diagnostic run, set `PETAFAB_PROBE_TRACE` to a JSONL path on the probe
process. Run `probe 16 16 140 220 64 1 --page-forward` against a populated
middle window. Each record gives the submitted key time, the first display
flush carrying that key, capture request, buffer-copy request, compositor
capture timestamp, callback receipt and whether two separated row bands had
changed. Sample indices below zero are warmups. Scoring uses the first matching
callback receipt and excludes the pixel scan that decides the match.

The presentation hook uses the window's own Wayland surface. With native
page tracing enabled, point `PETAFAB_PRESENT_LIBRARY` at the absolute
path to `present.so` and set `PETAFAB_PRESENT_TRACE` to a separate JSONL
path. The first frame binds the
presentation protocol and logs its clock ID. Each traced page requests
feedback immediately before Vulkan submits and presents that frame. Join the
surface's `presentNs` to the corresponding key only when the event is
`presented` and the announcement identifies `CLOCK_MONOTONIC`.
`receiptNs` measures when the app dispatches the callback. A discarded frame
has no presentation timestamp. The headless output supplies compositor timing.
[Wayland presentation protocol](https://wayland.app/protocols/presentation-time)

For the same endpoint in Kit, build its opt-in diagnostic fixture with
`build.sh --presentation --offline`. It produces `petafab-kit-present`
alongside the ordinary release benchmark. Set `PETAFAB_PAGE_TRACE`,
`PETAFAB_PRESENT_TRACE` and `PETAFAB_PRESENT_LIBRARY` to the corresponding
paths. A Page Down records the target index and offset. A paint marker on
that actual row checks its bounds against the top of the pane, then requests
feedback on the window's Wayland surface. The marker draws no pixels.

For a separate protocol check, enable `WAYLAND_DEBUG=client` on the Kit
fixture and redirect its stderr to a log. Run
`python3 check-present-commits.py LOG PAGE_TRACE KEY_COUNT` with warmup keys included
in the count. It checks the first commit for each feedback object against the
attach and damage requests on the same surface. Leave protocol logging off
while scoring. [Kit row marker](presentation.rs)

For editor and text-selection presentation feedback, build the real comparison
companion with `build.sh --reference-presentation --offline`. Supply the resulting
`goobase-reference-present` to `check_goobase_text_latency.py --reference` with
`--present-library` and `--sides reference`. A paint callback reads the real
input's byte length and selection range, or the document's selected text length.
The callback marks its surface only after that state changes. The runner checks
the exact insertion/deletion transition, or that the selected length increases
and decreases on alternating drags, and requires presentation before the next
input. The GPUI trace records paint and compositor presentation timestamps. For
a short independent protocol audit, add `--audit-reference-commits` to verify
the first commit on the marked surface attached and damaged a buffer.

Pass `--present-only` to `trace_virtual_page.py` to measure the same fresh
Page Downs after turning off screen observation. The launcher still checks the
initial edited page visually. During the key sequence the probe leaves the
screencopy interface unbound. It waits for
each matching surface presentation before submitting the next key with the
same deterministic jitter. `input-present.json` records the presentation
latencies. The separate `check_virtual_pane.py` comparison measures visible
pixel changes for the same fixture.

For two trials per renderer build, use diagnostic directories
`presentation-after-1`, `presentation-before-1`, `presentation-before-2`
and `presentation-after-2` in run order. The summarizer checks each key, pin,
fresh page, timestamp and surface commit, then pools the raw samples.

```sh
python3 extras/mounts/goo/scripts/summarize_virtual_page_trace.py "$out" --pool-present-only
```

With the ledger running and its pin installed, run these commands from the
Shrine checkout. Choose new output directories for each trace.

```sh
checks=extras/mounts/goo/scripts
url=http://127.0.0.1:8137/virtual-ledger
python3 "$checks/trace_virtual_page.py" "$url" "$out/with-capture" \
  --probe "$out/probe" --presentation-library "$out/present.so"
python3 "$checks/summarize_virtual_page_trace.py" "$out/with-capture"
python3 "$checks/trace_virtual_page.py" "$url" "$out/presentation" \
  --probe "$out/probe" --presentation-library "$out/present.so" --present-only
```

### Compare Petafab and Kit at surface presentation

The paired runner uses the same virtual keyboard and Wayland presentation hook
for both apps. It selects and edits the top field before timing. During the
Page Down sequence the probe waits for the target page's presentation feedback
before it sends another key. It leaves screencopy unbound. The separate Kit
smoke run checks the feedback, buffer attach, damage and commit protocol and
compares visible labels at the final offset with a fresh stock Kit window.

```sh
checks=extras/mounts/goo/scripts
out=.check/petafab-gui/paired-presentation
mkdir -p "$out"
"$checks/bench-input-probe-build.sh" "$out/probe" "$out/present.so"
GPUI_KIT_ROOT=../gpui-kit "$checks/bench-gpui-input/build.sh"
GPUI_KIT_ROOT=../gpui-kit "$checks/bench-gpui-input/build.sh" --presentation
kit=.check/gpui-kit-target/release
url=http://127.0.0.1:8137/virtual-ledger
export WLR_RENDERER=gles2 WLR_RENDER_DRM_DEVICE=/dev/dri/renderD129
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/intel_icd.json
python3 "$checks/compare_virtual_presentation.py" "$url" "$out/kit-smoke" \
    --probe "$out/probe" --presentation-library "$out/present.so" \
    --reference "$kit/petafab-kit-present" --kit-smoke --stock-reference "$kit/petafab-kit-input"
python3 "$checks/compare_virtual_presentation.py" "$url" "$out/scored" \
    --probe "$out/probe" --presentation-library "$out/present.so" \
    --reference "$kit/petafab-kit-present" --renderer "$renderer" --kit-proof "$out/kit-smoke"
python3 "$checks/compare_virtual_presentation.py" analyze "$out/scored"
```

Set `renderer` to the Petafab binary being measured. The defaults use four
counterbalanced trials, each starting at rows 0 and 50,000 in a 100,000-row
ledger. Each window advances one warmup page followed by 64 new pages. The
runner checks the logical row, surface feedback sequence, monotonic timestamps,
raw probe interval, GPU and fullscreen output. Every Petafab page must come
from the installed pin on a fresh cache miss, with zero per-key Foil calls or
origin reads during scoring. Each host's
`joined.json` records the measured keys. The top-level `comparison.json`
reports pooled and per-trial nearest-rank percentiles and the fraction below
one 240 Hz refresh interval.

### Trace compositor timing and drive sustained input

Use the same published ledger, Intel device selection and presentation hook as
above. The jittered probe waits for presentation after each key. The paced
probe offers a fresh Page Down every 1/240 s on an absolute monotonic schedule,
then drains feedback. Its report counts discarded frames and the distinct
presentation timestamps as well as latency among presented keys. In the
following commands, `checks`, `out` and `url` have the values used above.

```sh
"$checks/bench-input-probe-build.sh" "$out/probe" "$out/present.so"
cc -O2 -shared -fPIC "$checks/bench-compositor-trace.c" \
  $(pkg-config --cflags --libs wlroots-0.20 wayland-server) -ldl -o "$out/sway-phases.so"
python3 "$checks/trace_virtual_page.py" "$url" "$out/jitter-long" --present-only \
  --steps 4096 --probe "$out/probe" --presentation-library "$out/present.so"
python3 "$checks/trace_virtual_page.py" "$url" "$out/front-phases" --present-only \
  --start-index 0 --steps 4096 --probe "$out/probe" --presentation-library "$out/present.so" \
  --compositor-library "$out/sway-phases.so"
python3 "$checks/trace_virtual_page.py" "$url" "$out/paced" --paced-240 \
  --steps 8192 --probe "$out/probe" --presentation-library "$out/present.so"
python3 "$checks/report_page_cadence.py" "$out/jitter-long"
python3 "$checks/report_page_cadence.py" "$out/front-phases" --start-index 0
python3 "$checks/report_page_cadence.py" "$out/paced"
```

The optional wlroots 0.20 diagnostic runs inside an unprivileged copy of the
installed Sway executable on the private output. It records the actual surface
commit, applied-state signal, output frame signal, scene build and output commit
on the presentation clock. The ordinary scored runs use the installed compositor
without these hooks. To test mailbox on Mesa, run the paced command again with
`MESA_VK_WSI_PRESENT_MODE=mailbox` and a fresh output directory.

### Test headless FIFO pacing on Linux

The private Linux wlroots 0.20.2 patch puts pending frames and fresh damage on
the same monotonic periodic timer. Commits leave its phase intact. An idle
tick disarms the timer, and new damage rearms it at the next tick on the
mode's original clock. Expirations that occurred during a stall coalesce.
The backend still presents actual submitted buffers and timestamps them with
the original wlroots presentation path. [Headless backend patch](../wlroots-0.20.2-headless-pacing.patch)

Starting from a fresh wlroots 0.20.2 source directory, build a control and
a patched library with matching Meson options. The following commands use
the variables from the previous benchmark. Set `src` to the pristine source
directory and `out` to a new absolute output directory. The Sway build on
this machine needs wlroots Xwayland support even with Xwayland disabled in
the private compositor config. The compositor uses GLES2 and the client uses Vulkan.

```sh
mkdir -p "$out"
cp -R "$src" "$out/wlroots-src"
meson setup "$out/control-build" "$src" --buildtype=release -Dexamples=false -Drenderers=gles2
meson compile -C "$out/control-build"
patch -d "$out/wlroots-src" -p1 < "$checks/wlroots-0.20.2-headless-pacing.patch"
meson setup "$out/fixed-build" "$out/wlroots-src" --buildtype=release -Dexamples=false -Drenderers=gles2
meson compile -C "$out/fixed-build"
for build in control fixed; do
  env -u MESA_VK_WSI_PRESENT_MODE python3 "$checks/trace_virtual_page.py" "$url" "$out/$build" \
    --paced-240 --steps 8192 --probe "$probe" --presentation-library "$present" \
    --wlroots-library "$out/$build-build/libwlroots-0.20.so"
  python3 "$checks/report_page_cadence.py" "$out/$build"
done
```

Set `probe` and `present` to the paced input probe and presentation hook built
above. The runner verifies the compositor's mapped library and records its
SHA-256 in `wlroots.json`. For an independent output-frame measurement, add
`--compositor-library "$out/sway-phases.so"` using the trace library built
above. The cadence report counts earlier keys awaiting dispatch and earlier
pages awaiting presentation immediately before each new key.

To isolate the backend timer from the renderer, the clock check supplies one
ready output commit per tick with about 0.4 ms of modeled work. It times 1,024
intervals and checks that an idle output stops ticking. Run the same executable
against each library.

```sh
cc -std=c17 -O2 "$checks/check-headless-clock.c" \
  $(pkg-config --cflags --libs wlroots-0.20 wayland-server) -o "$out/check-clock"
for build in control fixed; do
  LD_LIBRARY_PATH="$out/$build-build" "$out/check-clock"
done
```

### Measure Mesa's Wayland FIFO path on the private output

Mesa uses a blocking frame callback for Vulkan FIFO when the compositor lacks
`wp_fifo_manager_v1`. The private single-output Sway fixture can provide the
standard FIFO protocol. The client can then send an attached buffer as soon as
it has submitted the render work. wlroots caches a waiting surface commit until
the previous barrier has crossed a headless output latch. A missed output tick
can therefore leave a page awaiting display even after its input was dispatched.

Build the module using the installed protocol XML and the same wlroots 0.20 ABI
as the strict headless clock. Set `checks` to the absolute path to the Goo
scripts directory and `out` to an existing build directory.

```sh
protocol="$(pkg-config --variable=pkgdatadir wayland-protocols)/staging/fifo/fifo-v1.xml"
wayland-scanner server-header "$protocol" "$out/fifo-v1-server.h"
wayland-scanner private-code "$protocol" "$out/fifo-v1.c"
cc -O2 -fPIC -shared -I"$out" "$checks/bench-headless-fifo.c" "$out/fifo-v1.c" \
  -o "$out/sway-fifo.so" $(pkg-config --cflags --libs wlroots-0.20 wayland-server) -ldl
cc -O2 -fPIC -shared -I"$out" "$checks/bench-headless-fifo.c" "$out/fifo-v1.c" \
  "$checks/bench-compositor-trace.c" -o "$out/sway-fifo-trace.so" \
  $(pkg-config --cflags --libs wlroots-0.20 wayland-server) -ldl
```

Use `--compositor-library "$out/sway-fifo-trace.so"` with the strict-clock
8,192-key command above to record barrier requests, surface commits and output
frames. Use `"$out/sway-fifo.so"` for the repeat without server tracing.
Both runs use Vulkan FIFO. The benchmark launcher loads this module only in
its private Sway child.

### Observe a held slider thumb at 240 Hz

`check_thumb_frames.py` compares the actual Petafab gallery control and Kit's
0–100 Base Volume control. Each trial holds the left button,
crosses the drag threshold, calibrates eleven distinct painted positions,
then sweeps ten adjacent positions at either 60 or 240 motions per second.
Both rates use a 240 Hz, scale-one fullscreen Wayland output. Two warmup
sweeps per run are excluded. Alternating host order balances the runs.

Build the Wayland probe and the test-only private compositor observer:

```sh
bash extras/mounts/goo/scripts/bench-input-probe-build.sh /tmp/bench-thumb
cc -shared -fPIC -O2 -Wall -Wextra -Werror extras/mounts/goo/scripts/bench-thumb-output.c \
  $(pkg-config --cflags --libs wlroots-0.20 wayland-server egl glesv2) -o /tmp/bench-thumb-output.so
```

Pass the probe as `--probe`, the observer as `--output-hook`, the Kit fixture
as `--kit`. For a native-only replay, use `--sides petafab` and omit `--kit`. Build the Foil gallery first or set `GOO_WASM_SITE` to an existing build. Use `--wlroots` for the cadence-corrected
headless library on this machine. The observer associates actual output
buffers with wlroots presentation sequence numbers. It queues an asynchronous
GPU read of three rows above the track and maps the pixels after the fence
signals. Timestamps use the compositor’s presentation time and the probe’s
monotonic pointer-send time. Each calibrated target has a distinct centroid.
The CSV files and summary retain missing targets and the distribution for
targets observed; unpainted steps cannot have a measured latency. No cursor
sprite or button release is used as a visual endpoint. The runner uses the upstream Volume example binary and the same Foil Base page as the gallery.

The optional screencopy mode can skip intermediate output frames. Use the
output hook for motion-to-present comparisons. These are headless presentation
measurements; a physical monitor and input device add their own delays.
