# Goo in Foil

Goo prepares layout, text and bindings in Foil. Choose a host based on the
surface you want to run.

| Goal | Entry point from the Shrine root |
| --- | --- |
| Open [Goobase](#run-goobase-from-foil) on native Linux | `extras/mounts/goo/bin/petafab-gallery` |
| Serve the same gallery in [WebAssembly](#run-the-local-browser-gallery) | `extras/mounts/goo/bin/petafab-wasm` |
| Open [Hello Grove](#open-a-published-workspace-in-petafab) in a native window | `extras/mounts/goo/bin/petafab-workspace http://127.0.0.1:8137/hello-grove` |
| Build the [two-field editor stage](../petafab-editor/README.md) | `extras/mounts/petafab-engine/dev --live editor` |
| Open the [native Field Journal](#field-journal) | `extras/mounts/goo/bin/petafab-gallery --page journal` |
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
The standalone CLI's historical differential commands (`test`, `test-gate`,
`test-layout`, `test-metrics` and `test-html`) require the old oracle checkout
at the repository root under `goo/`. The current mount ships its own
[type checks](TYPES.md) and [ordered rules](SEMANTICS.md#validation).

## Mount and production boundary

[The manifest](mount.json) exposes flat `goo_app/*` modules. Its `tests`
table names runnable suites. Imported test helpers live in `files`.
The [source packager](host/export-pin) installs all three tables,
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

A private [Foil actor](../../../src/foil/stdlib/runtime/workspace_io.foil)
per workspace or remote pane uses the HTTP foot's [transfer operation](../../../src/foil/stdlib/runtime/http_transfer.foil).
Enki parks the actor during network I/O. The host alone supplies URLs. Eden
can inspect the completion count and last status at `/io/workspace/<id>`.
Closing detaches the reply port and revokes the actor’s current and future
fetches. A disconnected client cannot undo a POST already accepted by the server.

The [native driver](host/workspace.cpp) checks published data, binds installed
row templates and places the prepared geometry. Both the workspace and
[native gallery](host/gallery.hpp) call a
resident Foil pin through the same [PLAN adapter](host/plan.c). The renderer
loads the driver directly. It receives [typed items and scroll panes](host/frame.hpp)
in memory, without a scene socket or a Python or Node host. The gallery's
Foil records use the standard library's `json` constructors. In memory these
are PLAN values. A [borrowed view](host/borrow.hpp) reads each changed record
directly into a retained item. It also reads text stops and
scroll panes. Finish all reads before calling Enki again. The collector may
move values, so re-read a rooted value after a call.

Eden HTTP, provider discovery, complex event payloads, frame metadata,
optional diagnostics and package manifests still use JSON. Treat traces as private.

The workspace decodes each published display once and keeps the source bundle
only for tracing. The gallery roots the previous normalized PLAN row and
reuses matching items. See [Goo's retention rules](../petafab-goo/README.md#follow-a-binding)
and [operate a native window from Foil](../petafab-live/README.md#attach-goobase-or-a-published-workspace).

For virtual rows, the [exporter](host/export-pin) evaluates
[`goo_stage/workspace`](../petafab-goo/workspace.foil) at build time.
The exporter compiles the reachable laws of both entry points to P6.
The [native loader](host/plan.c) installs their bytecode once.

- `drive` handles workspace commands and reflection. The [Foil editor](workspace_host.foil)
  keeps focus and sparse drafts in the workspace root. The driver supplies
  the pane slot, row index and seed for each mounted field. A batch becomes
  visible only when every pane and form edit passes. Restoring the seed
  removes the override. Retiring a pane releases its drafts and focus.
- [`advance`](workspace.foil) chooses reuse, build, wait, fetch, decode or install.
  Each mounted pane retains one outstanding read keyed by width, height and
  row bounds within its revision. Pixel offsets can change without a new
  request. A miss keeps overlapping rows drawable. On `ready`, Foil compares
  the requested key with the current viewport before decoding or installing.
  Returning to that interval can reuse the read. Only completed pages enter the cache.
  Closing releases this state. No viewport reads enter persistent history.
  Project drafts by pane slot, row index and full field identity before the
  next evaluator call.

Keep `viewport.p6`, `host.pin.json`, `workspace.so` and `plan.so` together. The driver
checks the bundle against the root embedded at build time before installing
code. Rebuild the package when changing the workspace engine, driver or
Enki revision. Publishing another application uses the same package.

### Add a workspace from an ordinary mount

Start from [Hello Grove](../hello-grove/README.md). This creates a separate
Studio Notes mount with its own route, namespace and view slots. Run from
the repository root with a fresh destination. Use the full `x/eden` launcher
for this example. The mount inherits [Explorer's Python startup hook](../explorer/host.py)
for its browser assets. The compiled Petafab workspace runs without Python.

```sh
(
    set -e
    mounts=extras/mounts
    dest="$mounts/studio-notes"
    mkdir "$dest"
    for file in mount.json mount.foil main.grove style.css; do
        sed -e 's/hello-grove/studio-notes/g' -e 's/hello_/studio_/g' \
            -e 's/Hello Grove/Studio Notes/g' -e 's/HelloNotes/StudioNotes/g' \
            -e 's/HelloReader/StudioReader/g' \
            "$mounts/hello-grove/$file" > "$dest/$file"
    done
)
x/eden --list-mounts | grep -x studio-notes
EDEN_LIBRARY=world x/eden --ephemeral --port 8137 --mount studio-notes --mount shrine-actions
```

In another terminal, run
`extras/mounts/goo/bin/petafab-workspace http://127.0.0.1:8137/studio-notes`.
Select the first note, edit its content, save and reopen the window while
the same Eden process is running. The saved value should survive reopening.
The disposable world ends when you stop Eden.

For an existing mount, connect these three parts.

1. Declare the selection, list, follow pane and editor binding in
   [Grove](../hello-grove/main.grove). A single `/current` selection connects
   the list to the reader. The view declares what saving writes.
2. Publish the Grove root and register the Foil install and HTTP entries in
   [mount.json](../hello-grove/mount.json). In [mount.foil](../hello-grove/mount.foil),
   pass the pane path, source slot and initial collection to
   `goo_workspace/endpoint`. Use that endpoint for both `goo_workspace/install`
   and `goo_workspace/request`. The [authoring tutorial](../../tutorials/grove-goo-mount.md)
   walks through the roles and bindings.
3. Give Petafab the route URL. The same Foil host handles selection, edits,
   retries, draft lifetime and page history for every mount. No story
   registration, per-app native handler or gallery rebuild is required.

The driver still validates incoming documents, binds indexed row templates
to cached native items and projects split widths, member highlights and
status text. Those last presentation choices depend on the native item
format and could move to Foil once prepared output carries them directly.
The mount's stylesheet applies to its browser shell only.

### Build the native workspace

Build the adjacent renderer and workspace driver with the same C++ ABI and
nlohmann JSON headers. Install Nix, Bash, jq, GNU coreutils and findutils,
CMake, a C++20 compiler, pkg-config, SDL3, FreeType, libxml2, libcurl and
OpenSSL. Linux also needs Vulkan and libuuid. Install HarfBuzz, FriBidi and
utf8proc before configuring the renderer for complex text.
The launcher builds missing or stale local artifacts in `.check/goo-host`.
To package them in advance, run the following from the repository root.

```sh
goo=extras/mounts/goo
gpu=$("$goo/host/renderer" --fetch)
cmake -S "$gpu" -B "$gpu/build-goo" -DCMAKE_BUILD_TYPE=Release -DNOGRAPHICSAPI_BUILD_EXAMPLES=ON
cmake --build "$gpu/build-goo" --target example_goo_atlas
"$goo/host/build-workspace"
"$goo/host/export-pin" --test goo_app/workspace_tests
```

The [renderer pin](host/renderer) is shared by native and WASM gallery
builds. Use Git 2.49 or newer for `--fetch`. It clones into a missing
`../NoGraphicsAPI` and checks the revision of an existing checkout.
For a separate checkout, export `PETAFAB_ROOT` before running these
commands. This also allows development against a different revision.
Run `"$goo/host/renderer" --check` to compare it with the pin.
Pass `-DNOGRAPHICSAPI_SLANGC=/absolute/path/to/slangc` to CMake if needed.

The pinned gallery target currently builds on Linux. To try the experimental
macOS port, point `PETAFAB_ROOT` at a renderer checkout with
`examples/goo_atlas/sdl3_surface.hpp`. Use macOS 26+, Xcode's Metal 4
toolchain and Slang 2026.18.2 or newer. The single SDL window passes its
Metal layer to the device. Smoke-test with
`"$gpu/build-goo/examples/goo_atlas/example_goo_atlas" --self-test`
before launching the gallery. Shared-device `--second`, the Wayland timing
probe and the Linux desktop notification and export helpers are Linux-only.
The browser gallery is the mobile target. Native phone packaging and device
validation are still outstanding.

The [development launchers](host/native) use the [same mount traversal](host/mount-files)
as the exporter. The [input fingerprint](host/inputs) covers declared modules,
Grove files, compiler and runtime sources, native headers and assets. A changed
dependency with an older timestamp still rebuilds the package. Touching an
unchanged file leaves the cache valid. Geometry and the native profiler use
the same check. An explicit `GOO_HOST_BUILD` skips source discovery entirely.

The workspace and standalone gallery builds share Wisp snapshots in
`.check/goo-publications`. Set `GOO_EXPORT_CACHE` to a private directory to
relocate them, or to `0` to test a cold export. A cold export still uses
installed Nix dependencies. Keep these executable caches local to a
trusted checkout.

- [Publication](host/publish.rvr) reuses the parsed Rex of byte-identical
  files. Shrine's `prepare-fresh` checks owners, imports and affected modules.
  The gallery retains projected Grove models against the projector and model source.
- [Staging](host/stage-publication) skips the planner when all selected
  sources match. Changing Wisp, the compiler or trusted library invalidates
  the foundation. Refreshes use a private copy under a per-target lock.
  An arena over twice its cold size is rebuilt at the next export.
- [Packing](host/pack.c) reuses bytecode for identical law pins from the
  previous bundle under the same packer and runtime. It traverses the
  current roots each time so unused laws drop out.

Feet, hands and overlays can share compiled code. Live grants, external
responses and session state stay outside this cache.

To use the same publication for a browser build, pass the completed native
package as the second argument to `wasm/build-gallery`. The build copies the
portable pins and generated display, text and shader inputs and compiles the
matching WASM evaluator. A one-argument invocation publishes from source.
See [the paired sweep](#compare-native-and-wasm-preparation) for both commands.

[The gallery packer](host/pack.c) compiles the exported Foil program's reachable
laws to P6 during the build. Native and WASM use the [same loader](host/gallery.h).
Each checks the package against a build-time root before attaching bytecode.
Reflection still sees the original public pin. Set `PL_CODE_STATS=1` on native
to check the entry and attached law count. An explicit native `--site DIRECTORY`
uses that site's portable `wasm/checkbox.pin.json` with interpreted execution.

[One Enki revision](../../../nix/enki.nix) from [flake.lock](../../../flake.lock)
supplies Wisp, native sessions, WASM and the actor benchmarks. To test local
Enki changes, set `ENKI_ROOT` to the absolute path of a compatible checkout
and rebuild the packages.

Use `nix build --impure -f extras/mounts/goo/host/session.nix evaluator`
for native PLAN evaluation without the actor host. The default session
also links the resident services for live workspaces. Both read the same
P6 packages. Enki owns the Silo decoder and asynchronous resources.

Set `GOO_HOST_BUILD` to a trusted prebuilt directory containing
`workspace.so`, `plan.so`, `host.pin.json` (workspace), `gallery.p6` (native
gallery) and `image/`. Rebuild both the driver and renderer after
changes to their shared `shrine/scene_items.hpp` interface. Keep the pinned font files
and the Explorer profile alongside the mount. The prebuilt launcher uses Bash
and the native renderer. With `--perf-report FILE`, a clean workspace run
should have zero requests and bytes under `ipc`.

The [Foil cases](workspace_tests.foil) exercise the host and its reducers.
The [native regression fixture](scripts/check_workspace.py) supplies a local HTTP
endpoint and opens the production window directly, without a compositor.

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
and hit flag. The Foil reducer returns typed state and errors directly.
The reducer promotes a hit and recycles the least recently used slot on a
miss once all four slots are occupied. A failed fetch never commits that move.
The driver retains
four immutable prepared windows and applies the current offset, clip and
draft at projection time. Only the focused field can still accept edits
after leaving the mounted range.

Use `--page-report FILE` for the [in-process preparation timings](PORTABLE.md)
and `--perf-report FILE` for [renderer measurements](PLATFORMS.md).
The [preparation benchmark](scripts/bench_virtual_prepare.py) publishes its
[workload and cache expectations](workspace_tests.foil) from Foil and drives
the native window ABI. The harness records both placement time and total
window time, excluding GPU submission and presentation.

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

## Build an animated column

[Petafab Editor](../petafab-editor/README.md) runs the two-field demo as a Foil stage.
Build once, then use [the native shell](../petafab-engine/README.md) or open the browser preview.

```sh
extras/mounts/petafab-editor/build
extras/mounts/petafab-engine/dev .check/petafab-editor
```

Type one character at the end of **Source** to wrap the line. Click **Result**
while it moves, or press Backspace mid-wrap. Picking uses the last displayed
position. A reversal starts at the current position on the pinned curve.
The [editor tests](../petafab-editor/tests.foil) check these endpoints. The
[column oracle](prepared_tests.foil) compares a single displacement with all
384 sibling positions from full Goo layout in both directions.

A custom mount can depend on `petafab-editor` and expose its own factory.
Supply two distinct field IDs, an initial focus index, the maximum column
width in CSS pixels, a pinned transition and an update function. Delegate to
`editor/update` to keep the standard input, selection, IME and undo behavior.

```foil
- petafab_editor/program

+ notes
  + program
    \ ignored=nat
    ^ {\ str str str str str str str str str}json
    = seed (goo_gui/model [(goo_gui/text_field "title" "Draft") (goo_gui/text_field "body" "First line")] 0)
      motion (goo_motion/transition 100000000 (pin goo_motion/cubic_out))
      app (editor/application seed 224 motion editor/update)
    | editor/dispatch editor/style app
```

Publish with `PETAFAB_TYPE=1 extras/mounts/petafab-engine/build MOUNT MODULE notes/program OUTPUT --factory`.
The stage presents two fields. Larger columns can use `goo_gui/column` directly
and arrange their prepared nodes in a Goo surface.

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

On Linux, add `--second PAGE` to open a second native Goo window in the same process.
Try editing two copies of the same story, undo in one, then close either window.

```sh
extras/mounts/goo/bin/petafab-gallery --page component/textarea --second component/textarea
extras/mounts/goo/bin/petafab-gallery --second base/text-view --present-mode mailbox
```

The windows share a Vulkan device, queue, pipeline and samplers. Each owns its
swapchain, frame slots, glyph atlas, input focus and [Enki session](host/plan.hpp).
The event loop wakes for the earliest deadline across both windows. A slow
Foil call can still delay the other window. On Wayland, `--second` prefers
mailbox presentation so newer frames can replace pending ones. Use
`--present-mode fifo` to request ordered presentation instead.
With `--perf-report FILE`, `--trace FILE` or `--trace-viewport FILE`, the second
window writes `FILE.second`. An optional reference follows the first window.
Rebuild `example_goo_atlas` in the adjacent
NoGraphicsAPI checkout when upgrading from the single-window driver.

Open **All files** and choose **Inspect** to edit a color on a real prepared item. Compare the two views, apply the change and try the checkbox again. [Save or reuse the variant from Foil](../petafab-goo/README.md#inspect-and-reuse-a-variant).

Browse Base, Styled and Examples. Search by name or route, filter by collection, or pick a category such as Forms or Overlays. On narrow screens the category picker sits above the results. Ctrl+K (⌘K on macOS) focuses search from a component. Return opens the first match. The index supports the scroll wheel, touch and paging. Back returns to the same part of the list.

The [Foil registry](catalog_runtime.foil) supplies state, layout, input bindings and effects to both targets. Use [typed components](../petafab-goo/README.md#typed-components) directly or look up a gallery entry with [`goo_library/resolve`](component_library.foil). Each mount owns its state and scopes its bindings and parts. The [component tests](component_tests.foil) mount the same checkbox group twice, tint one copy and dispatch an action to that copy alone.

### Effects

Open **Examples → Effects** or launch `bin/petafab-gallery --page effects`.
Aurora uses one [Foil color function](../goo-paint/aurora.foil) for the selectable
word, the Animate button and the background. Drag across Prism to select
letters. Animate advances the phase and Angle takes manual control.
Switch to a gradient or drag Blur to zero to reveal the clipped stripes.
See [publishing a color function](../goo-paint/README.md#publish-a-color-function).
Rebuild both the atlas renderer and the Foil package after changing the
display format. Browser builds also need the matching text WASM and shaders.

#### Edit Aurora live

On Linux, run `extras/mounts/goo/bin/petafab-gallery --paint-repl` from the
Shrine root. Select some letters in Prism. When the terminal prints
`Shader ready`, try these Eden expressions one at a time.

```foil
(shared/discover eden)
(live/paint eden (\ p=goo_shader/pixel p.a))
(live/paint eden (\ p=goo_shader/pixel (goo_shader/mix p.c p.b p.x)))
(shared/read eden "/shaders/aurora")
(live/reset eden live/ink)
```

The first edit paints the word, Animate button and backdrop mint. The
second blends pink into violet. Reset restores the original wave. Selection,
phase and camera state survive the swap. An accepted edit returns 202.
Wait for `installed` or read the binding to confirm installation.
Use trusted local shaders only. See [live replacement](../render/README.md#live-shader-replacement)
for the contract, diagnostics and compute example. The ordinary native
`--eden` gallery also exposes the shader.

#### Mirror Aurora to WebGPU

Run these in separate terminals from the Shrine checkout. Start the site
first so the output directory exists. Use a private development build.

```sh
extras/mounts/goo/bin/petafab-wasm --site .check/preview --shaders
```

```sh
PETAFAB_WEBGPU_DIR="$PWD/.check/preview" extras/mounts/goo/bin/petafab-gallery --paint-repl
```

Open [the Effects page](http://127.0.0.1:8767/?page=effects&renderer=webgpu&live-shaders)
and enter the same expressions in the native terminal. The worker emits
`paints.frag.wgsl` after native acceptance. The loopback server signals the
browser on atomic replacement. WebGPU builds the new pipeline asynchronously
against the resident layout and redraws the current scene. A browser failure
keeps the last working pipeline. The canvas exposes `data-shader-error` and
a local `data-shader-revision` counter. Eden reports native installation,
which can precede browser acceptance. The preview serves no write endpoint.

This bridge covers the gallery atlas fragment stage. It requires the local
Slang host. Standalone WASM builds, WebGL and unrelated native scene passes
do not participate in the preview.

### Material Lab

[Material Lab](materials.foil) puts a single finish on a button and a selectable
word. Drag over the letters and copy, choose a swatch, or press **Sweep light**.
The four sliders set the type size, button height, texture repeat distance and
light angle. Turning the light manually ends the sweep.

The prism shader needs no files. To use the three scanned materials, point
[the packer](bin/petafab-materials) at the extracted Poliigon 7174, Pennyround
001 and 7856 folders, in that order. It needs ImageMagick 7. The default
output is a local cache under `.check/goo-materials`.

```sh
goo=extras/mounts/goo
"$goo/bin/petafab-materials" "/path/to/steel" "/path/to/penny" "/path/to/concrete"
cmake --build ../NoGraphicsAPI/build-goo --target example_goo_atlas
"$goo/bin/petafab-gallery" --page materials
PETAFAB_MATERIAL_DIR="$PWD/.check/goo-materials" \
  "$goo/bin/petafab-wasm" --site .check/material-web --port 8776
```

Open [the web story](http://127.0.0.1:8776/?page=materials). Setting
`PETAFAB_MATERIAL_DIR` for the web build copies the packed textures into
the static site. Keep that directory private. Without a texture, a control
uses its ordinary fill or ink.

Append `(goo_material/paint "pbr-steel" 320 45 0 .false)` to the properties
of an item with a fill. Use `.true` for glyph ink. The numbers give the
repeat distance in logical pixels, light angle in degrees, and sweep period
in milliseconds (zero for static lighting). The shader samples both planes of
one RGBA8 texture at the screen pixel footprint. One plane stores sRGB color
and ambient occlusion. The other stores tangent normal XY, roughness and
metalness. The four resolutions range from 512 to 64 texels per repeat.
Penny tile uses inverted gloss and zero metalness. The renderer shades the
glyph masks after layout, leaving selection, copy and caret stops intact.
For large display type, glyphs above 96 physical pixels share masks in
64-pixel increments up to 448 pixels. The renderer scales the mask to the
requested size and keeps the texture repeat distance independent of type size.

### Memory

Open **Examples → Memory** alongside a model in the same native application.

```sh
extras/mounts/goo/bin/petafab-gallery --eden --page studio --second memory
```

With no terminal, use `--share-models` instead of `--eden`. The inspector
samples the shared model runtime, including its own observer actor. The
gallery's separate rendering session and process RSS are outside this scope.
The two plots show the latest 32 samples, each scaled to its own peak.
Amber marks a change in the GC1 evacuation or GC2 collection count.
The allocation rate uses shared allocation bytes and elapsed time between
replies. **Paused** stops automatic samples. **Sample** takes one reading.
**Set baseline** compares heap, shared store and GPU bytes to that reading.

Pick an actor, including **Inspector**, and choose **Trace** for an
on-demand GC2 collection. The ownership breakdown stays at that cut until
you trace again. **Trim heap** asks that actor to run GC1 and shows the
decrease in used heap bytes. **Release GPU** becomes available for an idle
bank only. The owner checks generation, revision, views and completion
again before freeing anything. Reopening the model uploads it from the
retained host copy. See [memory ownership](../actors/README.md#trace-retention-and-trim-scratch)
for the Eden queries and counting rules.

### Terrain Studio

Run the native gallery with the companion NoGraphicsAPI checkout. Its
`build-goo` configuration supplies the Slang compiler and Vulkan headers.

```sh
cmake --build ../NoGraphicsAPI/build-goo --target example_goo_atlas
extras/mounts/goo/bin/petafab-gallery --page studio
```

Drag vertically on the terrain to sculpt. Choose **Orbit** for horizontal
camera rotation. The inspector follows the picked vertex. **Height Y** edits
that one point, while **Brush radius** controls the next stroke. A radius of
zero moves one point. **Undo** restores the last committed edit.
Try **Stats** during a large stroke to see the
overlay change while the geometry worker is busy.

For two independent cameras on the same editable model, run

```sh
extras/mounts/goo/bin/petafab-gallery --page studio --second studio --share-models
```

Sculpt in either window. Each view keeps its own camera and selection.
Brush settings, material and undo history are shared. Orbit can continue
while a wide stroke commits. Close either window, edit the survivor and
press **Ctrl+N** to reopen the second route at the latest revision.
The gallery supports two simultaneous windows and exits when both close.
Omit `--share-models` to keep edits private to each window.

Choose **Bunny** to sculpt the same local `bunny.mesh` used by
[Bunny Market](#bunny-market). The packing command below creates it from a
binary STL. If the asset is missing, the terrain remains editable. Each
model stays resident for the lifetime of its owning window or shared
application. Sculpting leaves the source file untouched.

[The story](studio.foil) chooses a mesh key and emits commands from Goo
events. Each key mounts a [Foil viewport](../geometry/viewport.foil) on
first use. Its inspector, sliders and [live Eden controls](../geometry/README.md#edit-the-mounted-terrain-from-eden)
share one sculpt session. The story token carries the visible fields and
local preferences. Mesh pages stay in Enki. The [native adapter](host/sculpt/mesh.cpp)
passes the draw to the window's GPU device. The browser gallery does not
implement this capability.

The shared application opens one `viewport.p6` bundle, store, scheduler
and pool of four Enki workers. Each name addresses one serial Foil actor.
A view owns its lens and borrows the model. Dropping the last view keeps
that model alive until application shutdown. The [checkpoint helper](../geometry/README.md#checkpoint-a-serial-actor)
keeps committed versions in the store and temporary gestures on the working
heap. A wide release prepares its inverse while other actors can run.
Picking and previewing wait for their own replies. Opening a model, finishing
a wide brush and receiving an Eden edit wake SDL through one application
mailbox. Loading the bundle and reading a local asset remain synchronous.

To start a local Eden prompt in that same application, run

```sh
extras/mounts/goo/bin/petafab-gallery --page studio --second studio --eden
```

`--eden` implies `--share-models`. It builds a separate development package
in `.check/goo-host-eden`. At `eden>` use one Foil expression per line.

```foil
(shared/discover eden)
(shared/read eden "terrain")
(shared/edit eden (shared/read eden "terrain") "height" 380)
(shared/inspect eden "terrain")
```

Both windows should show the edit. For headless use, run
`(cd .check/goo-host-eden && ./mesh-check --repl)` after the development
build. This starts its own application with two mounted actors and zero
views. See [runtime ownership and guards](../actors/README.md#shared-native-runtime).

Run `GOO_TEST_ACTOR=1 extras/mounts/goo/host/build-workspace` to exercise
the native mailbox and SDL wake path during a build. The check needs no
display. It verifies camera isolation, exact vertex restoration after wide
and single-point edits, late attachment, missed revisions and closing
while another stroke is committing. Add `PETAFAB_ORBIT_STRESS=1` to sample
camera preparation at 240 Hz during 32 wide releases. Add `GOO_EDEN=1`
to include the live expression, terminal, guarded edit and GC checks.
See [the stroke trace](../geometry/README.md#edit-the-mounted-terrain-from-eden)
to compare the worker and GUI timelines.

### Bunny Market

[Bunny Market](market.foil) puts an indexed 3D draw between ordinary Goo items.
The example includes an illustrated poster. To use your own binary STL, build
the adjacent NoGraphicsAPI checkout with its Goo model renderer and run

```sh
goo=extras/mounts/goo
cmake --build ../NoGraphicsAPI/build-goo --target example_goo_atlas
"$goo/bin/petafab-sculpt" --pack /path/to/model.stl bunny
"$goo/bin/petafab-gallery" --page market
```

Drag horizontally or focus the rabbit and use the arrow keys. Home restores
the initial pose. **Spin** starts a turntable and **Reset** returns to the
manual angle. **Foil it!** changes the surface and backdrop. Choose a coating
and quantity, add to the bag, then remove a piece or keep shopping. The bag
is local to this gallery session. There is no checkout or payment service.

For a browser build with the same mesh, use a fresh output directory. Only
include a model you intend to serve. The web build reads the exported Slang
beside the pack and copies the named mesh into the static site.

```sh
PETAFAB_WEB_MODEL="$PWD/.check/goo-sculpt/bunny.mesh" \
  extras/mounts/goo/bin/petafab-wasm --site .check/bunny-web --port 8775
```

Open [the shop](http://127.0.0.1:8775/?page=market). Without the pack,
the poster replaces the 3D draw and does not orbit or change material.
See [geometry packs](../geometry/README.md#embed-an-stl-in-a-goo-scene)
for the item contract and resource lifetime.

### Gallery typography

Import `goo_app/typography` to [measure and wrap labels](typography.foil).
Pass the painted face and pixel size to `goo_type/measure` and
`goo_type/wrap_face`. The shortcuts `width` and `wrap` use Sans400.
Advances accumulate in font units until the line break or final placement.
[The font set](font_set.foil) orders the primary faces and Unicode fallbacks
for native and WASM. `goo_type/lookup 1488` returns fallback slot 2 and a raw
advance of 588 for Hebrew alef. A zero slot means missing. A zero advance
can instead mean a covered combining mark. [Regenerate the nominal
metrics](fonts/README.md) when changing the font pack. Use the editor's
shaping services for grapheme clusters and context-sensitive advances.
For a control with a fixed height, `goo_type/baseline` returns the baseline
offset from its top using the Inter cap height.

Use `goo_type/centered face label size bounds` for a single caption, or
`goo_form/command` for a standard 12 px action with its own binding.
Both use the advance of the painted face and preserve the full hit box.
Keep `goo_form/press` for leading labels with a separate icon or accessory.

For a row of controls, assign tracks before placing the text. In
[Stepper](styled_jz_stepper.foil), each indicator and its wrapped caption
share a track center. The connector spans the gap between two indicators.
In [Description List](styled_summaries.foil), `goo_type/measure_lines`
measures both cells before either is placed. Use `goo_type/paint_lines`
to draw those lines at their final origin without wrapping them again.
When drawing a card, measure from the same caption edge used for placement.
[Bubble](styled_bubble.foil) adds the bottom padding after its final child.

The gallery uses the pinned profile for printable ASCII and the bundled
Inter fallback for common punctuation. It also knows the advances of the
bundled reaction symbols. Other fallback widths are estimates. Use the
[shaped text path](#native-shaped-text) when glyph clusters or direction
affect placement. The ASCII profile contract stays unchanged.

For editable paragraphs, pass `"textarea"` to `goo_field/editor`. The native
driver selects its multiline layout from the item kind. Set `documentNoWrap`
to preserve explicit line breaks with horizontal scrolling.

### Render a mounted Grove collection

Grove owns the shared records and admits operations on them. A consumer
owns its draft, selection, page cursor and camera. Keep the resulting
paint and GPU allocations local to the view. Moving the camera does not
require another resource read.

Import `goo_app/resource` and read at the observation boundary. For a
[desk](../../../src/grove/fixtures/chat_desk.grove) with a room mounted
under it, the first two pages are

```foil
= read (goo_resource/read desk.snoc('room) ['messages] ./none)
  first (read ./none 32 state)
  next (read first.page.last_key 32 state)
```

Only advance when `first.page.has_more` is true. The cursor is exclusive.
The first `./none` preserves the collection's declared order. The read uses
the current Shrine principal and preserves Grove's observation status.
Refresh on authority changes too. Pass an empty or revoked result through
preparation so old rows leave the view.

Use `goo_resource/collection name measure arrange` as a retained section.
It passes individual entries and available width to `measure`. The row key
includes the canonical resource, its occurrence and the entry path. A row
survives a reorder while its version and width constraints remain valid.
The parent arranges rows in the current page order. A consumer that already
has a Grove page can use `goo_resource/project` directly.

For writes, declare a `group(remote = desk.history, stencil = send, ...)`
in Grove. Publication resolves `send` against the imported interface.
[Action discovery](../shrine-actions/actions.foil) and
[Goo invocation](../../../src/foil/stdlib/runtime/goo/runtime.foil) both
resolve the current authorized callable. Supply a stable invocation ID
for retries. Grove checks the arguments, admission and receipt. The
mounted records remain read-only. Editing an existing scene would need
an explicit operation with its own conflict rules.

See the [retained page test](resource_tests.foil) and
[action and revocation tests](../shrine-actions/tests.foil) for complete
examples with a provider and a consumer.

### Reduce a Grove record

Declare the role, inherited fields, initial values and inspector permissions
in [Grove](models.grove). A record reducer receives the effective `myth` for
one event. Read the slots needed for that branch and return the record with
only those edits. The inspector resolves its local changes through Shrine's
[`/o` lens](models.foil) and restores masked base values after the reducer
runs. An ordinary typed field grants no inspector permissions.

A role selects its [Grove codecs](../codecs/value_codecs.grove). Read
with [the compact readers](../../../src/foil/stdlib/runtime/grove/fields.foil)
`card.field_text(slot)`, `card.field_nat(slot 0)` or `card.field_flag(slot .false)`.
Use `card.field_value(slot)` for the optional raw pail. Missing or foreign
values return the requested fallback, or empty text for a text read.
These laws share one lookup into the large base unit. The
[observation pass](../../../src/reaver/foil-observe.rvr) recognizes them by
module, name and arity.
Choose the codec on the declaring role. For example, the slider uses
`drag` as a flag and Tabs uses it as a numeric width preset. Keep text
for drafts, formatted values and fields where empty differs from zero.
Named checkpoints read the stored spelling using the destination codec.
For read/write access use a
[Grove field](../../../src/foil/stdlib/runtime/grove/access.foil).

| Role type | Record value | Field |
| --- | --- | --- |
| `text` | `pails/t` | `grove_access/text` |
| `natural` | `pails/n` | `grove_access/number` |
| `boolean` | `pails/b` | `grove_access/flag` |
| `naturals` | `pails/ns` | `grove_access/numbers` |

For example, the following Foil clears an open menu and advances the scroll
offset without decoding the rest of a table.

```foil
  + advance
    \ card=myth pixels=nat
    ^ myth
    = y (grove_access/number '/gov/goo/models/scrollY)
      menu (grove_access/text '/gov/goo/models/menu)
    | grove_access/edit card [menu.change("") y.change((add y.get(card) pixels))]
```

Use `y.set(value card)` for a single write. Changes in a batch apply in
order. The last write wins when two target the same slot. A field can
also use a generated Grove role's typed `extract` and `put` functions.
`through` composes a reader and writer with an existing field. A failed
read uses the field's fallback without changing the record. Use
`separated` only for values that cannot contain the separator. Use
`goo_models/bank` for nested, length-prefixed strings.

For `numbers`, pass an empty default row for arbitrary lengths. A nonempty
default defines a fixed length. Writing the default stores the empty row.
A missing or differently sized bank reads back as the default. Use the
declared codec when writing. The projection reader checks the brand but
does not check which role owns a slot. The seed supplies the brand when
replaying earlier decimal and delimited values from a checkpoint.

### Retain a field projection

The standard slot readers and Grove fields share `myth/lookup`. It
compares whole paths, including each segment's brand. It follows the
ordered tree down to a small subtree and checks at most 16 keys there
without comparing their order. This needs no secondary index. The
ordinary `mop/get` still works on the same record.

Use `grove_access/retain` to reuse a field's interpretation, or
`grove_access/project` to reuse a calculation on that interpretation.
The following Foil retains a table's measured column widths.

```foil
    = held (grove_access/project[row[nat] goo_stocks/measures]
              goo_stocks/widths goo_stocks/measure card)
      next held.refresh(edited)
    | next.value.left
```

Keep the projection with the mounted component and pass the effective
record to `refresh`. A single-pail decoder can reuse its result on unrelated
edits. A custom `set_extract` reader can inspect any slot, so the projection
runs it on each refresh, including through a codec. Use `derived` for
selective multi-slot invalidation. Construct a new projection if the reader,
fallback or captured parameters change.

[Data Table](styled_stocks.foil) retains measurements, option flags and
column order independently. Even when a selection changes and the cell
painter needs replacing, these projections can survive. Rank lookup uses
the numeric row directly. [Combobox](styled_combobox.foil) keeps its
offset and reveal flag typed and reads just the open slot for popup
visibility.

The resident catalog also keeps the text encoding of changed numeric rows
in its private frame. Scrolling after sorting can then reuse the rank
string. The reader depends only on the slot and its pail. Each checkpoint
rebuilds the set of live projections, so reverting the last change drops
the cached spelling. A cold encode starts empty and produces the same
token. Serialization and UI state have separate lifetimes.

The portable and resident entry points share a single immutable catalog
pin. Each mounted window owns its own session, projections and overrides.

### Retained input

[Styled Input](styled_inputs.foil) gives each of its 31 fields a slot in
[the Grove model](models.grove). The `component_input` tree supplies initial
values. An edit writes the field and focus into the current `myth`. An email
edit also updates the disabled mirror. Clearing a nonempty default writes
an explicit empty string. Moving through the size menu updates its cursor
independently of the chosen size.

Use `goo_catalog/record_page` when paint depends on both dimensions,
`record_line` when it ignores height, and `record_popup` to consume height
only while an overlay is visible. Pass the painter as
`(derived/capture[goo_retain/painter] draw)`. The same function paints
the full reference and supplies the retained program's model reads.
`goo_retain/record_responsive` reuses measurements until a section's inputs
or width constraints change. Input binds each section's field paths at
publication. Its focused caption and size menu have separate dependencies.
For [Textarea](styled_jz_textarea.foil) and [Questionnaire](styled_jz_questionnaire.foil),
`measured_call` infers the paths from the section's measurement function.
For a dynamic collection like Input, `watched` takes the field paths from
the controls themselves. A shared field can affect several sections. If a
new measurement at the same width produces equal content and constraints,
the section keeps its existing child and revision. Use `measured` for a
custom equivalence rule.
`grove_access/watch` indexes those paths once. It compares the previous and
current immutable records, skipping equal subtrees. A change wakes each
interested reader once. Leave the watch empty for a dynamic dependency
such as the focused caption. Changes to the record's key set or tree shape
force a full read. Width validity still applies when no field changed.

Treat the session token as opaque. [The checkpoint](models.foil) stores
the story ID and changed slot paths relative to the published seed.
Saving skips unchanged branches of the persistent record. Replaying a
checkpoint looks up the slots by name and rejects unknown fields.
The inspector's whole-state fork uses the same path/value pairs and includes
explicit empty values. Reordering role declarations leaves both kinds of
checkpoint readable. A legacy positional `catalog:+` session opens at the
initial state. Save a named `catalog:@` checkpoint with the previous build
before upgrading if you need to carry an old session forward.

Keep edits on the supplied record so other fields survive. A leaf that operates on a
single text value can still use `line` or `page`. At publication
`bind_story` resolves the role's sole field and rejects compound roles on
that path. A retained event handler must match both its owner and its
observed record. Changing a slot through the inspector therefore invalidates
a stale handler even when the viewport is unchanged.

For nested payloads such as message bodies and undo history,
`goo_form/pack` prefixes a sequence of netstrings with `~`. Lengths count UTF-8
bytes. Each enclosing form can skip a nested document by length without
escaping the document again. `goo_form/strings` also reads earlier JSON arrays.
Use `goo_form/unpack` with defaults when a component has a fixed number of fields.

The story sets `inputPatch` on fields whose edits can
often reuse the current layout. The native gallery asks for `input-patch`.
[The catalog](catalog.foil) runs the ordinary `input` reducer once. A callback
registered with `goo_catalog/record_patch` receives the previous record,
the new record and the binding ID. It can return one `changes` array containing
`{id, value}` for inputs and `{id, text}` for single-line captions. Include
every dependent item. The renderer only applies those writes.

Return an empty row whenever an edit needs new geometry, bindings
or other effects. The catalog then prepares the whole scene from the same
new state. Showing or removing a clear button takes this path. Inspection,
saved paint variants and ordinary browser input also use full preparation.
[Catalog tests](catalog_tests.foil) compare both transitions.

### Retained search and scroll

The gallery token stores changed story slots and restores untouched defaults
from the pin. A pane can declare an inclusive `preparedFrom` to `preparedTo`
scroll range. Within that range the native host moves the prepared children
and hit regions together. Crossing a boundary requests a new window from Foil.
Before a semantic action the host sends the latest absolute offset to Foil.
For simple hover effects, Foil can supply colors or a `hoverText` map keyed
by hit ID. Controls with semantic hover still go through their reducer.

Use [`goo_pane/around`](base_pane.foil) to bound the extra content and
`covers` to include every row that can enter the clip. Publish that interval
with `prepared` only while translation preserves the whole interaction.
Keep fixed paint, such as [Theme's checkerboard](styled_theme.foil), outside
the moving pane. For a scroll thumb, `stationary` narrows the interval to
offsets that produce the same pixel position. For variable heights,
[Message History](message_history.foil) gets the bounds from the first
and last loaded rows.

When the visible range label or selection changes, keep processing scroll
events in Foil. Use `goo_pane/project` to place retained children from a
local origin. The [virtual grid](styled_jz_virtual.foil) reuses overlapping
rows and subtracts the offset before sending coordinates to the GPU.

[List](styled_jz_list.foil) keeps its section layout until the query, row
count or drag order changes. It binary-searches the line bounds and reuses
overlapping rows with `goo_retain/window`. Two extra row heights on either
side let the host move the viewport between preparations. Lazy loading
uses the exact offset so its prefetch trigger still runs. Use
`goo_pane/absolute` for the full projection of a translated group so
fractional label baselines move with the controls.

At publication, [Foil](catalog_scene.foil) prepares each card once, folds its
search terms and indexes their bytes by card number. A query checks only the
candidates for its first byte. The [resident frame](../petafab-goo/catalog.foil)
holds the ordered matches across scrolls and resizes. Visible cards reuse
local paint with a shared clip and two horizontal offsets. Search, wheel,
Return and Back update one session token on both targets.
The [browser adapter](../petafab-goo/README.md#browser-execution) forwards
events to the chosen Enki host in order. Compare the retained output to
independent pin calls with
`node extras/mounts/goo/wasm/test-retained-filter.mjs SITE`.

### Resolve service dependencies

A mount can use [provision/resolve](../../../src/foil/stdlib/runtime/provision.foil)
without a renderer. Pass typed requirements and the host's advertised
addresses. Each slot picks the first available choice in declaration order.

```foil
(provision/resolve
  [(provision/need '/io/execution ["shared" "local"] .true)
   (provision/need '/io/assets ["bundle" "local" "grove"] .false)]
  ["/io/execution/local"])
```

This selects local execution. Assets remain unbound and optional. Check
`plan.missing` before starting work. Resolution grants no permissions.

Combine independently declared requirements with
`(provision/compose [viewport controls])`. Resolution also combines repeated
slots in a flat declaration. Required consumers must agree on one provider.
Optional preferences are pooled in order when there is no requirement.
`(provision/report plan)` exposes the selected addresses and unmet needs.

For a Goo service, add a `provision/contract` to the [declarations](devices.foil)
and name it in the capability request. Declarations with the same name
compose. An explicit empty declaration succeeds. An unknown name fails
with `unknown contract`. The native driver resolves the contract on first
attachment and drops the report when the page closes.
[Mesh](../goo-paint/viewport.foil) requires indexed drawing, execution
and shaders. A packed mesh also requires an asset source. [Memory](memory.foil)
requires the actor observer.

The Apple gallery resolves visible drawing requirements through this
projection too. A read-only `model` needs a model pipeline and an asset source.
It opens the same file as an editable mesh without a private working heap.
`paint` requires the published Slang library, `backdrop` needs a snapshot
of earlier draws, and `surface` requires sampling and an asset source.
A missing or malformed model fails its binding. A bitmap with the same
name cannot satisfy it. See the [Metal checks](../petafab-engine/README.md#goobase-on-the-same-phone).

A host advertises only implementations wired
to that service. The WASM gallery has neither live service.

On a paired gallery in Eden, compare the host inventory and the mounted
bindings. Reopen the document after navigating or loading an asset.

```foil
(surface/providers (surface/open "goo_stage/program"))
(surface/capabilities (surface/open "goo_stage/program"))
```

A missing requirement gives `missing` and the unsatisfied addresses.
A selected mesh moves from `resolved` through `loading` to `active` or
`failed`. For example, the local file provider can exist while a requested
mesh file is absent. Terrain Studio keeps that failure visible in the
report when it falls back to procedural terrain.

### Request a platform capability

Use `goo_paint/request "clock-date" "today"` in the component effects to
ask the host for a local date. The prepared surface contains a single
`capability` record with `kind` and `binding`. The reducer receives that
kind, the same binding and the answer as a string. Clear the request on
receipt or advance to the next one.

The host samples once on demand. [Foil](devices.foil) resolves the chain
against one Grove record, so the date and time agree even at midnight.
An empty binding, unknown kind or repeated read ends the chain. Reading
notification availability grants no permission to send.

| Window-local address | Input | Value |
| --- | --- | --- |
| `/io/window/platform` | `platform` | native or web |
| `/io/notifications/available` | `notification-capability` | true or false |
| `/io/clock/date` | `clock-date` | local YYYY-MM-DD |
| `/io/clock/time` | `clock-time` | local HH:MM:SS |
| `/io/display/reducedMotion` | `watchMotionPreference` | last observed preference, initially false |

From [Eden](../petafab-live/README.md#inspect-a-component), open a story
such as Questionnaire and use the gallery handle from `(surface/list 0)`
in place of `"goo_stage/program"` when more than one window is attached.

```foil
(surface/devices (surface/open "goo_stage/program"))
(surface/device (surface/open "goo_stage/program") '/io/display/reducedMotion)
(surface/invoke (surface/action (surface/open "goo_stage/program") "catalog/inspect" "activate") "")
(surface/invoke (surface/action (surface/open "goo_stage/program") "catalog/paint/motion" "activate") "")
```

Read again to compare `source` (host), `value` (effective) and `owner`
(`/host` or `/local`). **Inspect → Motion** uses Shrine’s `/o` lens to
request reduced motion in just this window. Repeat both actions with fresh
tickets to restore the system setting. A local choice can never force
animation against the system preference. The other slots are read-only.

### Deliver a one-shot effect

Declare the effect in the Foil response. [The device module](devices.foil)
marks transient keys for both hosts to consume once. Repainting retained
items cannot replay a notification or export.

Attach a [chunk producer](styled_stocks.foil) with `goo_catalog/exporter`.
The producer binds the effective Grove model to a function from chunk
index to text. The portable `file-chunk` projection uses that same function.
The native export foot captures the token on activation and binds it once
after destination selection. Its private heap shares the window's compiled
package. Navigation leaves the export unchanged. A second request while
busy is declined. Closing cancels pending work. Only a completed temporary
file replaces the destination.
See [Eden job counters](../actors/README.md#shared-native-runtime).

### Window interaction

[Interaction](interaction.foil) owns the state transition. A window supplies
its current phase and the facts listed in `goo_input/edges`. The four results
are the next phase, command, focus or keyboard-ring flag, and whether to
close an expanded combo. The window keeps the opaque device and control IDs,
maps the command to the current binding and runs platform effects. Two
windows can share a pin without sharing a capture, focus or draft.

- A touch can become a tap or lock to one scroll axis. A pan stays a pan
  through release. A different pointer cannot finish it.
- A held toggle commits on a matching key release with the same focus.
  Composition takes priority. A child's Escape binding precedes dismissal.
- On a new scene the driver resolves IDs again. A press survives movement
  while its enabled ID, kind, binding and modal scope still match. The native
  gallery compares only the active binding, including its projected suffix.
  Foil chooses explicit focus, restoration or an eligible fallback.
- A scroll pane can name a previously declared `parent`. An edge forwards
  motion along that chain. Each pane keeps the fraction left over after
  rounding to a pixel. Unmounting the pane releases that fraction.
- Prepare one `tabStop` per radio group, on the enabled selection or the
  first enabled choice. Other options keep their accessible controls and
  arrow navigation. See [the group preparation](styled_jz.foil).

`goo_input/binds` decides which enabled controls and panes may receive
events. Both drivers use `goo_input/expose` and `goo_input/semantic` to
choose accessible controls and roles. The browser creates DOM proxies.
The Linux ATK bridge maps buttons, checkboxes, radios, switches, tabs,
tree items, list options, menu items, sliders, comboboxes and text fields.
Give the action a `label` even if a separate item paints its caption.
For checks with surrounding labels, use [goo_styled_check/named](styled_check.foil).
Unnamed secondary hit areas can set `tabStop` to false. Radios and roving
selections stay discoverable outside the Tab sequence. Native ATK also
keeps named actions such as calendar days when their parent owns Tab.

ATK exposes text, caret and selection in Unicode character offsets. The
native editor keeps UTF-8 byte offsets. Password, sensitive and OTP fields
expose a protected role without their contents. The bridge supports focus
and selection requests. Typing and IME still use the platform input path.
For a [custom slider](styled_jz_slider.foil), publish `role` as `slider`,
the integer position as `valueNow`, the upper limit as `maximum` and the
human-readable value as `value`. Handle absolute changes through `input`.
The lower limit is zero. Native actions carry the control snapshot version.
Changing a selection, opening a modal or replacing a control can invalidate
queued actions.

`goo_input/traits` declares which controls share an interaction rule.
The browser and native adapters supply focus, scope, visibility and group
membership. `goo_input/candidate` decides whether to skip a control, focus
it or focus and invoke it. The adapter traverses the prepared order and
applies the result. Keep these predicates in Foil when adding controls.

[Placement](placement.foil) supplies hit bounds, caret midpoints, scroll
geometry, atlas packing and the painted parts of Base choices and sliders.
[Geometry](geometry.foil) evaluates the expressions in Foil tests and emits
the same functions for WASM and C++. A conditional branch skips inactive
transition arms. Changing the event list requires rebuilding both targets.

- The browser instantiates a closed WASM module from the pin. The worker
  shares its compiled module with the window. The module has no imports,
  memory or state. Local scrolling and drag previews can run without a
  round trip to the reducer. See [enki-test](wasm/enki-test.mjs).
- Native builds compile `placement.hpp` into the window driver and check its
  WASM digest against the pin when opening a gallery. The standalone renderer
  includes `examples/goo_atlas/shrine/foil_input.h` in NoGraphicsAPI. After
  changing an input rule, run `extras/mounts/goo/host/build-workspace`. If
  the header differs, copy the generated file from the reported path, rebuild
  `example_goo_atlas`, and rerun the driver build. Keep the generated header
  with the renderer so standalone builds need no Shrine checkout.

### Edit masked fields and navigate text

[Text input](text_input.foil) defines the edit commands, mask transitions
and caret decisions. The generated header is compiled into the SDL adapter
and the WASM text module. Rebuild both whenever these rules change. The
[text bridge](text_api.foil) exports the formatter alongside hit testing and
movement. The browser can show the mapped caret before a worker replies.

- Set `inputPattern` to a printable ASCII pattern up to 128 bytes. Use
  `9` for a digit, `A` for a letter and `#` for either. Other characters
  are literals. Replacing a selection updates the formatted caret.
- Use `inputFraction` for numbers with grouped thousands and 0–12 decimal
  places. Use one mask per field. Invalid edits leave the old value intact.
- An `otp-input` defaults to six cells. Set `otpCells` for other lengths.
  Digits append at the trailing edge, including full-width digits from a
  paste. Shortening the limit allows an existing code to shrink one
  character at a time.
- Field positions are UTF-8 byte offsets on SDL and UTF-16 offsets in the
  browser. The text engine supplies visual rows, grapheme stops and their
  measured positions. Foil decides how to move, extend a selection, snap to
  a token and keep a caret on the upstream side of a soft wrap. Masked
  values contain only ASCII, so the resulting indices agree directly.

The native [driver test](../petafab-goo/test-retained.cpp) and
[browser test](wasm/test-browser.mjs) replay the same edits. The
[painted selection test](wasm/test-browser-glyph-selection.mjs) checks row
boundaries, drag selections and the visible caret at three display scales.

### Retained display list

Each window compiles a prepared scene into one ordered list. The Foil
`goo_display` kernels in [placement.foil](placement.foil) choose the paint
operation, brush and animation curve. At pin export, `goo_packet/recipe`
specializes those rules, the field defaults and the paint-only field set
into `display-plan.h`. Rebuild both targets after changing the recipe.
The standalone interaction module omits these paint-only kernels.

Both hosts compile the generated emitter against the same [PLAN value
accessors](wasm/paint-source.h). They read normalized Foil values while
the reply is current. No heap address survives the next Enki call.

- [Native](host/borrow.hpp) writes the op, brush and common paint fields
  directly into the retained item. It keeps the existing typed lines and
  input state. Native items built without a PLAN reply can use the
  `foil_input.h` kernels directly.
- [Wisp](wasm/paint-stream.h) emits one default record and a sequence of
  word-aligned commands. Each carries a bit mask, the words that differ
  from the defaults and its length-prefixed UTF-8 labels. The renderer
  and evaluator have separate WASM memories. The browser copies the
  stream in bulk and passes a row order of byte offsets with the input
  target in the low bit.

The [resident Foil step](../petafab-goo/catalog.foil) returns the next
private frame and a public reply. Enki roots the frame and previous
projection on its traced stack. The [WASM adapter](wasm/scene.h) walks
normalized values directly, using WebAssembly `externref` to populate
host objects for bindings, accessibility and input. A worker still uses
structured cloning to send those values to the window. The explicit
string-returning `program.call` API remains available for tools.

For an ordinary item the adapter checks the previous rooted PLAN value at
the same index. A hit copies its record and inline labels from the previous
stream, adjusting the offset if a preceding item grew or shrank.
The two stream buffers belong to the WASM instance and are released on close.
Bindings, clips and key lists returned to callers are separate from the
cached objects.

For a clipped group at the same stream offset, the adapter compares its
child row by PLAN identity and checks the origin and pane. On a hit it
keeps the command range, reapplies the parent clip and reuses the child
records held in the instance's reference table. Leaving the group drops
its references. A changed child row rebuilds the group. Two horizontal
offsets can stretch the same row to a new width. Table bands also apply
the declared track clips, row positions and binding suffixes.

Ordinary frame replies omit paint-only properties. Inspection queries
and observers receive full properties. [The session test](wasm/enki-test.mjs)
checks direct value delivery, command reuse and retained search, the public pin
identity and equivalence with a full projection across width and height
changes. Run `node extras/mounts/goo/wasm/enki-test.mjs SITE/wasm --all`
with the matching WASM and P6 package to discover the catalog, check
every story's live graph and compare ten layouts per story. For Settings
the comparison excludes the additional offscreen scroll buffer.

In NoGraphicsAPI, `examples/goo_atlas/shrine/display.h` stores clipped commands
and indexes eligible targets in up to 64 horizontal bands. A pick walks one
band in reverse paint order and checks the exact bounds, clip and arc. The
result is a source index valid for this scene only. Capture and focus use
stable control IDs across projections. Dense overlapping targets can still
require scanning the whole band.

The native `View::compile_display` and [browser adapter](wasm/display-list.h)
rebuild the list on a new projection. Hover, press, focus and local reader
highlights can replay it. The browser retains static glyph spans and can
change their tint during replay. A new atlas generation, raster mode or
pixel scale invalidates the spans. Editable values, animation and material
parameters remain live. Each submission still sends the visible instance
buffer to the GPU.

Open a browser story with `&inspect=1` and read `petafab.display`. The
`builds`, `labels` and `reused` counters accumulate list builds, label
emissions and cached label replays. `visible` counts current commands.
[The hover test](wasm/test-pointer-hover.mjs) checks reuse and rendered
colors. [The glyph test](wasm/test-browser-glyph-selection.mjs) exercises
clipping, tint changes, atlas reset and pixel scaling.

### Inspect the decision through Shrine

[Input view](input_view.foil) exports a read-only `dyed` weft over one
record. Install `goo_input_view/definition` at a transform path. Place a
`goo_input_view/sample` in the window record's `system_vocabulary/content`
slot. Read the same slot at `overlay_cache/path version transform input` as
`goo_input_view/decision`. Use the transform's x case for `version`.
The [executable example](input_view_tests.foil) installs the overlay,
materializes it outside the input subtree and checks isolation from a
sibling window.

```foil
(goo_input_view/inspect (goo_input_view/sample "touch" "motion" [1 4 15 1 1 1]))
```

The owner moved 4 pixels horizontally and 15 vertically with both axes
available. The result selects the vertical pan. Unknown phases, incorrect
arity and invalid flags produce no decision. The overlay carries neither
editor text nor permission to invoke an action. An app can publish samples
for observers explicitly. The standalone gallery executes the same rule
locally with no namespace write, connection or per-motion history.

Run `extras/mounts/goo/host/export-pin --test goo_app/input_view_tests goo_app/placement_tests`.

### Shared text engine

Both builds need the matching NoGraphicsAPI checkout with
`examples/goo_atlas/shrine/text.h`, `display.h` and `foil_input.h`. The default is
`../NoGraphicsAPI` relative to the Shrine checkout. Override it with
`PETAFAB_ROOT` for the native driver or `NOGRAPHICSAPI_ROOT` for the site.
Rebuild both targets when any of these headers changes.

[text_api.foil](text_api.foil) imports the font order and declares paint flags and
text functions. During pin export Foil emits the C++ declarations and
the loader in `wasm/text-api.mjs`. The compiler checks the definitions.
The loader checks the signatures before the first frame. Rebuild and
deploy the site together when changing this interface.

The [WASM build](wasm/text.nix) compiles [the font libraries](wasm/fonts.nix)
with Enki's pinned WASI toolchain. Serve `wasm/text.wasm` as
`application/wasm`. The browser reads the packaged font bytes and uploads
grayscale patches through `font.upload`. The module has no filesystem access.
Keep the generated font notices and `licenses/` directory with the site.

The native renderer and [browser adapter](wasm/text.cpp) use the same
FreeType fallback and coverage routines in `raster.h`, the same directional
run cache in `scene_bidi.hpp`, and the same glyph cache, row and hit-test
code in `text.h`. Masks are keyed by face, pixel size and glyph index.
Layout can measure offscreen glyphs without allocating texture slots.
Resetting a full atlas retries the visible batch with fresh coordinates.
The browser converts between UTF-16 input offsets and UTF-8 shaping offsets.
Native offsets are UTF-8 bytes. Carets on either side of a soft wrap remain
distinct. Platform IME composition, clipboard, accessibility and event
delivery still belong to the hosts.

### Observing mounted properties

[TextView](base_reading.foil) uses [derived](../../../src/foil/stdlib/derived.foil)
on native and WASM. A mounted reader owns the document, visible runs and a
small immutable scope. Selecting text updates the anchor and caret. The
highlight pass uses the positioned runs and their UTF-8 stops without waking
flow or the visible window. Scrolling updates the window. Changing the
effective width runs flow again. A subscriber to height only wakes if the
measured height changes.

[Goo publishes the page programs](catalog_runtime.foil) with the reader and
chart fields already bound. The [resident factory](../petafab-goo/catalog.foil)
pins the resulting catalog and its session entry points. Two definitions can use `system_vocabulary/goo/geometry` even when
their port numbers differ. Shared names come from the
[slot catalog](../../../slots/README.md). The chart's private properties
use [Grove slots](chart.grove) under the mount-relative root
`/gov/goo/chart`. Eden qualifies this root with the publisher when installing
the records. The standalone gallery uses the relative names directly.

Declare each input once, with a canonical key and a typed projection. For
example, these two widths can vary independently even though both are
numbers.

```foil
+ widths
  ^ maybe[[derived/source[goo_chart/input] derived/port]]
  = col derived/field/of[goo_chart/input]
    width (col system_vocabulary/goo/layout/width (\ p=goo_chart/input p.layout.width))
    clip (col system_vocabulary/goo/clip/width (\ p=goo_chart/input p.area.w))
  < bound (derived/source/bind[goo_chart/input] [width clip]
      [[system_vocabulary/goo/transform]])
  = [d source] bound
  < size (derived/definition/resolve d width.key)
  | ./some [source size]
```

1. During publication, `derived/source/bind` creates the name rows and the
   input projection together. It rejects empty and duplicate paths across
   all producers. Resolve dependency ports against `d` and retain `source`
   and the ports in the pinned closure. Reordering fields changes their
   local offsets and moves the projections with them. A new definition
   gets a fresh scope. Never persist an ordinal as a record key.
2. Give `derived/watch` the resolved ports for fixed inputs. For conditional
   reads use `./need`. An overlay takes prebound candidates in priority
   order. `derived/overlay` observes missing higher layers and stops at the
   first present value, including zero.
3. Call `derived/refresh` with the bound source, scope, state, typed input
   and build function. The projection produces the source row directly.
   The first call schedules every consumer. Subsequent calls notify only
   subscribers of changed outputs. For independent sources or absent
   properties use `derived/run` with `derived/pending` edits. Reserve missing
   slots with `./none`. Keep the returned scope and typed state together.
   The [sculpt editor](../geometry/README.md#inspect-a-stroke-from-eden)
   uses this sparse path to separate a live vertex override from a
   committed mesh update.
4. Attach a `derived/snapshot` containing `source.names`, resulting scope and
   previous clock to the prepared parts. Eden resolves the names only on
   inspection. Foil can also read a resolved port with `derived/scope/read`
   or query its current dependencies with `derived/explain`.

Each evaluation reads current values. While the sequence of distinct
ports matches, it reuses the previous list of reads. A changed branch
replaces the suffix and updates subscriptions even if the output stays
equal. Only changed output values wake downstream consumers. Explicit
publishes and removals take precedence over those wakeups.

### Observe a pure record computation

Mark the computation that is worth retaining. Its body uses ordinary
Foil reads. This example uses the same boundary as [Tabs](styled_jz_tabs.foil).

```foil
 + label
   \ m=myth
   ^ str
   ? m.field_flag('/enabled ./false) m.field_text('/title) "Disabled"
 + observed_label
   ^ derived/call[{\ myth ^ str}]
   | derived/observe[str] label
```

The compiler examines the typed body of a direct `derived/observe` call.
`reader.slots` describes possible keys. `reader.dependencies(card)` gives
the current paths for inspection. While disabled only `/enabled` is live.
Enabling the label reads the latest title. At run time `reader.active`
returns local ordinals. Resolve them to the owning graph's ports once
at publication. The [standard library example](../../../src/foil/tests/derived.foil)
shows how to do this for a single reader. Calling `reader.run` directly
always computes the result. A mounted scope owns the retained result.

For a column, give each `goo_retain/observed` a stable section name
and a reader returning a `goo_retain/strip_paint`. Pass the sections to
`goo_retain/observed_sequence`. Goo joins the slot names, watches the
effective Grove record, and supplies the column's x, y, width and the
preceding bottom edge. Parent height is unavailable to a strip.
Each distinct slot has one revision shared by all its readers. A resize
with the same record can carry the subscriptions forward while reading
the new layout edges. The full projection runs the same painters directly.

The [compiler pass](../../../src/reaver/foil-observe.rvr) follows direct
slot reads, local aliases and up to four levels of fully applied helpers,
including imports whose typed definitions are available. It generates a
small companion function for simple,
pure predicates, including equality and boolean reads. This rechecks
the predicate when collecting subscriptions. A path can be a literal,
a captured key, or a conditional choice. An unsupported predicate watches
both arms. Opaque uses of the record and unknown keys observe the whole
record, represented by an empty path and published as `<owner>/record`.
Inside an observed reader, `(grove_access/number '/count).get(m)` watches
the same slot as `m.field_nat('/count 0)`. Direct `text`, `flag`, `numbers`
and `separated` fields also participate. An externally supplied extractor
can read any slot, so the compiler conservatively observes the record.
Keep side effects outside the observed boundary.

Use `derived/capture` for a painter that also takes bounds or children.
The first remaining argument after any fixed prefix must be the Grove
record. The owner declares the layout constraints and child edges.
[Editor Diff](styled_code.foil) uses `observed_parts` to draw each side
from its own document and selection. Moving a selection can reuse the
measured document. [Button](styled_buttons.foil) observes the shared
model reader once per definition and decodes the model once per view.

Use `derived/field/via` for an explicit typed projection. The selector
runs on the old and new inputs. Equal selections reuse the numeric output.
A reader that needs geometry must include it in the selection or use
`field/of`.

Goo passes the previous input to `derived/refresh_from` automatically.
`goo_retain/band/via` uses the same rule for a sequence of sections.
Outside Goo, pass the input that produced this scope, or `./none` for
a fresh projection. Start a new scope when replacing the definition.
The selector still runs per field. For sparse edits, `run` accepts just
the edited producers and follows their subscribers. A high node ID
doesn't reserve space for the IDs below it.

[Grove bindings](../../../src/foil/stdlib/runtime/goo/slots.foil) derive
the names from published role fields and collect receiver references from
the expanded view. [Explorer](../explorer/goo_bridge.foil) always checks the
full role first. A summary reading only `note.lede` can reuse its paint on
a body edit, even though a missing required body still rejects the record.
Views containing inputs conservatively observe the full card because an
input can dereference another slot. [The wire adapter](../explorer/goo_wire_browser.foil)
passes the mounted result between pane widths and refreshes controls and
publication evidence on each call. An independent request starts fresh.

[The reordering test](../../../src/foil/tests/derived.foil) swaps width
and clip width. It checks both the numeric port and the resulting wakeups.
Run it alongside the reader and chart tests from the repository root.

```sh
extras/mounts/goo/host/export-pin --test tests/derived goo_app/base_tests goo_app/catalog_tests
```

See [dependency tests](../../../src/foil/tests/derived.foil),
[reader tests](base_tests.foil) and [Grove tests](../explorer/test_goo_browser.foil).

[Chart and Plot](styled_jz_charts.foil) share one implementation. For
Cartesian marks the reference grid has one unit per data interval. The
horizontal displacement at edge `i` is `floor(i * plotWidth / n) - i`.
`goo_paint/anchor_x` attaches the two edges of a mark to entries in the
group's `xOffsets` row. Using the same entry twice keeps a dot or stroke
at fixed size. Native and WASM apply the offsets to the original bounds
for both paint and hit testing. Circles and radar charts recenter when
there is spare width and regenerate when their diameter actually changes.

[Inspect the live graph from Eden](../petafab-live/README.md#inspect-mounted-dependencies)
to distinguish geometry, placement and caption changes. The chart series
are immutable in the program pin. Replacing the program drops the scope.

### Retain a component in Foil

Import [`goo_app/component`](component.foil). A standalone application
can mount a definition, send an event and keep the resulting frame.
For a single paint function, attach one of the two shared [leaf
programs](../goo-paint/retain.foil) to a string-backed definition.
A typed component can use `goo_component/stored` at its session boundary.

```foil
= component (goo_component/automatic goo_retain/intrinsic definition)
  child (goo_component/mount[str] component "sidebar")
  frame (goo_component/render[str] component child bounds)
  reply (goo_component/dispatch[str] component frame.after "activate" "sidebar/open" "")
  next (goo_component/render[str] component reply.after bounds)
```

Deliver `reply.effects` once. Draw `next.items` and keep `next.after`.
The binding above assumes the component has an `open` control. The
mount strips its own prefix before dispatch and scopes outgoing bindings.
A sibling’s event leaves the instance unchanged. A tick with no binding
can reach a mounted child.

`goo_component/prepare` returns just the items from `render` with an
empty cache. Both run the same plan, including constraints and placement
groups. Compare cold and warm paint at the same state and bounds. The
inspector, saved variants and independent reference checks also need an
absolute-coordinate representation. They use `definition.items`, which
is also the fallback for a definition without a plan or a declined paint.

`goo_retain/intrinsic` observes the state token, x, y and width. Use it
when the painter ignores the height in **every** state. The default
`goo_retain/bounded` also observes height. The equivalent catalog
constructors are `goo_catalog/line` and `goo_catalog/page`. Both share
the compiled schema across instances. Each mount owns its own revisions
and paint. A leaf rebuilds all its items when an observed input changes.

Use `goo_component/constrain` to project the effective bounds. For
example, [Command](styled_commands.foil) uses `goo_catalog/popup` to
ignore height while its dialog is closed. Opening it reads the current
window height. To check the constraint itself, compare the positioned
result with the absolute painter at the original bounds.

### Carry private state between paints

Use `goo_retain/record_continued[c]` when a component needs a typed cache
such as a partially prepared column. Attach it at publication.

```foil
| goo_catalog/record_retained (goo_retain/record_continued[goo_stocks/cache] '/gov/goo/data_table goo_stocks/project)
| goo_catalog/record_page "component/data-table" "component/data-table" "DataTable"
    goo_stocks/change (derived/capture[goo_retain/painter] goo_stocks/draw) goo_stocks/notify
```

The step receives an optional `c`, the current `myth`, bounds and an optional
event. Reconstruct from the record when the cache is absent. Return
`goo_retain/record_output[c]` with the new cache, record, items and an
optional Eden snapshot. The default snapshot tracks bounded paint. For
layers with independent subscriptions, [Dialog](base_overlays.foil) uses
`goo_retain/record_compose` to observe the draft only while the editor is open.

The next function captures the publication bindings and the new `c`.
Keep only data needed by the next step in `c`. Storing the previous
mount or a closure over it would keep every preceding frame reachable.
The private function stays in the mounted PLAN value. Only the public
token is needed to restore a session.

For a mounted scroll, `goo_catalog/passive` checks ownership, record and
bounds. [Data Table](styled_stocks.foil)
checks the binding and pending work before accepting it. Acceptance
commits the new record and paint together. A declined event goes through
the ordinary reducer and effects. [Message Scroller](styled_jz_threads.foil)
keeps a slot per conversation. Scrolling reuses the pane geometry, and
a draft edit affects only the main pane.

String-backed components can use `goo_retain/continued[c]` and
`goo_retain/output[c]`. [Chart and Plot](styled_jz_charts.foil) supply
their own geometry graph and use distinct owner paths.

When input needs prepared state, use `goo_retain/listening[c]` to bind
a pair of handlers to the current `c`. Attach the program once, as in
[TextView](base_reading.foil).

```foil
= plan (goo_reading/program slug)
| goo_component/retained plan definition
```

A handler can run only when its owner and public token match. Update
reads the previous paint. If the state changes, dispatch refreshes the
listening component at the last painted bounds before collecting effects.
The following render can reuse that frame. A cold dispatch uses
the definition's own callbacks until a frame is available.

The [catalog adapter](catalog_runtime.foil) feeds the same mounted program
to [scoped projection](skin.foil) in every theme and writing direction.
The program retains original paint, handlers and subscriptions. Foil resolves
palette aliases when the scope changes. The resident reply carries one
`paintScope` after the component has prepared its items. It identifies the
first styled row, the palette and direction, the reflection edge and the
resolved color tables. Default light LTR and local resets need no packet.
The [Foil display recipe](placement.foil) applies these rules while decoding
the original rows. Neither target builds a second tree of styled items.

An appearance change invalidates decoded records. A change of reflection
edge moves retained groups and invalidates absolute coordinates. Never
retain a borrowed palette pointer across a call to Enki. Full preparation
still expands the style in Foil for inspection and comparison tests.
An RTL group reflects its origin about the container, then reflects child
coordinates about local zero. The same operation reverses track clips,
signed displacements and stretch anchors. A clipped sprite's texture
origin can be negative even when its visible pixels lie inside the group.
Mirror the visible crop before applying the far anchor. When an item adds
overrides to a base record, the last width and control kind win.

The shared [property resolver](../goo-paint/properties.foil) observes
local overrides, the application and defaults in that order. Base stories
reset both values locally. The direction demo owns its own mirror.
Use `goo_type/label` with a `goo_type/role` to measure the chosen face
and size before layout. Chart and Plot supply semantic ink names this way.
Paint can also specify e.g. `fillToken` or `strokeToken`. Existing paint
without tokens still uses the original palette mapping. A palette change
cannot change font metrics. Supply new metric inputs to the component when
changing a face or size.

[Input Group](styled_input_group.foil) keeps its observation clock while
a menu or tooltip needs absolute anchors. It releases the local panels
and reconstructs them on dismissal. [Theme](styled_theme.foil) keeps the
current palette and the two panes' independent scroll positions.

### Retain measurements across widths

Use `goo_retain/fit[t]` for a value that stays valid across a range of
available widths. For example, a paragraph with a 162 px line that rejected
the next word at 194 px can reuse that line at every width from 162 through
193. Start with `goo_retain/any_width`, use `require_width` for accepted
candidates and `below` for rejected ones. The bounds apply to the whole
measurement. Zero as the upper bound means unbounded. Use `exact` for a
result that changes continuously, such as a scaled image.

```foil
= measure (goo_dashboard/wrap text size)
  fit (goo_retain/reuse[row[str]] previous available measure)
```

Keep the returned fit on the mounted child. Pass `./none` when text,
typeface, size or any other input to the measurement changes. Only the
width check is automatic. Use the inner width in the same units as
`measure`. Always place the result with the **current** bounds.

For fixed copy, call `goo_type/measure_words` when declaring the section.
It keeps the words, face and unrounded advances together. Call
`goo_type/reflow` with the current width and font size. Changing the text
or face requires new measurements. [Input](styled_inputs.foil) uses this
for descriptions. One-shot labels can still use `goo_type/fit_words`.

For a left-aligned row, `goo_retain/strip widths gap width` returns the
interval that preserves every wrap and child width. Supply the natural
child widths after their individual caps, before clipping to the row.
[Tabs](styled_jz_tabs.foil) reuses the triggers inside that interval and
stretches the heading. Changed content, a new origin, trailing controls
or evenly divided space require separate placement or a fresh layout.

For flexible columns, pass intrinsic minimum widths, including padding,
to `goo_retain/tracks`. Each line fills the available width. Tracks wrap
in declaration order, share the extra pixels and shrink to the available
width when a single minimum is too large. The returned `x` and `line` are
relative to the parent and start at zero.

```foil
= tracks (goo_retain/tracks width 8 [120 120 120])
  slot tracks.at(i)
  bounds (goo_paint/bounds (add left slot.x) (add top (mul slot.line 94)) slot.w 86)
```

Recompute the tracks on resize. [Sidebar](styled_jz_sidebar.foil) uses
one set for its cards. [Table](styled_jz_table.foil) shares a set across
the header and all rows so cells stay aligned when a column wraps.

For nested rows, columns, wrapping groups and overlays, compose
[`goo_box/node` values](../goo-paint/README.md#compose-a-layout).
[Notification](styled_jz_notifications.foil) places the selectors and each
group of commands in a padded column and anchors the menu to the resulting
field bounds. `goo_type/paragraph_box key face text size leading` supplies
a measured text leaf with the same line breaks as `paragraph_face`. Retain
the plan while its declaration is unchanged. Repositioning a measured
tree does not call the text measurement function.

Choose the smallest layout that owns the relationship between siblings.

- For a line of measured controls, `goo_retain/packed width gap ./end widths`
  returns each control's line, x and width. Use the same slots for drawing,
  hit targets and anchors, as in [Hover Card](styled_hover_card.foil).
  [Tag](styled_jz_tag.foil) uses `goo_box/strip` to paint uniform-height
  lines and advance the following section by the resulting child height.
- For nested labels and controls with stable content, declare the tree
  once. [Radio, Switch and Toggle](styled_jz.foil) use `goo_box/bind` to
  keep the measured plan when selection changes and `goo_box/project` for
  full preparation. Text leaves carry their measured lines into paint.
  Use `goo_box/program` when the structure itself depends on state.
- Put an outside-click target in viewport coordinates with
  `goo_paint/backdrop`. Mirror the anchored panel with its content and
  leave the viewport cover fixed, including over the sidebar.

The [gallery stage](../petafab-goo/catalog.foil) keeps the last layout on
each side of the sidebar breakpoint for the same session. A return to an
exact size can reuse prepared items. A different size starts from that
mode's constraints. Changing the session drops the alternate, and effects
are evaluated for the current event. The first visit to a mode still pays
for preparation. Measure it separately from repeated crossings.

For a variable-height label, `goo_type/paragraph id text x y width size
leading ink` returns a `goo_paint/child`. Append `child.items` and advance
by `child.height`. All lines share one item ID. Use `paragraph_face` with
the face as the first argument to change the default Sans400.
[Questionnaire](styled_jz_questionnaire.foil) uses this for validation
messages and the event history. [Data Table](styled_stocks.foil) stacks
its counters when their measured widths exceed the footer. An oversized
word breaks at UTF-8 code point boundaries. Use the editor's text
services for grapheme-aware editing.

The short-label path skips measuring a line only when it has no hard
break and even the widest possible advance for each byte fits. The
[font check](base_tests.foil) verifies this bound against primary faces and
exercises the wide Arabic ligature that bypasses it.
If the bound fails, Goo measures the text at its requested size.

For a captioned control use [caption](styled_surfaces.foil) once. Its
`y` locates the card and `inset` locates the first control inside it.
Use that same origin for the hit target, menu anchor and following
section. [Date Picker](styled_date_picker.foil) shows how the popup
stays attached after the description wraps.

[Input Group](styled_input_group.foil) uses `centered` and `place_center`
to separate width-independent labels, validation and editor content from
placement. A fixed child needs no annotation. Use `goo_retain/stretch`
for the background, border and editable viewport, and
`goo_retain/trailing` for suffix controls that move together. These
helpers emit the same two edge slots used by the chart renderer.
Apply them to children inside the measured group. The direct painter
continues to emit ordinary absolute items.

Intersect two valid intervals with `goo_retain/intersect` or combine a row
of sibling intervals with `goo_retain/common`. The empty row permits any
width. Convert each child interval to parent coordinates before combining.
Use `goo_retain/inset` to lift an interval through padding. The
`line_count` helper accepts one intrinsic advance per hard line and
models the integer division used by auto-growing editors. A line exactly
as wide as the usable area starts another row in this model. For
word wrapping, use the actual accepted and rejected words instead.
[Typography](typography.foil) exposes this as `goo_type/fit_words` and
`goo_type/fit_text`. Keep the result only for the same text, font and size.
Use `goo_type/paragraph_fit` to get both the painted child and its interval.
The first word on each line sets a lower bound too. When a word splits
internally, reuse only at the measured width. For a stable set of labels,
`goo_type/measure_words` stores advances in font units. Apply
`goo_type/advance` at the current pixel size. It checks the label at the
requested index and measures a replacement if the label has changed.
If the child receives a fraction of the available width, lift both
thresholds through that fraction with `goo_retain/scaled`. For example,
[Message Scroller](styled_jz_threads.foil) gives outgoing messages
`floor(available * 8 / 10) - 26` pixels. It first lifts the word interval
through the 26 pixels of padding, then through the 8/10 ratio. Both
inverse bounds round up. A clamped bubble can still need fresh paint
inside the interval where its words fit.

For a stretching child use `goo_retain/inset_edges`. It requests an exact
measurement while the padding exceeds the available width. This keeps a
zero-width editor from expanding before its padding fits.

[TextView](base_reading.foil) keeps each paragraph and table cell's breaks
and applies alignment, row heights and hit geometry at the new width.
Keep only the latest measurement per part.

[Calendar](styled_calendar.foil) uses `goo_retain/viewport` to place
the month body from local coordinates. Navigation icons have their own
atlas crops and need individual clip intersections. For a scrolling row
with several anchors, `viewport_at` accepts the vertical displacement
and a row of horizontal edge shifts. Message Scroller uses leading,
trailing and centered anchors. The parent supplies the viewport and pane
identity even if the child itself stayed unchanged.

Use `goo_retain/responsive` for a collection of independently measured
children. Build a section with `goo_retain/measured` by passing a path, a
content key reader and a local painter returning `fit[goo_paint/child]`. The reader
must cover all state used by the painter. The constructor checks these
keys on model changes, checks width intervals on resize and keeps one
measurement per section on the mounted instance. It builds the dependency
graph and owns the previous frame. Writers of sections supply no cache.

`goo_retain/arrange` places these children in a column. Mark a surface
with `stretch`, a fixed accessory with `trailing` or a full-width frame
with `surround`. All displacements are relative to the width used to
measure the child, including after many consecutive one-pixel changes.
The same offsets move paint and hit bounds. Below the declared minimum
width, placement receives an empty row of shapes. Use the ordinary
painter there to handle clamped coordinates. The graph remains mounted.
Palette and direction changes leave the section graph mounted.

[Settings](styled_settings.foil) uses a custom placement function.
Its navigation depends on toolbar wrapping and sidebar width. Each
visible settings row can reuse local controls while its description
keeps the same line breaks. A height change updates the viewport.
Below 420 px of section width, **Browse settings** switches between the
directory and the active page. Choosing a destination returns to the detail
pane. The disclosure state lives with the other page disclosures. The
splitter and the hidden pane have no hit targets in this layout.
Inspect `/gov/goo/settings/toolbar`, `/gov/goo/settings/navigation`,
the children of `/gov/goo/settings/field` and `/sys/goo/transform` in Eden.

[Button](styled_buttons.foil) uses `goo_paint/run_at` to position
a wrapped line. Give each line a unique group ID based on its first and
last controls, and pass the previous lines only when their order, style
and contents agree. The callback paints in local coordinates. A change
of line membership replaces that line. A change of origin moves it.

[Data Table](styled_stocks.foil) uses `goo_paint/bound` to attach
current dimensions to a row of local control bindings. Rebind from
the original child so a resize never appends a second suffix. The
portable painter still emits absolute controls for comparison.

For long sequences, keep the measured children and flatten them once.
Foil's [row binding](../../../src/reaver/foil-builtins.rvr) uses PLAN
`Weld` directly for `row/weld` and `row/append`. It still copies both
rows. Appending every paragraph to a growing document in a loop makes
the total amount copied quadratic.

### Retain independent parts

[Questionnaire](styled_jz_questionnaire.foil) projects the available
rectangle through `goo_retain/column area 58 14 660` and then
`goo_retain/horizontal`. The column has a 58 px top inset, 14 px side
padding and a 660 px maximum width. The horizontal projection drops height.
Use it when height cannot affect placement. Keep the height for a clipped
pane like Settings. Pass `watch` as true if placement also reads state beyond
the measured children, as Settings does for navigation.

For a variable number of children, use `goo_retain/collection` as a section.
Supply a path, the ordered keys to mount, a content revision per key, a
measurement function and an arrangement function. Keys must be unique.
Reordering preserves measurements, insertion measures the new key, and
omitting a key releases its entry from the next frame. A changed revision
or an invalid width interval remeasures just that child. The collection
still scans the supplied keys. For a virtual list, supply the visible range
plus any overscan and keep drafts in the model. The
[component tests](component_tests.foil) show a collection in a clipped
viewport, including reordering, editing and removal.

For uniform rows, `goo_retain/coverage pitch count end` gives the exclusive
prepared row index and the interval of viewport ends that reuse it.
At a 384 px end with 32 px rows and enough data, prepare rows 0 through 12.
Only rows 0 through 11 are visible. [Data Table](styled_stocks.foil)
keeps row 12 ready for the next pixel. Compute visibility and clipping
from the actual viewport so an offscreen row has no active controls.

For known keys, `goo_retain/fixed` specializes the collection at publication.
It emits a measured section per name. [Questionnaire](styled_jz_questionnaire.foil)
uses this form so Eden can still address `/gov/goo/questions/section/main`
and siblings independently. Only the open dialog observes the original height.
Each section combines its paragraph, inset and action-row intervals.
Within that range, `goo_retain/arrange` moves the edges of the retained
items. A change from 660 to 659 px can move controls without measuring
any text. Compare the placed items with the full painter when testing
this path, since two equivalent frames can use different local origins.

Use `goo_retain/overlay` for an optional layer with its own reader and
painter. The reader must cover every input used to draw the layer beyond
the projected rectangle. Include the original height in the reader if an
open menu uses it and the projection drops height. Pass `none` for components
without a layer. In Eden, inspect the anchor and overlay independently of
`/sys/goo/transform` and the measured sections.

### Compose retained layers

`goo_retain/compose` takes shared fields, ordered layers and a model reader.
Each `layer[s]` owns its additional fields and paint jobs. Publication
resolves the combined graph once. Names must be unique and each producer
must precede its consumers. Declare shared fields on the parent and pass
their paths to the layers that read them. `scrolling` uses the canonical
window and transform slots. Mount independent scrolling panes in separate
component scopes.

| Constructor | Behavior | Example |
|---|---|---|
| `document` | Retain content independently of the selection and viewport. | [Editor Diff](styled_code.foil) |
| `scrolling` | Read the data and visible range for rows, then offsets and clip for placement. | [Scrollable](styled_scroll.foil) |
| `gated` | Subscribe to visibility switches from the outside in. A closed layer releases inner subscriptions and paint. | [Dialog and Sheet](base_overlays.foil) |
| `motion` | Position sampled paint after a measured edge without subscribing the preceding controls to time. | [Motion](base_animation.foil) |

For dense ranges, `goo_retain/window[t]` takes the new first index and count,
the old first index and rows, and a builder receiving a **local** index.
Pass an empty old row when the dataset or its content changes. [Data
Table](styled_stocks.foil) uses this for visible lines and the partially
prepared cells on either side. The [nested document test](component_tests.foil)
shows how to mount the same graph outside the gallery and check which
subscriptions survive when a parent closes.

When different parts change independently, give them a typed input model
and a more detailed program. [Live Region](live_region.foil) is a small example.

1. Define each source with `derived/field/of` or `derived/field/via`.
   `goo_retain/bounds` adds the
   horizontal and vertical origins, layout width and clip height. Project
   effective values where possible. Motion caps its width at 640 before
   collecting inputs.
2. Declare parts in paint order, with producers before consumers. Pass
   their input paths to `paint` or `flow`. Wrap an optional layer in
   `goo_retain/gated` for each visibility switch. The first closed switch
   stops observation. Opening it reads the latest values further inside.
   Low-level parts now take a `gates` row in outermost-first order. Use
   `[]` for an always-visible part.
3. Call `goo_retain/compose` for layers or `goo_retain/bind` for a flat
   list of parts at publication. Both resolve the paths and
   reject missing inputs, duplicate names, forward references and
   invalid edge types. The resulting program takes the previous cache,
   token and bounds. Keep its cache local to this mounted instance. Start
   with `none` when switching pages or replacing the program.
4. Attach the program to the [component definition](component.foil) with
   `goo_component/retained`. The catalog convenience function
   `goo_catalog/retained` does this for a story at publication. A resolver
   hands back the same definition. Call `goo_component/render` with the
   instance and bounds, paint `frame.items`, and keep `frame.after` for
   subsequent dispatches. The instance owns the cache. `prepare` always
   computes fresh paint for comparison or recovery.

A parent reconciles child names with `goo_component/children` using the
previous `derived/children` for that definition. Use unique local names
that survive reordering. The returned order controls paint order and the
immutable `bee` holds each child's state and prepared output. Duplicate
names reject the reconciliation. A removed name loses its state. Changing
the definition starts a fresh collection. For a sparse update, call
`publish` with the affected keys and a function returning the next child.
The [mount tests](component_tests.foil) exercise this with scoped drafts.

Use `derived/delta` when a set of active keys changes. For instance, moving
selection from day 2 to day 3 invalidates those two dates. [Calendar](styled_calendar.foil)
maps the dates into every visible month, including copies in adjacent
grids. A different month or size replaces the grid. The same calendar
projection serves Date Picker, Form and Layers. The host owns placement,
clipping and dismissal. Closing the popup releases its day paint.

Use `goo_component/decorate` to transform final items on both full and
retained paints. Named part overlays and `goo_variant/project` compose
their decorations in order and keep the underlying cache unstyled.
The catalog's interactive inspector still uses full projection for its
address and stale-value checks. A producer that manages its own cache
can expose final paint as a leaf. Its revisions describe that boundary only.

| Use | Example | What can stay retained |
| --- | --- | --- |
| `gated` | [Dialog, Sheet, Alert Dialog](base_overlays.foil) | A draft edit leaves the trigger, backdrop and actions alone. Closing releases the hidden paint. |
| `flow` and `motion` | [Live Region](live_region.foil) and [Motion](base_animation.foil) | The next section observes the preceding edge separately from its pixels. A clock tick leaves tab layout alone. |
| `scrolling` | [Scrollable](styled_scroll.foil) | A pixel scroll inside a row moves a clipped group. Crossing a row boundary rebuilds the visible row window. |
| `record_sequence_with` | [Button](styled_buttons.foil) | Each band observes its projected state and publishes a bottom edge. |
| `observed_sequence` | [Tabs](styled_jz_tabs.foil) | Each painter supplies its own inferred Grove reads. A stationary strip patches the old and new selection and keyboard focus. |
| `incremental` | [Calendar](styled_calendar.foil) | A section can use its previous model, top edge and paint to replace individual days. |
| `document` | [Editor Diff](styled_code.foil) | An editor selection or resize keeps both lexical scans and row annotations. |
| `fixed` with `overlay` | [Questionnaire](styled_jz_questionnaire.foil) | A menu edit can leave the column and its children alone. |
| `responsive` | [Input](styled_inputs.foil), [Textarea](styled_jz_textarea.foil), [Settings](styled_settings.foil) | A child holds its local geometry across a range of widths. The parent can move, stretch or clip it. |

Each form projects its actual text size separately from the menu state.
Its section IDs supply the value and paint paths. For instance,
`textarea/grow-nowrap` keeps its control ID and publishes
`/gov/goo/textarea/section/grow_nowrap`. Hyphens become underscores at
publication. Ambiguous or invalid section keys fail publication.

The program tracks the declared reads, including conditional reads.
Adding a new model read to a painter also requires declaring that input.
Recomputation can produce identical paint. In that case the existing
paint revision survives and subscribers to it stay asleep. The
[Eden profiler](../petafab-live/README.md#profile-a-native-window)
distinguishes a run from a changed result.

### Retained native and WASM preparation

The [gallery stage](../petafab-goo/catalog.foil) restores the public token on
a cold start. Subsequent events reuse the typed session when the token matches.
The stage can discard the cache at any time. It keeps one mounted page and
reuses the parent chrome while its layout inputs are unchanged. Goo binds
the theme and direction slots at publication. The stage holds the active
story index and one `goo_catalog/projection` with paint, an optional cache
and the inspection snapshot.
An unchanged session reuses its public token. A story still owns its update,
effects and paint. Actions and effects run even when the
previous paint is reusable. The inspector and saved variants use full projection.

Use [goo_paint/group](../goo-paint/paint.foil) for a prepared child whose position
can change independently of its paint. Give each sibling a stable ID, keep
children in local coordinates and pass the parent's translation separately.
`goo_paint/column` accumulates measured child heights. In
[Input Group](styled_input_group.foil) the auto-growing field changes the height
of its section. Later controls move with the section origins, retaining their
labels and input bindings. Paint overlays after arranging the sections so
they follow the current anchors.

[Data Table](styled_stocks.foil) keeps the parsed quotes for the visible rows.
Foil builds one paint column per key, including the frozen lanes. One
`goo_paint/band` covers the fully visible rows. It selects `count` rows
starting at `row` in that matrix, advancing by `stride` pixels each time.
The native projector keys each group by its logical row (`first` plus the
index in the band) and its `goo_paint/track` ID. Moving horizontally reuses
whole columns. Moving vertically retains the overlap in each column.
The band carries a shared `bindingSuffix` with the current viewport dimensions.
When the table resizes, the host updates each binding from its original child
ID and the new suffix. The cell paint stays local.
Partially visible rows get separate bands with a clip and a rule at the visible edge.
Loading placeholders and clipped rows with a row header use full layout.
The context menu resolves the column position when it opens.

The mounted table retains its typed model and the unscrolled column spans.
For a current scroll binding, Foil applies the same offset transition as
the portable renderer and clips those spans against the new viewport.
The scroll reducer writes only the changed `scrollX` and `scrollY` slots.
Both retained and cold transitions use `goo_stocks/offsets`.
A stale revision, different viewport, pending timer, lazy loading or live
refresh takes the ordinary update and effects path. Persisted session
tokens and shared story stores use the same commit path in either case.

Only the visible columns enter the matrix. The cache also keeps at most one
neighbor on either side. Initial layout primes the edges. When scrolling
exposes a new neighbor, each step prepares a fraction of its cells equal to
the distance moved divided by the column width, rounded up. For example,
moving 48 px past a 100 px column with 26 rows prepares 13 cells. A reversal
can use the departing column. A jump finishes any missing visible cells
immediately. Changing the model invalidates speculative cells too.

This adapts the partial preparation described in Apple's
[SwiftUI Group Lab](https://developer.apple.com/videos/play/wwdc2026/8006/?time=1440)
and the scheduling technique in [Okasaki, chapter 4](https://www.cs.tufts.edu/~nr/cs257/archive/chris-okasaki/dissertation.pdf#page=52).
The amount of work depends on scroll distance. All of it runs inside the
measured Foil request, with no background timer or display deadline required.

[Theme](styled_theme.foil) shares filtered groups between its two panes.
Scrolling one keeps the other intact. [Settings](styled_settings.foil)
can move its bounded content strip locally while menus are closed.
[Charts](styled_jz_charts.foil) keep a bounded window
of cards and attach one viewport clip to each group. A row leaving the window
can be released. Hits, text baselines, pane clips and overlay anchors all use
the current projection.

Keep the ungrouped implementation available as a reference for site builds and
diagnostics. Set `GOO_FULL_PROJECTION=1` to bypass the native companion and
prepared scroll windows. Run the differential test from the Shrine root with
a built native gallery and the adjacent NoGraphicsAPI checkout.

```sh
c++ -std=c++20 -O1 -I../NoGraphicsAPI/include \
    -I../NoGraphicsAPI/examples/goo_atlas/shrine \
    extras/mounts/goo/scripts/check_virtual_list_events.cpp \
    $(pkg-config --cflags --libs sdl3) -o .check/test-virtual-events
.check/test-virtual-events
c++ -std=c++20 -O1 -I../NoGraphicsAPI/include \
    -I../NoGraphicsAPI/examples/goo_atlas/shrine \
    extras/mounts/petafab-goo/test-retained.cpp \
    $(pkg-config --cflags --libs sdl3) -o .check/test-retained
.check/test-retained .check/goo-host
goo=extras/mounts/goo
"$goo/host/export-pin" .check/bench.json goo_app/resize_bench goo_resize_bench/plan --text
for mode in typing table columns history journal; do
    .check/test-retained .check/goo-host "--$mode" .check/bench.json || break
done
```

### Compare native and WASM preparation

Use the native package and test executable built above. The [Foil workload](resize_bench.foil)
defines the desktop height and width changes, the second desktop width
boundary, a phone width change and a run of previously unseen widths.
The [runner](wasm/bench-gallery.mjs) discovers routes from the published
gallery and rejects different P6 files before sampling either host.

```sh
goo=extras/mounts/goo
"$goo/wasm/build-gallery" .check/goobase .check/goo-host
node "$goo/wasm/bench-gallery.mjs" .check/bench.json .check/goobase \
    .check/test-retained .check/goo-host > .check/resize-results.json
node "$goo/wasm/enki-test.mjs" .check/goobase/wasm --all --bench .check/bench.json
```

Each sequence has 16 warmups and 64 measured requests. The output includes
every measured duration in milliseconds, nearest-rank p95, maximum and the
number over 1/240 second. Native measures the in-process window request.
WASM measures the same stage through Node. Neither clock includes GPU work
or presentation. Run `petafab-engine/check gallery interaction` with
`GOO_WASM_SITE=.check/goobase` for browser coverage.

The separate `test-retained` correctness run exercises the native input consumer offscreen. It interleaves edits and undo
in two copies of the same editor, closes one, and opens a fresh copy. It compares visible items,
selection and copy effects, nested panes, overlays and bindings across full and
retained preparation. It leaves the system clipboard alone.

`--typing` reports CPU time for 100 successive Textarea edits followed by 64
MessageScroller edits in the same window. It checks every value, returns to
Textarea and checks Undo. The timer surrounds the native input request and
excludes rendering and presentation. Use the same build and machine for
comparisons.

Append `--charts` to the `bench-gallery.mjs` command before the output
redirection to run the focused Chart and Plot comparison on both targets.
Each alternates widths 1000 ↔ 1001 and
1001 ↔ 1002 at height 720 on both pages, warming up for 16 events before
measuring 256. Times cover native window requests or WASM preparation
through display-list delivery. GPU presentation is outside these tests.

`--table` measures the same native request boundary at 937 × 1172. It
checks the resulting offset after each of 64 one-pixel and 64 wheel-sized
steps per axis. Use `GOO_FULL_PROJECTION=1` to time the full layout path.

`--columns` drives 2,048 horizontal events at 1 px and another 2,048 at
48 px, reversing at the edges. It checks each offset, identifies incoming
columns by the first row's action IDs and counts requests over 1/240 second.
The timing includes the work done ahead of each arrival.

TextView and Text Selection share the same selection rules
on desktop and in the [browser](wasm/prepared-scene.mjs). Foil's [reader geometry](base_reading.foil)
provides UTF-8 caret stops and paint order for links and styled runs. Native
single-span drags keep their renderer preview. Other visible spans reuse
the current geometry until the pointer reaches an autoscroll edge or a
different command changes the frame. Foil handles edge scrolling, copy,
cancellation and release. During an active native edge drag the latest pointer
sample travels with the next scroll tick. Leaving the edge, copying or releasing
still preserves event ordering. Run the browser tests against a
served build with `GOO_WASM_URL` and a local Playwright installation.
`wasm/bench-browser-input.mjs` checks visible result IDs and count as well as field
echo. `GOO_REQUIRE_PREVIEW=1 node extras/mounts/goo/wasm/test-textview-pointer.mjs`
compares dragged highlights with committed geometry. Set `GOO_EARLY_DRAG=1` to
start rich drags before the worker acknowledges the press. Timings end at canvas
submission. Measure the browser's actual refresh cadence separately.

Run the [catalog check](../../design/goo-gpui-kit-parity.md) against a built site
to compare registered routes with the Base and styled references. Use
`--require-complete` to fail on missing entries and `--inspect` to open each
inspector and verify its pickers.

#### Field Journal

Open `extras/mounts/goo/bin/petafab-gallery --page journal`. This native
example uses the same local `bunny.mesh`, `model.vert` and `model.frag` as
Bunny Market, under `PETAFAB_MODEL_DIR` (default `.check/goo-sculpt`).
For the web gallery, follow [the same packaging steps](#bunny-market)
and open `?page=journal`. Without a mesh, the orbit target shows a static
poster. Use the model pack when checking camera or finish changes.

Drag the rabbit, use Left, Right or Home while it has focus, or change
the finish. Scroll until the top of the picture is cropped, then open
**Casting notes**. The inserted paragraph sits above the picture and the
same part of the model stays in view. Select part of a paragraph, scroll
away, change the window width and return.

To operate the same controls from Eden, [attach the native gallery](../petafab-live/README.md#attach-goobase-or-a-published-workspace)
with `--page journal`. Keep the controls visible and run each expression
separately to read a fresh surface revision.

```foil
(surface/discover eden)
(surface/text "label" (surface/control (surface/open "goo_stage/program") "journal/finish"))
(surface/invoke (surface/action (surface/open "goo_stage/program") "journal/finish" "activate") "")
(surface/text "label" (surface/control (surface/open "goo_stage/program") "journal/finish"))
```

The finish advances from Milk to Dark on the first activation. The same
operation is available on `journal/note` and `journal/mark`. The turn control
supports local drag and keyboard input. Inspect `surface/actions` for the
operations a particular control offers to the peer.

[The document](folio.foil) separates three identities, following the
presentation and positioned record distinction in Liam's CLIM branch.

* A presentation has an occurrence ID, a label and a canonical Grove slot.
  [The story](journal.foil) binds that ID to a Goo interaction. For example,
  `journal/turn` targets `/gov/goo/models/angle`. Drag and keyboard events
  update the same slot. The drawing name and visible row number carry no
  authority. Inspecting or addressing a control still uses the existing Goo
  surface and its grant.
* A drawing has a stable local key, a revision, measured height and local
  paint. Change the revision for every input that affects the paint except
  width. The parent owns clipping, scroll offset and order.
* The [journal role](models.grove) inherits the scroll anchor and local pixel
  from `document_view`. Text selection uses a separate paragraph key and two
  source byte offsets. A changed wrap or an inserted paragraph preserves
  those offsets. Selection in the example stays within one paragraph.

Use `goo_folio/fixed` when a width change requires new paint. For reusable
measurements, pass `goo_folio/measured` a width interval and a function that
places the result at the current width. Keep the measured content in that
function and leave the old page out of it. The interval includes the lower
bound and excludes the upper bound. [Rich text](folio.foil) intersects the
wrap and line paint intervals after accounting for padding. Within that
range only the hit box and drag binding need a new width. [The tests](journal_tests.foil)
compare selection and placement with a fresh layout across breakpoints.

`goo_folio/viewport` emits a bounded set of keyed children with one common
clip and one screen of overscan on either side. Use it for short mixed
documents. This example keeps the small book of local drawings in memory.
For a large collection, use the indexed provider in Message History to
materialize a window instead of constructing a drawing for every record.

For a vertical pane with `style = "drawing"`, the native driver may reuse
the last recording while the absolute scroll offset stays in the declared
interval. The host still projects hit boxes and applies the pending offset
before a semantic edit. A common clip lets text, buttons and a sampled
mesh share one draw root. The GPU reads the same quads and placements.
A changed camera, material or target size refreshes the viewport texture.
The fast path currently covers one immutable mesh viewport per window.
For live meshes or multiple models, every mesh uses the direct indexed
path and the renderer records the pane again on scroll. That includes
models in overscan that may become visible during the translation.
Changes to the pane, density, atlas generation, animation or active editing
can require a fresh recording. The placement ring and retirement clock
advance together on recordings so replay cannot age out its own geometry.

Run the native test above with `--journal` for both wheel sizes. For
presentation measurements, use the same probe as Message History with
`--page journal` and `PETAFAB_TRACE_PANE=journal/list`. Set `SCROLL_LEG` to
the ceiling of the reported travel divided by `SCROLL_STEP` to reverse at
each end. Correlate every requested offset in order. The same offset can
occur many times. In the geometry trace, `replay` indicates reuse of the
recording, `transforms` counts moving draw roots and `raster` counts new
renders into the sampled model texture. Use `PETAFAB_MESH_TRACE=1` for
mesh loads. These counters exclude the normal per-submit command and root
writes. Presentation feedback on headless Wayland measures the compositor.

#### Message History

Open `extras/mounts/goo/bin/petafab-gallery --page component/message-history`.
Scroll a few pixels into a message, then try **Reflow** and **Prepend 25**.
The same message stays at the top, at the same pixel within its row. If that
pixel disappears, the position clamps to the row's last pixel. The end of
the document also bounds the viewport.

[The provider](message_history.foil) gives a million messages stable IDs and
cycles through eight measured paragraphs. It materializes the visible rows.
This measures scrolling through a long document, not loading a million
distinct strings. [Extents](../../../src/foil/stdlib/extents.foil) stores the
height pattern as prefix sums. A measured correction splits just the path to
its row. Use `capture` and `restore` with the caller's key-to-rank mapping
across insertions. Keep large offsets integral and translate children into
pane coordinates before emitting float positions.

`goo_type/around` wraps words through the spans left by rectangular exclusions,
such as a message number. Its half-open `origins` interval permits reuse of
the same local fragments as the paragraph moves past fixed exclusions.
Changing the width, text, metrics or exclusion geometry requires remeasurement.

`--history` times 2,048 one-pixel and 2,048 32-pixel native requests and
checks every resulting offset. For Wayland presentation feedback run the
following in a single-window, 1200 × 900, scale-one, 240 Hz test session.
The probe injects SDL wheel input at (610, 420) on an independent clock.
Leave the window open until the clock file contains all events and the
compositor has returned feedback. Repeat with `SCROLL_STEP=32`.

```sh
g=extras/mounts/goo
b=$(mktemp -d)
bash "$g/scripts/bench-input-probe-build.sh" --scroll "$b/scroll.so"
PETAFAB_PRESENT_LIBRARY="$b/scroll.so" PETAFAB_PRESENT_ALL=1 \
PETAFAB_PRESENT_TRACE="$b/feedback" PETAFAB_GEOMETRY_TRACE=1 \
PETAFAB_TRACE_PANE=history/list SCROLL_CLOCK="$b/clock" SCROLL_COUNT=2048 SCROLL_STEP=1 \
  "$g/bin/petafab-gallery" --page component/message-history --present-mode fifo 2>"$b/log"
```

Join the offset change to the event number in `clock`, then match the
`geometry` frame number in `log` to `seq` in `feedback`. Count skips and
discards separately. The native renderer keeps immutable quads and the
placement pages in the window heap until their timeline values complete.
`bytes` counts new quad records, `placements` counts changed instance bytes,
`paths` and `curves` count new outline records, and `atlas` counts texture
upload bytes. A group translation still writes a draw root.

### Native shaped text

The [Layout Direction story](styled_jz_direction.foil) sets `shapeText` on its
inputs and tabs. A native build with HarfBuzz, FriBidi and utf8proc retains
glyph positions, grapheme stops and selection spans across frames. The cache
key includes the exact UTF-8 line, face, physical size and base direction.
Caret movement, clipping and scrolling reuse those metrics. Editing reshapes
the changed line as a unit so contextual forms and bidi ordering stay correct.
Each window retains up to 256 lines and 64 KiB of UTF-8 keys. Sensitive fields
and lines over 4 KiB bypass retention.

The bitmap atlas uses SDL's pixel density. Prepared scenes upload each glyph
and its one-pixel filtering border directly into the frame's staging slot.
A density change or a full atlas
invalidates cached glyph coordinates. The next visible set reuses up to 25
allocated R8 pages. A queue barrier orders uploads after earlier draws, and
retained lines check the atlas generation before reusing texture coordinates.
If a single paint still exceeds capacity after one retry, the renderer reports
the window, page count, glyph count, quad count and upload bytes. Set
`PETAFAB_PATH_TRACE=1` to log these counters and density per submission.

Run this regression check at 1× scale on a Linux display. It opens one native
window and quits automatically. The trace checks cover a cold run of 62 glyphs,
zero transfer bytes on the repeat and recycling at the 25-page limit.

```sh
c++ -std=c++20 -O1 -shared -fPIC -I../NoGraphicsAPI/examples/goo_atlas/shrine \
    extras/mounts/petafab-goo/test-atlas.cpp $(pkg-config --cflags --libs sdl3) -o .check/test-atlas.so
GOO_WINDOW_DRIVER="$PWD/.check/test-atlas.so" PETAFAB_FONT_DIR="$PWD/extras/mounts/explorer" \
    PETAFAB_TEXT_RENDERER=bitmap PETAFAB_PATH_TRACE=1 ../NoGraphicsAPI/build-goo/examples/goo_atlas/example_goo_atlas --scene \
    2>.check/test-atlas.log &&
    grep -Eq 'transfers=[1-9][0-9]* .*glyphs=62 ' .check/test-atlas.log &&
    grep -q 'transfers=0 .*glyphs=62 ' .check/test-atlas.log &&
    grep -Eq 'pages=25 generation=([2-9]|[1-9][0-9]+) ' .check/test-atlas.log
```

Run the same Foil story with either native renderer from the Shrine root.

```sh
extras/mounts/goo/bin/petafab-gallery --page component/layout-direction
PETAFAB_TEXT_RENDERER=bitmap extras/mounts/goo/bin/petafab-gallery --page component/layout-direction
```

Native, WebGPU and WebGL 2 prefer analytical outlines for ordinary and
material text. Use `?page=component/textarea&text=bitmap` to force browser
bitmap rendering. The [Slug](https://github.com/EricLengyel/Slug)
shader reads native GPU pointers or a browser texture containing the same
ordered bands. Both paths reuse shaping and hit testing. Unsupported outlines,
shimmer and paths over budget keep using the bitmap atlas.
See the [outline design](../petafab-engine/OUTLINES.md).

Both packages include [Inter and Noto fallbacks](fonts/fallback.nix) for
Hebrew, Arabic, Devanagari, symbols and monochrome emoji. Each build stages
its own `font/` directory. Override `PETAFAB_FONT_DIR` for a custom native
pack. Linux can also use installed fonts for missing scripts and CJK.
Browser coverage is limited to the shipped faces.

### Compare a native story

Use the same Foil catalog on both targets. A deep link initializes the [Foil session](catalog.foil) with the requested story and the matching index page for Back. For example, try `bin/petafab-gallery --page base/dock` or [Dock in WASM](http://127.0.0.1:8767/?page=base/dock). Pass `base` or `component` to start in a family.

For a separate GPUI reference process, run the following from the Shrine root.

```sh
goo=extras/mounts/goo
"$goo/scripts/bench-gpui-input/build.sh" --reference
"$goo/scripts/bench-gpui-input/build.sh" --styled-reference
"$goo/bin/petafab-gallery" --page base/dock --compare
```

For a diagnostic capture, pass `--trace FILE` to log every event and scene. For input benchmarks use `--trace-viewport FILE` to read the prepared geometry without writing frames during a drag.

The optional [Node companion](wasm/native-reference.mjs) receives the selected page and content width through a one-way pipe. Each window handles its own input. Use `--reference PATH` or `--component-reference PATH` to override the Rust binaries. `--reference-base-root` enables comparison with the upstream window-level actions. [Catalog records](gallery/component-catalog.json) map styled slugs to upstream names.

The [Base inventory](../../design/goo-gpui-base-inventory.md) lists the comparison targets. Passing the route sweep checks that a story exists and has prepared content. Visual appearance, focus, accessibility and effects need their own checks. Portions of the showcase and fixtures are adapted from Longbridge GPUI Kit under the [Apache 2.0 license](gallery/LICENSE-gpui-kit).

### Corners, spacing and icon geometry

On a **Styled** page, select **Radii** beside **Inspect**. Drag **Chip**,
**Control**, **Panel** or **Overlay** from 0 to 32 px. Changes appear as you
drag. The controls occupy the title area so the example stays in place.
Try **Icon** for buttons and panels, then **Combobox** for removable badges
and the popup. Select **Radii** again to hide the controls without losing
the values. **Reset** restores the four defaults. **Theme → Options** still
offers presets that set all four together.

The [theme session](theme_preferences.foil) keeps the values as you move
between stories in the same window. Base examples and shapes with an
explicit, untagged radius keep their original corners. The
[skin](skin.foil) resolves local, application and default values through
Shrine properties. Use `goo_style/radii` in chip, control, panel, overlay
order. Zero is a real override. Local isolation restores the defaults,
and removing that scope reveals the application values again.

| Shrine property | Paint attribute | Default | Square | Tight | Soft |
| --- | --- | ---: | ---: | ---: | ---: |
| `/radius/chip` | `goo_paint/chip` | 4 | 0 | 2 | 7 |
| `/radius/control` | `goo_paint/control` | 6 | 0 | 3 | 11 |
| `/radius/panel` | `goo_paint/panel` | 8 | 0 | 5 | 15 |
| `/radius/overlay` | `goo_paint/overlay_corner` | 12 | 0 | 7 | 20 |

Give a rounded surface a default radius and a role. For example, this
surface uses the panel property when an override is active.

```foil
| goo_paint/box id bounds "#ffffff"
    [(goo_paint/n "radius" (goo_style/standard).panel) goo_paint/panel]
```

Values are logical pixels, capped at 255 in the resolved skin. Paint
invalidation uses the resolved values, palette and direction. Changing
corners leaves measurement, placement and hit bounds intact. Untagged
shapes such as circles and masks keep their literal radii. Base examples
and isolated previews keep their own styling.

Use the spacing and text sizes in [goo_style](../goo-paint/paint.foil)
and `goo_type/baseline` for text in a control. For an accessory, pass
the leading and trailing reserves to [goo_field/decorated](base_fields.foil).
Keep the frame on the parent and the clear target separate. For a row of
buttons, pass the widths from `goo_action/dimensions` to `goo_retain/packed`
and draw with the same dimensions. [Icon](styled_icons.foil) also moves
the menu and next section by the extra line height.

[Action icons](styled_actions.foil) use local quadratic contours.
[Foil](icon_paths.foil) validates each asset with `geometry/make`, pins
it and emits its curves into the display header at publication. A frame
carries a one-based resource index, bounds, clip and ink. Both drivers use
[one decoder](wasm/icon-path.h). Each renderer appends Slug bands on first
use, then reuses them at other sizes and colors. The text cache leaves
space for 128 outlines and 16,384 band entries. Keep the generated bank
within that allowance. Rotating loader textures have independent UVs.

Rebuild both the native driver and the companion NoGraphicsAPI example
when updating the display format. Rebuild both WASM modules together.
Normal builds consume the checked-in contours. To change the set, edit
the names in `styled_actions.foil` and run
`scripts/build-action-icons /path/to/gpui-component` from this mount.
This maintainer command uses Cargo, rsvg-convert and ImageMagick.

### Capture the gallery

Serve the built directory locally. In another shell, from this mount,
run the following with Playwright available to Node.

```sh
node wasm/serve.mjs /path/to/site 8767
# In another shell
GOO_SCREENSHOTS=/tmp/goobase node wasm/test-gallery-visual.mjs /path/to/site
```

The test discovers the published routes, records the browser compositor
at 1280 × 960 and 390 × 844, and checks for ink in the icon row and
prefilled OTP group. Set `CHROMIUM`, `PLAYWRIGHT_PACKAGE`,
`GOO_BROWSER_FLAGS` and `GOO_TEST_RENDERER` as in the other browser suites.
The [Foil layout tests](styled_tests.foil) exercise 320 px wrapping,
compact navigation and changes of corner style independently of rendering.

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
[Goobase](http://127.0.0.1:8767/). The [Wisp exporter](host/export.rvr) and
[Enki packer](host/pack.c) write a PLAN pin into `.check/petafab-gui/goobase-wasm/site`. Use `--serve-only` to reuse
that directory, or serve it with any static server. The `petafab-webgpu`
alias defaults to port 8765. Only the local preview server needs Node.
To build without starting a server, run `extras/mounts/goo/wasm/build-gallery OUTPUT`.
Both native and static builds use Bash, jq, GNU coreutils and Nix.

The gallery tries WebGPU and falls back to WebGL 2 on startup failure or
reported device loss. Append `?renderer=webgpu` or `?renderer=webgl2` to
select a backend. If Chromium’s Vulkan backend starts with a blank frame,
try [WebGL 2](http://127.0.0.1:8767/?renderer=webgl2). The
[Enki worker choice](../petafab-goo/README.md#browser-execution) is independent.
When the browser restores a suspended WebGL context, the gallery rebuilds
the GPU objects from its shader sources and existing WASM session. Already
loaded fonts and the current draft stay local. Lazy meshes and materials
still require network access. Touch layout uses the available viewport
inside the device's safe area.

Run `GOO_BROWSER=webkit node wasm/test-browser.mjs` from this mount against
the local server. The same check supports `firefox` and `chromium` (default).
Install the corresponding Playwright browser first. If headless Firefox
lacks WebGL, use `GOO_HEADED=1` on an isolated Wayland display. The WebGL
check forces context loss offline and verifies the restored pixels. It also
tests the main-thread fallback and a touch viewport with simulated insets.
Use the same browser setting with `wasm/test-browser-navigation.mjs` and
`wasm/test-browser-glyph-selection.mjs` for focus, selection and scaling.
Only Chromium drives multi-event swipes and IME composition through CDP.
Linux WebKit and touch emulation leave Safari and physical device testing open.

Both backends use the same scene items, 80-byte quad instances, glyph masks,
clipping and hit testing. Slang builds the shared
`examples/goo_atlas/atlas.slang` as WGSL for WebGPU and as SPIR-V for conversion
by SPIRV-Cross to GLSL ES 3.00 for WebGL 2. WebGL 2 reads each quad through
instanced vertex attributes. Set `NOGRAPHICSAPI_ROOT`, `SLANGC`, or
`SPIRV_CROSS` to override build tool discovery.

Serve `wasm/gallery.p6` and `wasm/wisp.wasm` from the same build. The gallery
requires WebAssembly reference types. Each tab evaluates a local copy of
the Foil pin. JavaScript connects device
events, focus, IME, accessibility, clipboard, asset loading and GPU submission
to it. Use `--port 8766` to serve a second copy.

### Verify Goobase

Run from the Shrine checkout.

```sh
engine=extras/mounts/petafab-engine
"$engine/check" foil
"$engine/check" --build gallery interaction
```

The [Base guide and interaction checks](base_tests.foil) exercise actual prepared bindings with deterministic dates and gestures. [Goo unit cases](tests.foil) also cover the plain compiler, retained list and mixed controls. [The catalog suite](catalog_tests.foil) exercises scoped sibling bindings, drafts and styled choices. [Styled interactions](styled_tests.foil) use [Foil story fixtures](styled_fixture_tests.foil) to exercise the prepared controls, including shared theme settings, editor folds, CSV chunks, nested panels and timed effects. The exported gallery checks cover Enki instance sharing, async iteration during navigation, retained projections and host input delivery. With a WebGPU-capable Chromium build, `PETAFAB_TEST_WEBGPU=1` also requires the [cross-renderer pixel check](scripts/check_webgpu_gallery.mjs).

To check the native ATK bridge without a GPU or a Wayland session, compile
the focused [control probe](scripts/bench_accessible_controls.cpp) and run
it on a private bus. It checks role exposure, protected content, multibyte
selection, text change notifications, slider values and stale modal actions.

```sh
goo=extras/mounts/goo
ng=../NoGraphicsAPI
scene=$ng/examples/goo_atlas/shrine
mkdir -p .check
cc -O2 -c "$scene/live_announcements.c" $(pkg-config --cflags atk-bridge-2.0 atk gio-2.0) -o .check/atk.o
c++ -std=c++20 -O2 -DGOO_LIVE_ANNOUNCEMENTS -I"$scene" -I"$ng/include" \
  "$goo/scripts/bench_accessible_controls.cpp" .check/atk.o \
  $(pkg-config --cflags --libs sdl3 atk-bridge-2.0 atk gio-2.0) -o .check/atk-controls
dbus-run-session -- sh -ec '
  unset NO_AT_BRIDGE
  export AT_SPI_BUS_ADDRESS="$DBUS_SESSION_BUS_ADDRESS"
  /usr/lib/at-spi2-registryd &
  trap "kill $!" EXIT
  .check/atk-controls --verify
'
```

To inspect the accessibility tree on a private Linux Wayland output, use the native renderer built with its accessibility bridge and the existing input probe. The probe supplies a seat with keyboard focus. The test checks registration, disabled actions, stable object identity, focus and disposal after leaving the story.

```sh
goo=extras/mounts/goo
bash "$goo/scripts/bench-input-probe-build.sh" .check/seat-probe
python3 "$goo/scripts/check_accessible_controls.py" .check/atspi-run \
  --probe .check/seat-probe --renderer ../NoGraphicsAPI/build-goo/examples/goo_atlas/example_goo_atlas
```

Use an unused results directory. The [presentation probes](scripts/bench-gpui-input/README.md) record actual compositor feedback. `--selection-cursor system` is the native default. `--selection-cursor surface` draws the selection cursor in the scene. A single window defaults to FIFO.

For published Hello Grove and Virtual Ledger sessions, use the [workspace launcher](#open-a-published-workspace-in-petafab) and the [virtual pane](#open-an-editable-virtual-pane). Those windows run the Foil workspace host inside the native renderer. The standalone catalog has a separate launcher.
