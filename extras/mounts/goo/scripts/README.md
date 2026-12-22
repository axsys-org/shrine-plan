# Native input checks

These checks use a disposable Sway output. Use a local Eden world with test
data. The Hello Grove replay saves its replacement unless given `--measure-only`.
Start from the Shrine root with the [native gallery](../README.md) built.
Install Sway, grim, wtype, ImageMagick, wl-clipboard, a C compiler, pkg-config,
Wayland development files, Wayland protocols and wlr-protocols. Use a fresh
output directory for each run.

Use [the Foil profiler](../../profiler/README.md) for PLAN costs. The seat
reports join Linux input, commits and presentation feedback by timestamp
and resource ID. They use the same nearest ranks as `profiler/summary`,
except that text and selection p50 averages the middle pair for even counts.

```sh
checks="$PWD/extras/mounts/goo/scripts"
out=$(mktemp -d)
probe="$out/probe"
present="$out/present.so"
renderer=$("$checks/../host/renderer")/build-goo/examples/goo_atlas/example_goo_atlas
"$checks/bench-input-probe-build.sh" "$probe" "$present"
```

On hybrid systems select the same device for Sway and Vulkan. Inspect
`/dev/dri/by-path` and `/usr/share/vulkan/icd.d` before setting
`WLR_RENDER_DRM_DEVICE` and `VK_DRIVER_FILES`. A software renderer cannot
verify hardware timing. For NVIDIA, check that `/dev/nvidia-modeset` is
available to the client.

## Text, toggles and slider

```sh
python3 "$checks/check_goobase_text_latency.py" "$out/edit" \
  --renderer "$renderer" --probe "$probe" --present-library "$present" \
  --pages input input-selection text-view textarea
python3 "$checks/check_gui_slider.py" --out "$out/check" --toggle-probe "$probe"
python3 "$checks/check_thumb_frames.py" "$out/thumb" --probe "$probe"
```

The [editor replay](check_goobase_text_latency.py) joins dispatch and surface
feedback on the same monotonic clock. Omit `--present-library` for the first
matching compositor capture instead. To inspect compositor phases, build
`sway-phases.so` below and pass `--compositor-trace "$out/sway-phases.so"`
with the presentation hook. Run `python3 "$checks/report_selection_present.py" "$out/edit"`
to produce `phases.json`.

The [thumb replay](check_thumb_frames.py) ignores the first two sweeps. For
one-pixel steps, read the output strip at each presentation. This requires
wlroots 0.20 headers and the matching Sway ABI. Screencopy can skip frames.

```sh
cc -shared -fPIC -O2 -Wall -Wextra -Werror "$checks/bench-thumb-output.c" \
  $(pkg-config --cflags --libs wlroots-0.20 wayland-server egl glesv2) -o "$out/thumb-output.so"
python3 "$checks/check_thumb_frames.py" "$out/fine" --probe "$probe" \
  --output-hook "$out/thumb-output.so" --fine-only
```

## Published workspaces

Start a disposable world from the Shrine root in a separate terminal.

```sh
x/eden --ephemeral --port 8137 \
  --mount hello-grove --mount shrine-actions --mount virtual-ledger
```

Install the [virtual ledger](../../virtual-ledger/mount.foil) recipe before
using `--local-pin`. The [pane replay](check_virtual_pane.py) verifies
draft survival, row positions and clipping with `--verify`. Without that flag
it measures fresh and revisited pages at two depths and writes `timings.json`
and `pooled.json`. Each capture checks the expected output, GPU and sample count.

```sh
"$checks/../bin/petafab-install-recipe" virtual-ledger virtual_ledger_recipe virtual_ledger template_recipe \
  --abi goo-fixed-pitch-template-v1
url=http://127.0.0.1:8137/virtual-ledger
python3 "$checks/check_virtual_pane.py" "$url" "$out/verify" --verify --local-pin --probe "$probe"
python3 "$checks/check_virtual_pane.py" "$url" "$out/pages" --local-pin --probe "$probe"
python3 "$checks/trace_virtual_page.py" "$url" "$out/fresh" --present-only \
  --probe "$probe" --presentation-library "$present"
python3 "$checks/summarize_virtual_page_trace.py" "$out/fresh"
```

For [Hello Grove](../../hello-grove/README.md), pass the mounted URL and
a fresh trial directory to [the replay](check_hello_petafab.py). Add
`--probe "$probe" --measure-only` to time edits without saving.
[The summary](report_input_trials.py) accepts one or more trial directories.

```sh
python3 "$checks/check_hello_petafab.py" http://127.0.0.1:8137/hello-grove \
  "$out/hello" --renderer "$renderer" --probe "$probe" --measure-only
python3 "$checks/report_input_trials.py" "$out/hello"
```

## Compositor timing

The private tracing library records surface commits, applied state, output
frames and scene builds. Collect a separate run without instrumentation for
scoring. The cadence report counts undelivered keys and pages awaiting
presentation. Headless feedback excludes physical input and panel latency.

```sh
cc -O2 -shared -fPIC "$checks/bench-compositor-trace.c" \
  $(pkg-config --cflags --libs wlroots-0.20 wayland-server) -ldl -o "$out/sway-phases.so"
python3 "$checks/trace_virtual_page.py" "$url" "$out/paced" --paced-240 \
  --steps 8192 --probe "$probe" --presentation-library "$present" \
  --compositor-library "$out/sway-phases.so"
python3 "$checks/report_page_cadence.py" "$out/paced"
```

## Private wlroots 0.20.2 clock

The [headless pacing patch](wlroots-0.20.2-headless-pacing.patch) preserves
timer phase across commits. Expirations coalesce after stalls. Set `src` to
a pristine wlroots 0.20.2 source directory. The launcher loads the chosen
library in an unprivileged copy of Sway and records its hash in `wlroots.json`.
Keep Xwayland support enabled at build time for distributions whose Sway
binary references those symbols. The private session disables Xwayland.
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

Use `--compositor-library "$out/sway-fifo-trace.so"` on the paced run with
the fixed clock for barrier, surface and output traces. Repeat with
`sway-fifo.so` to omit tracing. This changes only the private compositor.
