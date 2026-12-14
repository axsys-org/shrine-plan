# Goo in Foil

Goo prepares layout, text and bindings in Foil. Choose a host based on the
surface you want to run.

| Goal | Entry point from the Shrine root |
| --- | --- |
| Open [Goobase](#run-goobase-from-foil) on native Linux | `extras/mounts/goo/bin/petafab-gallery` |
| Serve the same gallery in [WebAssembly](#run-the-local-browser-gallery) | `extras/mounts/goo/bin/petafab-wasm` |
| Open [Hello Grove](#open-a-published-workspace-in-petafab) in a native window | `extras/mounts/goo/bin/petafab-workspace http://127.0.0.1:8137/hello-grove` |
| Write a [native text-field app](#build-a-native-text-field-app) | `extras/mounts/goo/bin/petafab-gui` |
| Inspect the [engine and performance panel](../petafab-engine/README.md) | `extras/mounts/petafab-engine/dev gallery` |
| Compile [standalone HTML](#standalone-compiler-and-html) | `extras/mounts/goo/bin/goo` |

Petafab consumes [prepared items](PORTABLE.md). The gallery runs the same
Foil pin in the native process and in the browser. Explorer and
[Grove Playground](../grove-playground/README.md) use Mash in the browser.
The shared [font and geometry profile](#renderer-profile) lets those hosts
agree on measurements. Petafab runs independently of the Mash widget code.

## Standalone compiler and HTML

Start with [phase types](TYPES.md), [diagnostics](RESULTS.md) and
[tree codecs](CODECS.md). From [semantic passes](SEMANTICS.md), follow
[measurement](MEASUREMENT.md), [ASCII leaf metrics](ASCII.md) and
[layout](LAYOUT.md) through to [HTML](HTML.md) or the
[CLI and HTTP application](APPLICATION.md). Rex handles parsing and printing.
The standalone Python host provides process I/O and UUID entropy.

Intermediate Grove/Goo sequences use `list`: Grove declarations and statements,
role fields and requirements, view arguments and children, pass diagnostics and
history, semantic children, measurements, layout plans, traces, and prepared HTML.
Ordered consumers walk list tails; builders prepend and reverse where practical.
Rex syntax trees, JSON arrays/objects, compiler publication interfaces and namespace
paths retain their existing external representations. Fixed tuples and static
font/rule tables are unchanged. Convert at those boundaries, rather than between
compiler or rendering stages.


From the parent repository, with Nix and Python 3 available:

```sh
extras/mounts/goo/bin/goo build
extras/mounts/goo/bin/goo fmt --check
python3 extras/mounts/goo/scripts/sync-mash-profile.py --check
printf 'text("Hello")' | extras/mounts/goo/bin/goo passes
extras/mounts/goo/bin/goo html --width 375.25 extras/mounts/goo/examples/profile.goo
extras/mounts/goo/bin/goo serve --port 8000
printf '%s\n' '{"version":1,"action":"source","source":"text(\"Hello\", %title)"}' | extras/mounts/goo/bin/goo adapter
```

The executable resolves its files relative to its own location, so it also works
from another directory. Compiler, adapter and static HTML commands need no dev
server, browser, npm installation, or port. The HTTP application binds localhost. Build and execution diagnostics stay off the adapter's JSON stdout.
Large JSON arguments use balanced transport chunks to avoid enormous decimal
literals in the runtime reader; output uses indexed UTF-8 JSON frames rather than
integer pretty-printing. Static SSR sends its HTML as length-delimited UTF-8 bytes
with a small status frame. Payload bytes and numeric lexemes are unchanged.

## Renderer profile

Mash's `@mash/goo-profile` package is the source of the versioned renderer profile.
The committed `profile/` bundle contains `profile.json`, its schema, CSS, pinned
Inter/Roboto Mono fonts, glyph metrics, licenses and an asset manifest. The
profile revision binds the definition and asset hashes. Production builds verify
this bundle locally; a sibling Mash checkout, Node and a browser are not runtime
dependencies.

To deliberately update it, build Mash's package and import its distribution from
the Reaver repository root:

```sh
pnpm --dir ../mash run goo:profile
python3 extras/mounts/goo/scripts/sync-mash-profile.py --mash-root ../mash
python3 extras/mounts/goo/scripts/sync-mash-profile.py --check
```

The importer verifies the complete asset inventory and revision, then generates
`profile.foil` and `fonts.foil`. Do not edit the vendored files or generated
constants independently. `--check` requires no Mash checkout; adding
`--mash-root ../mash` also checks that the local import matches that distribution.
Static font and profile stylesheet links resolve to the same canonical bundle.

Render context carries the actual available width, text scale and direction.
Goo produces final boxes, text lines and baselines for that context and profile
revision. A changed context requires another server preparation. The browser
paints the prepared HTML and supports interaction; it does not measure text or
choose new wrapping and adjacency. Version 1 explicitly supports ASCII measured
payloads. Unsupported Unicode is rejected, not approximated with fallback fonts.

## Build

The build uses the parent locked `eden` shell for Wisp and this package's locked
default shell for the isolated Rex executable. A temporary flake containing the
package's `flake.nix` and `flake.lock` selects that shell without copying caches
or nested builds into the Nix store. GHC compiles only `rex/Main.hs` and
`rex/Goo/Rex/Layout.hs`, with an explicit package allowlist; it does not build
the Haskell Goo library.

Foil modules compile through `foil-source` and `foil-publication`, including the
system publication and the package's `goo_app/types`, `goo_app/results`,
`goo_app/adapter` and `goo_app/tests` roots.
The deterministic development authority is local and unpublished. Deployment
identity and packaging belong to item 34.

A successful build atomically selects a generation under `.build/`. Its manifest
records SHA-256 hashes of source inputs, the renderer profile bundle, both locks,
the runtime, retained Rex executable and Foil snapshot. Builds reuse an unchanged verified generation;
source changes require another build. One-shot invocations clone the immutable
snapshot into a temporary directory and run against a private data-only file root. The
HTTP server keeps a bounded pool of preloaded snapshots with exclusive leases and
periodic recycling. Neither path invokes the Foil compiler or test fixture launcher.

## Protocol

One JSON value on stdin produces one JSON value on stdout. An object produces an
object; an array of requests produces an ordered array of responses. Version is
exactly integer `1`. Supported actions are:

- `capabilities`: reports the renderer profile identity/revision, implemented stages and `complete: true` for the eleven compiler stages.
- `source`: the item-01 oracle envelope, including all eleven stage names.
- `parse`, `echo`, `print`, `goo-print`: the item-02 Rex boundary protocol.
- `codec`: checked normalized/semantic tree decoding and encoding (see [CODECS.md](CODECS.md)).
- `validate-measurement`: checked plan/metric/trace/result transport (see [MEASUREMENT.md](MEASUREMENT.md)).
- `ascii`: native leaf styles, widths, sizes, lines and heights (see [ASCII.md](ASCII.md)).
- `fonts`: compiled pinned font metadata and glyph advances, with the profile identity/revision.
- `layout`, `plan`: ASCII or injected measurements through the native planner (see [LAYOUT.md](LAYOUT.md)).
- `fixture`: normalized wire tree through visibility, adjacency, and the planner.
- `render`: semantic tree to a portable `display` list, prepared inspection, HTML fragment, and static document (see [HTML.md](HTML.md)).
- `tests`: structured Foil unit-test results.

For `source`, the first six stages (`parse`, `read`, `core`, `normalized`,
`visible`, `semantic`) expose actual pass outputs. Expected errors reject at
the originating stage; synchronous pass exceptions retain earlier results.
Successful semantic compilation proceeds to native ASCII measurement and planning.
`metrics`, `layout`, and `trace` expose the validated result. Backend errors are
attributed to `layout`, preserving all prior compilation outputs. Successful
geometry proceeds to prepared output and native HTML, reporting **`outcome: "complete"`**
when both succeed. Width, scale, and direction belong to one prepared context.
The `fixture` action supports recorded leaf measurements without running ASCII
measurement, preserving the frozen browser replay contract.
Protocol and runtime failures use `{version:1, ok:false, stage, error}`.

Cancellation propagates outside this response protocol. SIGINT exits 130 and
SIGTERM exits 143, stopping the active child process group without emitting an
ordinary failure response. Parse diagnostics are typed internally before JSON
projection; their existing external shape and wording are unchanged.

## Formatter

`fmt [--check] [files...]` defaults to package Foil sources. This initial formatter
proposes CRLF normalization, removes trailing horizontal whitespace and leaves one final
newline. It does not reflow expressions or rename anything. It compares native
Foil Rex trees before and after, ignoring only regenerated spans, and refuses a
change that alters syntax or string payloads, or whose parse contains error leaves.
The current native parser treats CR as an error leaf, so CRLF input is refused
rather than silently repaired. It computes every candidate before
writing any file. `--check` exits 1 when a safe formatting change is needed and 2
for invalid or unsafe input. Formatting uses the last verified compiled parser
while permitting source changes; rebuild after formatting.

## Tests

The renderer profile conformance check is the current acceptance gate. With the
locked Wisp runtime available, run from the repository root:

```sh
WISP=/path/to/the/locked/wisp python3 extras/mounts/goo/scripts/check-profile.py
WISP=/path/to/the/locked/wisp python3 extras/mounts/goo/scripts/check-profile.py --mash-root ../mash
python3 extras/mounts/goo/scripts/test-sync-mash-profile.py
```

The first command verifies the vendored bundle and native prepared contract.
Adding `--mash-root` verifies the paired Mash distribution and runs real Chromium
geometry checks plus an SVG consumer using Mash's installed Playwright and
Chromium. Page JavaScript is disabled during HTML conformance checks. The
consumers paint server output without importing Goo's planner. `--output DIR`
retains native logs, fixtures and consumer artifacts at a chosen location.
The integrity tests exercise changed font bytes, changed definitions and unlisted
assets. These checks do not require the historical oracle tree.

Run [Petafab’s Foil and gallery checks](#verify-goobase) for component changes.
The standalone CLI's historical differential commands require a separate
oracle checkout. Those fixtures are outside the mount.

## Mount and production boundary

[The manifest](mount.json) exposes flat `goo_app/*` modules. Its `tests`
table names runnable suites. Imported test helpers live in `files`.
The [source packager](wasm/enki-pack.mjs) installs all three tables,
so each source needs one mapping. Keep production imports free of test helpers.

The standalone `bin/goo` command resolves examples and assets from the package
unless `GOO_ROOT` selects another root. Mount registration leaves the standalone
HTTP server stopped. Use `bin/goo serve` to start it.

`html` compiles, measures, lays out and paints within Foil. Inspector operations
retain intermediate values in the leased worker. The Haskell printer receives
Rex batches. Preview-only requests skip Rex projections and the printer.

## Open a published workspace in Petafab

Build `example_goo_atlas` in the adjacent NoGraphicsAPI checkout with
`nlohmann_json` available to CMake. With Eden serving the
[Hello Grove mount](../hello-grove/README.md), open its existing URL from the
Shrine checkout.

```sh
extras/mounts/goo/bin/petafab-workspace http://127.0.0.1:8137/hello-grove
```

Select **First note**, choose **Edit**, change **Content**, and choose
**Save and read**. The native host opens the published workspace, reads its
list and follow panes, and paints the prepared nodes with Goo's pinned fonts.
The displayed controls supply field slots, view transitions, and the guarded
Save route. Petafab keeps edits in the window and sends locally edited fields
with the next control activation or resize. Save uses the revision of the
mounted editor. Reopening the window starts a fresh selection in the same Eden
world. Pass `--trace PATH` to record prepared surfaces, input events and save
receipts for a disposable session. The trace includes record and draft text.

[Foil's workspace host](workspace_host.foil) runs in the Petafab process.
It walks the published pane tree, requests the records it needs, tracks
selection and follow panes, and resolves the currently mounted controls.
The [workspace reducer](workspace.foil) owns ordinary drafts, revision guards,
destination recipes and pending saves. An uncertain save keeps the original
invocation and arguments. A conflict releases the lock and preserves the
draft. Only a valid receipt advances the view.

The [native driver](host/workspace.cpp) performs HTTP requests to Eden,
checks published data, binds installed row templates, and places the prepared
geometry. Both the workspace and [native gallery](host/gallery.hpp) call a
resident Foil pin through the same [PLAN adapter](host/plan.c). The renderer
loads the driver directly. It receives [typed items and scroll panes](host/frame.hpp)
in memory, without a scene socket or a Python or Node host. The gallery's
Foil records use the standard library's `json` constructors. In memory these
are PLAN values. A [borrowed view](host/borrow.hpp) reads each changed record
directly into a retained item. It also reads text stops, filter records and
scroll panes. Finish all reads before calling Enki again. The collector may
move values, so re-read a rooted value after a call.

Eden HTTP, provider discovery, complex event payloads, frame metadata,
optional diagnostics and package manifests still use JSON. Treat traces as private.

The workspace decodes each published display once and keeps the source bundle
only for tracing. The gallery roots the previous normalized PLAN row and
reuses matching items. See [Goo's retention rules](../petafab-goo/README.md#follow-a-binding)
and [operate a native window from Foil](../petafab-live/README.md#attach-goobase-or-a-published-workspace).

For virtual rows, the [exporter](wasm/enki-pack.mjs) evaluates
[`goo_stage/workspace`](../petafab-goo/workspace.foil) at build time.
The resulting PLAN bundle contains two entry points.

- `drive` handles workspace commands and reflection. Its closure includes
  the focus and draft tables from `goo_workspace/transitions`. Each pane
  keeps one sparse draft store. Returning to the seed erases the override.
  A batch must pass all pane and form checks before its edits become visible.
- `place` takes a pane's page history and seven numbers. The exporter
  compiles this pin and its dependencies to P6 bytecode using the optimizer
  from the locked Enki build. The [native loader](host/plan.c) attaches
  that code once. Enki can JIT hot paths on supported machines. The rest
  of the workspace runs with on-demand compilation disabled.

Keep `host.pin.json`, `workspace.so` and `plan.so` together. The driver
checks the bundle against the root embedded at build time before installing
code. Rebuild the package when changing the Foil, driver or Enki revision.

On Linux, build the adjacent renderer with the in-process workspace entry
point. Build the driver with the same C++ ABI and nlohmann JSON headers.
Building the package requires Nix, the locked Enki inputs, Bash, Node, a
C++20 compiler, pkg-config, SDL3, libxml2, libcurl, OpenSSL and libuuid.
The launcher builds missing or stale local artifacts in `.check/goo-host`.
To package them in advance, run the following from the repository root.

```sh
goo=extras/mounts/goo
cmake --build ../NoGraphicsAPI/build-goo --target example_goo_atlas
"$goo/host/build-workspace"
"$goo/wasm/compile-pin" --test goo_app/workspace_tests
```

Set `GOO_HOST_BUILD` to a trusted prebuilt directory containing
`workspace.so`, `plan.so`, `host.pin.json` (workspace), `checkbox.pin.json`
(the full gallery) and `image/`. Rebuild both the driver and renderer after
changes to their shared `shrine/scene_items.hpp` interface. Keep the pinned font files
and the Explorer profile alongside the mount. The prebuilt launcher uses Bash
and the native renderer. With `--perf-report FILE`, a clean workspace run
should have zero requests and bytes under `ipc`.

The [Foil cases](workspace_tests.foil) exercise the host and its reducers.
The Python reference implementation is used for comparative benchmarks
and tests only. The optional local recipe installer is also a separate tool.

To repeat the headless comparison, start a disposable Eden world from the
root of this Shrine checkout. Both clients use the same HTTP mounts.

```sh
x/eden --ephemeral --port 8137 --mount hello-grove --mount shrine-actions
```

With Mash's Playwright Chromium installed, and Sway, wtype, grim and Vulkan
available, run the browser replay first. It restores the original record.
The native replay uses its own Wayland seat and leaves the edited record in
the disposable world.

```sh
base=http://127.0.0.1:8137
out=.check/petafab-gui/hello-parity
checks=extras/mounts/goo/scripts
node "$checks/check_hello_explorer.mjs" "$base" ../mash "$out"
python3 "$checks/check_hello_petafab.py" "$base/hello-grove" "$out"
python3 "$checks/compare_hello_hosts.py" "$out/explorer.json" "$out/native.jsonl" "$out/reopened.jsonl"
```

### Measure a local edit

Pass `--perf-report report.json` to the workspace launcher to measure native
dispatch, encoding, and submission.
The headless comparison also observes changed pixels on the compositor. The
two measurements have different endpoints. [Metric definitions](PLATFORMS.md#native-workspace-performance-report)

To repeat the comparison, build the pinned Kit input fixture and the Wayland
probe. With the same Eden URL as above, run each host in a 640 × 760 fullscreen
window on one private seat. Choose the Vulkan driver and compositor render
device for the GPU being tested. Each trial discards 12 warmup pairs and
records 100 insertions and 100 deletions per host. The trial leaves the note
in Eden untouched.

```bash
checks=extras/mounts/goo/scripts
out="$PWD/.check/petafab-input"
mkdir -p "$out"
"$checks/bench-input-probe-build.sh" "$out/probe"
GPUI_KIT_ROOT=../gpui-kit "$checks/bench-gpui-input/build.sh"
export PETAFAB_FONT_DIR="$PWD/extras/mounts/explorer"
for run in 1 2 3 4; do
    order=()
    if [[ $run == 2 || $run == 3 ]]; then order=(--reference-first); fi
    python3 "$checks/check_hello_petafab.py" "$base/hello-grove" "$out/trial-$run" \
        --probe "$out/probe" --reference "$PWD/.check/gpui-kit-target/release/petafab-kit-input" \
        --hz 240 --pairs 100 --warmups 12 --measure-only "${order[@]}"
done
python3 "$checks/compare_input_trials.py" "$out"/trial-{1,2,3,4}
```

The probe times virtual keyboard injection to the first screencopy callback
whose pixels show the requested change. That interval includes compositor
scheduling and readback. A physical input-to-photon measurement requires a
display and an external sensor. [Reference fixture and build](scripts/bench-gpui-input/README.md)

## Build a form from prepared controls

Import `goo_app/gui` and compose the controls as ordinary Goo nodes. A slider
can carry an inherited default or an explicit zero. A progress bar carries
its label, current count and total through preparation to both renderers.

```foil
- goo_app/gui

+ print_panel
  \ ignored=unit
  ^ maybe[goo/visible]
  < radius (goo_gui/integer_slider "radius" "Corner radius" 12 .none)
  < inked (goo_gui/progress "completed" "Plates inked" 1 4)
  = snap (goo_gui/checkbox "option" "Snap to grid" .false)
    live (goo_gui/switch "live" "Live preview" .true)
  | ./some (goo/visible/flow (goo_gui/attrs "root" "group") (goo/direction/col) (row/stream[goo/visible] [radius inked snap live]))
```

In a published Grove form, declare an input slot for each editable value
and attach the action that consumes the slots. Petafab keeps changes to
bound fields in the window until an activation or resize. Save sends the
changed fields together. Explorer reads the same bindings. [Prepared control contract and headless replay](PORTABLE.md#ordinary-paint-and-meaning) · [Foil fixture with Apply](gui_tests.foil#L5)

## Prepare a fixed-height list in Foil

Import `goo_app/gui`. Supply a row function that uses the record's stable key
as its root Goo node ID. This function is called only for indices in the
mounted window, including overscan.

```foil
  + page
    \ count=nat scroll=nat row_at={\ nat}goo/visible
    ^ maybe[row[goo_gui/prepared_virtual_row]]
    < win (goo_virtual/viewport count scroll 83 20 2)
    | goo_gui/prepare_virtual_rows win (goo_fp/integer 240) (goo_fp/integer 1) .false row_at
```

Here the viewport is 83 CSS pixels high, each row occupies 20 pixels and
overscan adds at most two rows on either side. The host translates each
prepared display by `row.top - win.offset` in signed coordinates, clips it to
the row and viewport, and uses `win.count * win.pitch` as the content height.
`first` and `end` delimit the mounted interval. `leading` and `trailing` give
the extents occupied by omitted rows. Use `goo_virtual/reveal win index` to
compute the scroll offset for a keyboard or accessibility selection.
`goo_gui/virtual_rows` exposes the same window as ordinary Goo nodes for
callers with their own preparation cache.

### Open an editable virtual pane

The `virtual-ledger` mount publishes a fixed-pitch pane with 100,000 addressable
rows. Each row is an ordinary Foil-prepared textbox. Its key and source revision
identify its draft across scrolling and page eviction. Wheel, Page Down and
Page Up move the viewport. Page Down while editing keeps the editor's selection.
The source computes rows by rank. Edits in this example live for the window
session. [Published Foil pane and row provider](../virtual-ledger/mount.foil)

```sh
# Install this checkout's Foil recipe once in the Eden development environment.
extras/mounts/goo/bin/petafab-install-recipe virtual-ledger virtual_ledger_recipe virtual_ledger template_recipe \
  --abi goo-fixed-pitch-template-v1
x/eden --ephemeral --port 8137 --mount virtual-ledger
# From another terminal in the Shrine checkout
extras/mounts/goo/bin/petafab-workspace 'http://127.0.0.1:8137/virtual-ledger?rows=100000&start=50000'
```

The installer uses `WISP` (or `wisp` on PATH) and its sibling `enki`
executable. It writes a runnable bundle to `.check/petafab-recipes/<pin>`.
Set `PETAFAB_RECIPE_DIR` in both terminals to use another location. The window
reads the entry from Eden and resolves its published pin against this directory.
An installed pin serves new pages locally. A missing bundle uses the published
HTTP page endpoint. Reinstall after changing the recipe to use its new pin.

At 48 px per row the 240 px pane shows five whole rows. The published pane
includes two extra rows on each side when available. The host keeps four prepared windows
per pane. A new window checks the source revision and each returned row's
index, origin and key. The native renderer clips overscan to the intersection
of row and pane and applies the same bounds during pointer hit-testing.

The ledger's Foil recipe prepares one Goo textbox and publishes the terms for
its row key, text, position and width. At mount time the [native binder](host/indexed.hpp)
checks the indexed slots, prepares an item prototype for each node and discards
the template. A miss copies the prototypes, formats the varying strings and
sets the row width. A hit reuses the prepared items. Templates with varying
paint or other unsupported slots keep the general provider path. The same bindings supply the
display, accessible label and value, and editable node ID. Petafab reuses
cached row descriptions and applies the current scroll offset and draft at
projection time. An editor can therefore outlive every prepared window that
contained it. The HTTP route runs full Goo preparation and serves as the
layout oracle. [Foil recipe](../virtual-ledger/recipe.foil) · [Scene projection](host/workspace.cpp)

[The workspace reducer](workspace.foil) computes the visible interval with
the publisher's `goo_virtual/viewport` function. [`goo_page_cache/touch`](virtual_list.foil)
looks up the width, height and row interval in most-recent-first order.
The native pin returns the
seven fields of `goo_workspace/placement` directly, including the cache slot
and hit flag. Only portable stepper clients need the document form.
The reducer promotes a hit and recycles the least recently used slot on a
miss once all four slots are occupied. A failed fetch never commits that move.
The driver retains
four immutable prepared windows and applies the current offset, clip and
draft at projection time. Only the focused field can still accept edits
after leaving the mounted range.

Use `--page-report FILE` for the [in-process preparation timings](PORTABLE.md)
and `--perf-report FILE` for [renderer measurements](PLATFORMS.md).
The [older preparation harness](scripts/bench_virtual_prepare.py) measures
the Python reference implementation. Keep its results separate from native
driver timings. Neither preparation measurement includes GPU submission or
presentation.

To reproduce the 240 Hz comparison, build the probe and reference fixture
as in [Measure a local edit](#measure-a-local-edit). Select the compositor's
render device and Vulkan ICD for the same GPU. The commands below measure
through the first matching screen capture. There is also a paired benchmark
that measures input through surface presentation with screencopy off.
[Presentation benchmark](scripts/bench-gpui-input/README.md#trace-a-fresh-page-down)

```sh
checks=extras/mounts/goo/scripts
out="$PWD/.check/virtual-list"
mkdir -p "$out"
"$checks/bench-input-probe-build.sh" "$out/probe"
GPUI_KIT_ROOT=../gpui-kit "$checks/bench-gpui-input/build.sh"
python3 "$checks/check_virtual_pane.py" http://127.0.0.1:8137/virtual-ledger "$out/results" \
  --verify --local-pin --probe "$out/probe" --reference "$PWD/.check/gpui-kit-target/release/petafab-kit-input"
python3 "$checks/bench_virtual_prepare.py" http://127.0.0.1:8137/virtual-ledger "$out/preparation" \
  --local-pin --widths 616
```

## Try the pinned transition in Petafab

From the Shrine checkout, use a Python environment with Pillow, set `WISP` to
the Shrine Wisp executable, and build `example_goo_atlas` in the adjacent
NoGraphicsAPI checkout. The launcher starts both resident workers and opens the
real code panel one character short of wrapping.

```sh
python3 extras/mounts/goo/bin/petafab-motion --fullscreen
```

Type `x` and press Backspace while the panel is expanding. The default column
has 384 trailing siblings. `--siblings` selects another count, and `--petafab`
and `--renderer` accept alternate checkout and binary paths.

The fixture selects a 100 ms transition carrying a pinned scalar function.
Petafab samples that function with elapsed progress and sends one displacement
to the shader. An interrupted transition starts at the current edge position.
To inspect the same function at arbitrary input positions, in either order,
run the sampler directly. Input and output are millionths of full progress.

```sh
python3 extras/mounts/goo/scripts/motion_sampler.py --sample-at 0 400000 1000000 400000
```

Pass `--test-motion` to the launcher to replay wrap and Backspace and compare
the submitted coordinates with a fresh full Shrine layout at the selected
sibling count. Set `GOO_MOTION_TRACE` to a CSV path to retain the frame trace.

## Build a native text-field app

See [platform coverage](PLATFORMS.md) for the tested hosts, mobile release cases
and repeatable checks for retained edits and idle rendering.

Import `goo_app/gui` for editable fields arranged in a column. Each field has
a stable ID, committed text, a caret and a selection anchor. A model holds the
ordered fields and the index of the focused one. This is the complete Foil app
contract for rendering a new column with standard editing behavior.

```text
- goo_app/gui
- goo_app/motion

+ notes
  + initial
    ^ goo_gui/model
    | goo_gui/model [(goo_gui/text_field "title" "Draft") (goo_gui/text_field "body" "First line")] 0
  + transition
    ^ goo_motion/transition
    | goo_motion/transition 100000000 (pin goo_motion/cubic_out)
```

This two-field demo uses the Python [GUI worker](scripts/gui_worker.py) and
[motion sampler](scripts/motion_sampler.py) over local sockets. The gallery
and published workspace run their Foil programs in process. For a standalone
editor built on the current stage, start with [Petafab Editor](../petafab-editor/README.md).

Run the demo from the Shrine checkout with Python 3 and Wisp on `PATH`,
or supply Wisp via `--wisp`.

```sh
extras/mounts/goo/bin/petafab-gui
extras/mounts/goo/bin/petafab-gui --test
```

These commands use the adjacent NoGraphicsAPI build. The bundled demo starts
one character short of a wrap in its first field. Type `x`, then click the
second field as it moves. The replay performs this sequence and verifies which
field received the click and the subsequent character.

To run your own app, register its source in your mount and pass
`--mount MOUNT --app MODULE NAMESPACE`. For the example above the namespace is
`notes`. Use unique field IDs, reserve `column` for the parent, and provide a
valid initial focus index. `--width` sets the column width in CSS pixels.
For custom behavior, pass `--update ENTRY` to use a function in your app
namespace with the same signature as `goo_gui/dispatch`. An update receives
the model, operation, field ID, byte offset, and inserted text. Pointer actions
name the field under the pointer. Keyboard actions name the field focused when
the key was pressed. The update returns the new model and can delegate standard
edits to the library.

The initial native backend accepts printable ASCII and line feeds using Goo's
measured monospace profile. It supports click and drag selection, Tab and
Shift+Tab, keyboard editing and clipboard operations. Double-click selects the
word under the pointer. Ctrl+Left and Ctrl+Right move by word. Add Shift to
extend the selection, or use Ctrl+Backspace and Ctrl+Delete to erase by word.
The code-field model groups letters, digits and underscores into identifiers
and treats a run of punctuation as a separate word. The worker keeps the
prepared display for focus and selection changes and prepares the column again
when the field IDs or contents change.

## Edit a live Petafab window from Eden

Follow [petafab-live](../petafab-live/README.md) to pair the native gallery,
a workspace or the SDL and browser editors. The window owns its state.
The preview prints a private grant and a command to open a local Foil prompt.
Use the program name returned by discovery.

```foil
(surface/discover eden)
(surface/capture eden "goo_stage/program")
(surface/replace eden "OO")
```

Capture while a text field has focus. Moving the selection between the two
calls invalidates the ticket. A stale replacement returns 409.

For a headless check, run `extras/mounts/goo/host/build-workspace` once,
then `node extras/mounts/petafab-live/test-native.mjs` on Linux.
See [MCP setup](../mcp/SETUP.md) to use that same grant with a stdio client.

## Run Goobase from Foil

The [Petafab stage adapter](../petafab-goo/README.md) wraps the catalog program for both targets. Use `extras/mounts/petafab-engine/dev gallery` to inspect a running session and [invoke its bindings](../petafab-engine/REFLECTION.md).

Run `extras/mounts/goo/bin/petafab-gallery` to open the native SDL/Vulkan gallery. Run `extras/mounts/goo/bin/petafab-wasm` to serve the same catalog at <http://127.0.0.1:8767/>. Each session evaluates the same Foil program locally. Its state survives navigating away from a story and back during that session.

Use `--page base/checkbox` on native or `?page=base/checkbox` in the browser to open a specific story.

Browse 49 Base entries, 92 styled entries and five examples. Search by name or route, filter by collection, or pick a category such as Forms or Overlays. On narrow screens the category picker sits above the results. Ctrl+K (⌘K on macOS) focuses search from a component. Return opens the first match. The index supports the scroll wheel, touch and paging. Back returns to the same part of the list.

The [Foil registry](catalog_runtime.foil) supplies state, layout, input bindings and effects to both targets. Applications can resolve a component with `goo_library/resolve`, mount it under an instance name, and pass its prepared items to a pane. Each mount owns its state and scopes its input bindings. The [two-pane example](component_tests.foil) mounts two switches and dispatches a change to just one. See the [mount API](component.foil) and [library lookup](component_library.foil).

### Retained search and scroll

[Foil](catalog_scene.foil) exports folded search keys, shared substring ranges,
bindings and reusable row templates. The adapter builds a lookup table once per
collection. For each search or scroll, the Foil geometry module chooses the
visible rows, partial row displacement and page links. The host fills only those slots.
The browser [chooses the Enki host](../petafab-goo/README.md#browser-execution) at startup.
In worker mode, the main thread can project a query and scroll while the worker
is busy. The next read or command carries the latest query followed by any
subsequent absolute scroll, so the worker resolves the same visible controls.
A scope or layout without a matching template takes the full Foil path.
Compare the retained output to independent pin calls with
`node extras/mounts/goo/wasm/test-retained-filter.mjs SITE`.

The [placement rules](placement.foil) run as native Foil in tests.
During export, [geometry.foil](geometry.foil) also compiles those expressions
into a small WebAssembly module carried by the pin. The module has no imports
or memory. [Both hosts](wasm/scroll-scene.mjs) reuse the module for body
scroll limits, clipping, visibility, anchored panels and arrows. They retain
the fixed rail and share repeated clip intersections across siblings.
A scroll updates paint and hit bounds together without rebuilding the page
or entering the Wisp evaluator. The ABI check is in [enki-test](wasm/enki-test.mjs).

TextView and Text Selection share [a projection](wasm/prepared-scene.mjs)
on desktop and in the browser. Foil's [reader geometry](base_reading.foil)
provides UTF-8 caret stops and paint order for links and styled runs. Native
single-span drags keep their renderer preview. Other visible spans reuse
the current geometry until the pointer reaches an autoscroll edge or a
different command changes the frame. Foil handles edge scrolling, copy,
cancellation and release. Run the browser tests against a
served build with `GOO_WASM_URL` and a local Playwright installation.
`wasm/bench-browser-input.mjs` checks visible result IDs and count as well as field
echo. `GOO_REQUIRE_PREVIEW=1 node extras/mounts/goo/wasm/test-textview-pointer.mjs`
compares dragged highlights with committed geometry. Set `GOO_EARLY_DRAG=1` to
start rich drags before the worker acknowledges the press. Timings end at canvas
submission. Measure the browser's actual refresh cadence separately.

To audit exactly which routes a build contains, run `node extras/mounts/goo/wasm/catalog-inventory.mjs SITE` with its build directory. The command opens each registered route and compares it with the 49 Base and 92 styled reference entries. Add `--require-complete` to fail on missing entries.

### Native shaped text

The [Layout Direction story](styled_jz_direction.foil) sets `shapeText` on its
inputs and tabs. A native build with HarfBuzz, FriBidi and utf8proc retains
glyph positions, grapheme stops and selection spans across frames. The cache
key includes the exact UTF-8 line, face, physical size and base direction.
Caret movement, clipping and scrolling reuse those metrics. Editing reshapes
the changed line as a unit so contextual forms and bidi ordering stay correct.
Each window retains up to 256 lines and 64 KiB of UTF-8 keys. Sensitive fields
and lines over 4 KiB bypass retention.

Run the same Foil story with either native renderer from the Shrine root.

```sh
extras/mounts/goo/bin/petafab-gallery --page component/layout-direction
PETAFAB_TEXT_RENDERER=slug extras/mounts/goo/bin/petafab-gallery --page component/layout-direction
```

The default uses a bitmap atlas. The experimental [Slug](https://github.com/EricLengyel/Slug)
path sends unscaled quadratic outlines through GPU pointers to the Slang
fragment shader. It reuses the same shaping and hit testing. Ordinary unshaped
text, unsupported outlines and paths beyond the window's geometry budget use
the atlas. The switch affects the native prepared scene only.

To avoid system font discovery on first use, a native package can include
`NotoNaskhArabic-Regular.ttf` and `NotoSansHebrew-Regular.ttf` alongside
`goo-Sans400.ttf` in its `PETAFAB_FONT_DIR`. These additional faces are optional
and are not bundled here. The renderer still consults Fontconfig on Linux when
a packaged face is unavailable. See the [outline design](../petafab-engine/OUTLINES.md)
for the division between shaped text, reusable paths and GPU memory.

### Compare a native story

Use the same Foil catalog on both targets. A deep link initializes the [Foil session](catalog.foil) with the requested story and the matching index page for Back. For example, try `bin/petafab-gallery --page base/dock` or [Dock in WASM](http://127.0.0.1:8767/?page=base/dock). Pass `base` or `component` to start in a family.

A second window is opt-in. Run the following from the Shrine root for a native comparison.

```sh
goo=extras/mounts/goo
"$goo/scripts/bench-gpui-input/build.sh" --reference
"$goo/scripts/bench-gpui-input/build.sh" --styled-reference
"$goo/bin/petafab-gallery" --page base/dock --compare
```

For a diagnostic capture, pass `--trace FILE` to log every event and scene. For input benchmarks use `--trace-viewport FILE` to read the prepared geometry without writing frames during a drag.

The optional [Node companion](wasm/native-reference.mjs) receives the selected page and content width through a one-way pipe. Each window handles its own input. Use `--reference PATH` or `--component-reference PATH` to override the Rust binaries. `--reference-base-root` enables comparison with the upstream window-level actions. [Catalog records](gallery/component-catalog.json) map styled slugs to upstream names.

The [Base inventory](../../design/goo-gpui-base-inventory.md) lists the comparison targets. Passing the route sweep checks that a story exists and has prepared content. Visual appearance, focus, accessibility and effects need their own checks. Portions of the showcase and fixtures are adapted from Longbridge GPUI Kit under the [Apache 2.0 license](gallery/LICENSE-gpui-kit).

### Run the Foil checkbox locally

Start `extras/mounts/goo/bin/petafab-wasm` and open
[All files](http://127.0.0.1:8767/?story=files) or
[All layers](http://127.0.0.1:8767/?story=layers). On Linux, run
`extras/mounts/goo/bin/petafab-foil-checkbox` or add `--story layers`.

Click a mixed parent to select all enabled children. Uncheck a child to restore
the dash. Tab and Space use the same binding as touch and pointer input.
Each tab owns its own group. The [reducer](mixed_checkbox.foil) identifies
controls by binding ID, so labels can change without changing the action.

### Run the local browser gallery

`extras/mounts/goo/bin/petafab-wasm` builds and serves
[Goobase](http://127.0.0.1:8767/). Wisp and the Node packager export a PLAN
pin into `.check/petafab-gui/goobase-wasm/site`. Use `--serve-only` to reuse
that directory, or serve it with any static server. The `petafab-webgpu`
alias defaults to port 8765.

The gallery tries WebGPU and falls back to WebGL 2 on startup failure or
reported device loss. Append `?renderer=webgpu` or `?renderer=webgl2` to
select a backend. If Chromium’s Vulkan backend starts with a blank frame,
try [WebGL 2](http://127.0.0.1:8767/?renderer=webgl2). The
[Enki worker choice](../petafab-goo/README.md#browser-execution) is independent.

Both backends use the same scene items, 80-byte quad instances, glyph masks,
clipping and hit testing. Slang builds the shared
`examples/goo_atlas/atlas.slang` as WGSL for WebGPU and as SPIR-V for conversion
by SPIRV-Cross to GLSL ES 3.00 for WebGL 2. WebGL 2 reads each quad through
instanced vertex attributes. Set `NOGRAPHICSAPI_ROOT`, `SLANGC`, or
`SPIRV_CROSS` to override build tool discovery.

Each tab evaluates a local copy of the Foil pin. Browser JavaScript handles input, glyph rasterization and GPU submission. Text measurement can differ from desktop FreeType. Use `--port 8766` to serve a second copy.

### Verify Goobase

Run from the Shrine checkout.

```sh
engine=extras/mounts/petafab-engine
"$engine/check" foil
"$engine/check" --build gallery interaction
```

The [Base guide and interaction checks](base_tests.foil) exercise actual prepared bindings with deterministic dates and gestures. [Goo unit cases](tests.foil) also cover the plain compiler, retained list and mixed controls. [The catalog suite](catalog_tests.foil) exercises scoped sibling bindings, drafts and styled choices. [Styled interactions](styled_tests.foil) use [Foil story fixtures](styled_fixture_tests.foil) to exercise the prepared controls, including shared theme settings, editor folds, CSV chunks, nested panels and timed effects. The exported gallery checks cover Enki instance sharing, async iteration during navigation, retained projections and host input delivery. With a WebGPU-capable Chromium build, `PETAFAB_TEST_WEBGPU=1` also requires the [cross-renderer pixel check](scripts/check_webgpu_gallery.mjs).

To inspect the accessibility tree on a private Linux Wayland output, use the native renderer built with its accessibility bridge and the existing input probe. The probe supplies a seat with keyboard focus. The test checks registration, disabled actions, stable object identity, focus and disposal after leaving the story.

```sh
goo=extras/mounts/goo
bash "$goo/scripts/bench-input-probe-build.sh" .check/seat-probe
python3 "$goo/scripts/check_accessible_controls.py" .check/atspi-run \
  --probe .check/seat-probe --renderer ../NoGraphicsAPI/build-goo/examples/goo_atlas/example_goo_atlas
```

Use an unused results directory. The [presentation probes](scripts/bench-gpui-input/README.md) record actual compositor feedback. `--selection-cursor system` is the native default. `--selection-cursor surface` and `--present-mode mailbox` are optional diagnostic modes.

For published Hello Grove and Virtual Ledger sessions, use the [workspace launcher](#open-a-published-workspace-in-petafab) and the [virtual pane](#open-an-editable-virtual-pane). Those windows run the Foil workspace host inside the native renderer. The standalone catalog has a separate launcher.
