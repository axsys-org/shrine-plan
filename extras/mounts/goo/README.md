# Goo in Foil

Goo prepares layout, text and bindings in Foil. Choose a host based on the
surface you want to run.

| Goal | Entry point from the Shrine root |
| --- | --- |
| Open [Goobase](#run-goobase-from-foil) on native Linux | `extras/mounts/goo/bin/petafab-gallery` |
| Package Goobase for [iPhone or Simulator](../petafab-engine/README.md#goobase-on-the-same-phone) | `extras/mounts/petafab-engine/native/build-metal gallery-device .check/phone .check/goo-host` |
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

For semantic preparation alone, depend on [goo-core](../goo-core/mount.json).
Explorer and Virtual Ledger use that mount without publishing the gallery,
geometry or paint modules. The full `goo` mount includes it. Both expose the
same `goo_app/*` imports. Edit shared modules in `goo-core` for Eden reload.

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
x/list-mounts | grep -x studio-notes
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
For the [native iOS gallery](../petafab-engine/README.md#goobase-on-the-same-phone),
pass this same package to the Metal build. Android uses the browser gallery.

The [development launchers](host/native) use the [same mount traversal](host/mount-files)
as the exporter. The [input fingerprint](host/inputs) covers declared modules,
Grove files, compiler and runtime sources, renderer sources, SDK paths and assets. A changed
dependency with an older timestamp still rebuilds the package. Editing a guide
or touching an unchanged file leaves the cache valid. Geometry and the native
profiler use the same check. An explicit `GOO_HOST_BUILD` skips source discovery entirely.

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
See [the paired sweep](RETENTION.md#compare-native-and-wasm-preparation) for both commands.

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
The [Wayland input probe](scripts/bench-input-probe-build.sh) measures changed
pixels on a private compositor. It includes scheduling and screen capture.
See [metric definitions](PLATFORMS.md#native-workspace-performance-report).

With the Eden URL from the previous example, measure 100 insertions and
deletions after 12 warmup pairs. The note in Eden stays unchanged.

```sh
checks=extras/mounts/goo/scripts
out="$PWD/.check/petafab-input"
mkdir -p "$out"
"$checks/bench-input-probe-build.sh" "$out/probe"
export PETAFAB_FONT_DIR="$PWD/extras/mounts/explorer"
python3 "$checks/check_hello_petafab.py" "$base/hello-grove" "$out/trial" \
  --probe "$out/probe" --hz 240 --pairs 100 --warmups 12 --measure-only
```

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
the publisher's `goo_virtual/viewport` function. [`goo_page_cache/touch`](../goo-core/virtual_list.foil)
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

To verify the pane on a private 240 Hz output, use the same GPU for the
compositor and the Vulkan client. The second command measures preparation.

```sh
checks=extras/mounts/goo/scripts
out="$PWD/.check/virtual-list"
mkdir -p "$out"
"$checks/bench-input-probe-build.sh" "$out/probe"
python3 "$checks/check_virtual_pane.py" http://127.0.0.1:8137/virtual-ledger "$out/results" \
  --verify --local-pin --probe "$out/probe"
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
window writes `FILE.second`.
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

In Effects and Material Lab, open **Inspect → Model** and select `buttonPaint`
or `inkPaint`. Cycle the value and choose **Apply**. Try Aurora on the button
and Conic on the letters, then change the background swatch. **Revert** on
either slot restores the current swatch. The [Grove role](models.grove)
shares both slots across the two stories. [Foil](materials.foil) resolves
their overrides before drawing the button and selectable text.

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

[Material Lab](materials.foil) starts with a shared finish on the button and
selectable word. Drag over the letters and copy, choose a swatch, or press **Sweep light**.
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

[The story](studio.foil) declares three [woven slots](../../../src/foil/stdlib/runtime/woven_slots.foil).
`/geometry` selects the terrain or imported mesh, `/brush` selects sculpt
or orbit in this view, and `/presentation` selects the model color or clay.
A click overrides one choice against the latest inspector values. Repeating
the active choice leaves the model mounted and preserves prepared undo.
Pointer motion uses the selected tool directly.

Each mesh key mounts a [Foil viewport](../geometry/viewport.foil) on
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
[The font set](../goo-core/font_set.foil) orders the primary faces and Unicode fallbacks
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

### Field Journal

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

### Message History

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

### Open a native story

Use the same Foil catalog on both targets. A deep link initializes the [Foil session](catalog.foil) with the requested story and the matching index page for Back. For example, try `bin/petafab-gallery --page base/dock` or [Dock in WASM](http://127.0.0.1:8767/?page=base/dock). Pass `base` or `component` to start in a family.

The [route audit](wasm/catalog-inventory.mjs) checks prepared content and
inspectors. It cannot establish visual quality, keyboard behavior or
accessibility by itself. See the [gallery assets](gallery/images/SOURCES.md)
and [third-party notices](licenses/README.md).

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
`scripts/build-action-icons /path/to/lucide-static/icons` from this mount with Lucide Static 1.94.0.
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
Each tab owns its own group. The [reducer](../goo-core/mixed_checkbox.foil) identifies
controls by binding ID, so labels can change without changing the action.

### Run the local browser gallery

`extras/mounts/goo/bin/petafab-wasm` builds and serves
[Goobase](http://127.0.0.1:8767/). The [Wisp exporter](host/export.rvr) and
[Enki packer](host/pack.c) write a PLAN pin into `.check/petafab-gui/goobase-wasm/site`. Use `--serve-only` to reuse
that directory, or serve it with any static server. The `petafab-webgpu`
alias defaults to port 8765. Only the local preview server needs Node.
To build without starting a server, run `extras/mounts/goo/wasm/build-gallery OUTPUT`.
Both native and static builds use Bash, jq, GNU coreutils and Nix.

A static server can deliver any file left in its output directory.
[Package validation](host/package-assets) rejects leftover meshes or textures
when the selected inputs change. Use a fresh output directory when removing
a model or material. Only deploy a successful build. The catalog lists
bundled images, `PETAFAB_WEB_MODEL` and the maps selected by `PETAFAB_MATERIAL_DIR`.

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

Use an unused results directory. The [presentation probes](scripts/bench-presentation-trace.c) record actual compositor feedback. `--selection-cursor system` is the native default. `--selection-cursor surface` draws the selection cursor in the scene. A single window defaults to FIFO.

For published Hello Grove and Virtual Ledger sessions, use the [workspace launcher](#open-a-published-workspace-in-petafab) and the [virtual pane](#open-an-editable-virtual-pane). Those windows run the Foil workspace host inside the native renderer. The standalone catalog has a separate launcher.
