# Petafab engine

Run the [counter](../petafab-starter/counter.foil) from one Foil pin in a browser or a [native Linux window](#native-linux). The [handbook](guide.foil) runs on this engine. [Pelagic](../pelagic/README.md) adds touch gestures, a shader, [original illustrations](../pelagic/README.md#artwork) and a field guide.

[Quickstart](#quickstart) · [Developer guide](DEVELOPING.md) · [API](API.md) · [Runtime reflection](REFLECTION.md) · [Device events](DEVICES.md) · [Performance](../petafab-perf/README.md) · [Testing](#testing) · [Platform status](#platform-status)

For native GPU work start with the [Foil and Grove walkthrough](DEVELOPING.md#where-to-put-a-change).
It follows a property from its slot to a live shader and includes a
[GPU-free test command](../geometry/README.md#start-with-a-live-property).
For a data-backed GUI, see [adding a workspace](../goo/README.md#add-a-workspace-from-an-ordinary-mount).

## Quickstart

Install the [static site toolchain](DEVELOPING.md#toolchain) and Node. From the Shrine root, start the [counter](../petafab-starter/counter.foil) with the [live performance panel](../petafab-perf/README.md).

```sh
extras/mounts/petafab-engine/dev
```

Open [the local preview](http://127.0.0.1:8775/). Click **Add one**, release outside the button or press Enter. Use the panel to pause sampling, reset statistics or change the CPU budget. Press Ctrl+C to stop. Run `extras/mounts/petafab-engine/dev --list` for the other examples. See [the example index](DEVELOPING.md#pick-a-starting-point) for static builds, the native gallery and Eden inspection.

Read [the starter walkthrough](../petafab-starter/README.md) to build your own mount. The [developer guide](DEVELOPING.md) covers packaging, driver changes, debugging and headless execution.

### Run the handbook in Eden

Run the handbook in a disposable Eden world. The launcher uses Bash, GNU tools and flock on Linux. It resolves Wisp from the Enki revision in flake.lock using Nix. Set `WISP` to the matching binary to skip Nix. The mount ships the browser runtime and packages its program during publication.

```sh
x/eden-foil --mount petafab-engine --port 8772
```

Open [the handbook in Eden](http://127.0.0.1:8772/petafab-engine/). Keep the trailing slash for relative asset URLs. Eden serves the site directly. Press Ctrl+C in the launching terminal to stop it. Wisp listens on all IPv4 interfaces, so use a trusted network or restrict incoming access to this port.

### Static builds

Use the [static site toolchain](DEVELOPING.md#toolchain) to build each application in a separate directory. The local server below uses Node.

```sh
extras/mounts/petafab-engine/build-docs
node extras/mounts/goo/wasm/serve.mjs .check/petafab-docs 8771
```

Open [the handbook](http://127.0.0.1:8771/). Choose a chapter in the sidebar or tap Contents on a phone. Left and right arrows change chapters. Swipe, scroll or use Page Down to read longer pages.

For the shader example, use a second terminal.

```sh
extras/mounts/pelagic/build
node extras/mounts/goo/wasm/serve.mjs .check/pelagic 8770
```

Open [Pelagic](http://127.0.0.1:8770/). Both sites use relative assets. The static server can be replaced by an HTTP host that serves JS modules and WASM. The standalone Node servers bind to loopback.

### Shrine publication

The [Foil mount](mount.foil) owns both publication and HTTP. The [Foil launcher](../../../x/eden-launch.foil) resolves dependencies, stages declared files and starts Eden with its native filesystem reader. Neither Python nor Node is needed to boot or serve the handbook. Scanning the mount runs no external application build, and requests read the last successful publication.

The [shell entry point](../../../x/eden-foil) caches the [Reaver bootstrap](../../../x/eden-boot.rvr) in `.check/eden-foil` by compiler and source hash. Each run reads the mounts again and serves a private snapshot. Restart to pick up edits. This path supports disposable HTTP worlds with flat files and Foil hooks. Pass `--repl --mount petafab-live` for a local Foil prompt against the published namespace. See [live reflection](../petafab-live/README.md) for the opt-in window connection. Use `x/eden` for persistent worlds, host hooks and Grove.

1. The publisher applies `handbook/program` to zero and wraps the prepared closure with `petafab_reflect/stage`. The static builder uses the same function. The [Foil exporter](bundle.foil) visits `PinParts` in dependency order, deduplicates by `PinHash`, and packs each `PinBytes` stream into the Silo bundle.
2. The publisher runs the same entry for a 1366 × 800 initial frame. It stores the bundle, initial frame and [surface description](REFLECTION.md#discover-a-publication-before-boot) in one mount record. A failed publish preserves the previous release.
3. Eden serves [site.pin.json](http://127.0.0.1:8772/petafab-engine/site.pin.json), [frame.json](http://127.0.0.1:8772/petafab-engine/frame.json) and [surface.json](http://127.0.0.1:8772/petafab-engine/surface.json) from that record. Static URLs come from [mount.json](mount.json). Relative links expose the existing browser modules, outlines and notices to the flat scanner.
4. The browser loads Wisp WASM and executes the pin locally. The JavaScript device and rendering drivers handle browser APIs. Input and animation need no HTTP round trip.

`x/eden-foil --mount petafab-engine --port 18773 --check` checks publication and HTTP startup. With Wisp on PATH or provided via `WISP`, run `x/eden-foil-test` to check startup on a restricted PATH, dependency deduplication, invalid input and port conflicts. This test uses Node as an external client. Run the [integration test](test-eden.mjs) against a running server to verify asset types, WASM execution, native frame equality, chapter navigation and source isolation. The second argument or `PETAFAB_REFERENCE_PIN` optionally compares the root hash and complete Silo payload against an independent static build. Use the [offline inspector](REFLECTION.md#compare-builds-offline) to trace different roots.

```sh
engine=extras/mounts/petafab-engine
node "$engine/test-eden.mjs" http://127.0.0.1:8772
"$engine/build-docs" .check/petafab-compare
node "$engine/test-eden.mjs" http://127.0.0.1:8772 .check/petafab-compare/site.pin.json
DOCS_URL=http://127.0.0.1:8772/petafab-engine/ node "$engine/test-guide.mjs"
```

### Browser runtime

The mount ships the [Wisp runtime](wisp.wasm) as a static dependency. It contains the interpreter and its [session adapter](../goo/wasm/enki-session.c). The handbook lives in the published pin. When updating Enki or the adapter, rebuild the runtime from the locked [Nix derivation](../goo/wasm/enki-build.nix), check the [license](assets/Enki-LICENSE.txt) and rerun the integration test.

```sh
runtime=$(nix --extra-experimental-features 'nix-command flakes' build --no-link \
  --print-out-paths --impure --file extras/mounts/goo/wasm/enki-build.nix)
cmp "$runtime/wisp.wasm" extras/mounts/petafab-engine/wisp.wasm
# To update the runtime after an intentional change
install -m644 "$runtime/wisp.wasm" extras/mounts/petafab-engine/
```

### Native Linux

From the Shrine root, run `dev --native` for the starter or `dev --native MOUNT` for another vector mount. Both export the Foil pin directly. To reuse an existing browser build, pass its directory.

```sh
dev=extras/mounts/petafab-engine/dev
"$dev" --native
"$dev" --build starter .check/counter
"$dev" --native .check/counter
```

To keep the build, give the packager a mount name or site directory and a new output path. Keep the two shader files beside the executable. The package still depends on shared libraries from the build environment, including the Enki evaluator.

```sh
"$dev" --package linux starter .check/linux
.check/linux/petafab .check/linux/site
```

The [native stage](native/stage.hpp) loads `site.pin.json` into Enki's `plan.so`. [Wayland](native/window.hpp) delivers events. NoGraphicsAPI submits Vulkan draws, including Slug outlines. This path runs without a browser, JavaScript or SDL. See [build requirements](DEVELOPING.md#toolchain).

The [native renderer](native/paint.hpp) accepts boxes, circles, straight strokes (`M L H V`), layers, plates, outline instances and [shaped Unicode text](../petafab-type/README.md#native-stages) with selection. Try `"$dev" --native type`. Use the browser preview for web shaders, media, accessibility inspection and `--live`. For Goobase use [the gallery launcher](../goo/bin/petafab-gallery) directly.

On hybrid systems, select matching devices for Sway and Vulkan with `WLR_RENDER_DRM_DEVICE` and `VK_DRIVER_FILES` if swapchain creation fails. The [native check](native/check) reports startup failures. On Linux with the NVIDIA modeset module loaded, verify that `/dev/nvidia-modeset` exists.

Run `extras/mounts/petafab-engine/native/check` to build the starter and test click, Enter and reflow in a private Sway session. Pass an existing counter site directory to compare the packaged pin byte for byte. This check requires Sway with GPU rendering, wlr-protocols, Grim, wtype and ImageMagick. The executable uses the build machine’s Nix store for Enki and OpenSSL.

## Architecture

| Owner | Responsibility |
| --- | --- |
| [Goo paint](../goo-paint/README.md) | Basic paint records shared with the [Goo library](../goo/README.md). |
| [Stage](stage.foil) | Device samples, vector commands, retained plates and texture bindings. |
| [Geometry](../geometry/README.md) | Pinned points and connectivity. The [stage adapter](geometry.foil) prepares contours for repeated strokes. |
| [Reflection](reflection.foil) | Foil projects permitted fields and actions and validates each invocation. [The host](core.mjs) binds the resulting templates to the current controls and revision. |
| [Unicode profile](../petafab-type/README.md) | Opt-in shaping, bidirectional runs, fallback fonts, grapheme-aware selections and Foil break policy. |
| [Outline profile](letters.foil) | Pen positions, line breaking and vector instances for four bundled outline banks. |
| [Session](core.mjs) | Calls the pin, retains plates and paint, and prepares shader uniforms. |
| [Browser](browser/host.mjs) | Pointer and keyboard transport, accessibility mirror, audio, Canvas 2D, WebGPU and WebGL 2. |
| [Linux](native/stage.hpp) | Drives the vector subset with native Enki and NoGraphicsAPI. |
| [Application](../pelagic/dive.foil) | State, hit tests, input policy, navigation, typography, layout and effects. |

`petafab-engine` is a version-1 Shrine source mount. It depends on [goo-paint](../goo-paint/README.md) and [geometry](../geometry/README.md). The separate `pelagic` mount depends on `petafab-engine`. These are source registrations. The web build exports a PLAN closure and copies the platform runtime separately. The handbook is a separate entry and the build includes only the selected entry's closure.

The [retained two-field editor](../petafab-editor/README.md) and [Goobase](../petafab-goo/README.md) use the same stage entry and inspection API. The editor shares the Goo data model with the separate [Eden editor](../petafab/mount.json). The gallery uses its richer prepared scene profile with NoGraphicsAPI or the browser GPU renderer.

## Mobile

Read [the device contract](DEVICES.md) for safe areas, keyboard occlusion, pointer identity, lifecycle, IME and the browser accessibility mirror. The editor uses the reduced visible height directly.

Retain the logical page, selection and drafts in the Foil token. Recompute bounds when the viewport changes. Save the pointer ID on press, clear it on cancellation and distinguish a tap from a moving finger before activating a control. Use the window's logical width for layout. Only the renderer needs physical pixel dimensions.

The handbook switches to a contents sheet below 850 logical pixels. Pelagic uses compact controls, a continuous swipe and a hold lens. The browser test rotates an open specimen view to landscape and back before dismissing it. On a physical phone, serve the static output from an HTTPS origin the phone can reach. The local loopback address belongs to the machine running the server.

### Resize benchmark

With the handbook running, use [bench-resize.mjs](bench-resize.mjs) and the same Playwright setup as the guide test.

```sh
engine=extras/mounts/petafab-engine
HZ=240 COUNT=1200 TRACE_FILE=.check/resize.json node "$engine/bench-resize.mjs"
GPU=1 node "$engine/bench-resize.mjs"
GPU=vulkan node "$engine/bench-resize.mjs"
```

The benchmark drives a same-origin iframe in headless Chromium at a requested cadence with display throttling disabled. It sweeps desktop and phone widths, then alternates 849 and 850 pixels to toggle the sidebar. It checks every submitted size in order. Set `DOCS_URL` to another served site with a trailing slash. The GPU options request acceleration or ANGLE Vulkan. Check the reported renderer to identify the device actually used.

Times are in milliseconds. `requestToSubmit` starts when the parent changes the viewport and ends when the last canvas call returns. `eventToSubmit` starts when the engine handles the new size. `observedHz` measures the achieved rate. A fast submission can still be followed by slow GPU or compositor work. For compositor presentation, actual window resizing and the plain canvas control, see [Measuring resize on Wayland](RESIZE.md).

The browser observes the CSS viewport and paints late layout changes before the next browser paint. The vector canvas grows in 128-physical-pixel increments and shrinks when at least 512 pixels are unused on an axis. Foil always receives the actual logical viewport. See [retained text](API.md#retained-text-in-foil) for the shared reflow API.

## Platform status

| Target | Current path | Outstanding |
| --- | --- | --- |
| Chromium and Firefox | Counter input, resize, tickets, pixels and emulated touch | Safari and assistive technology |
| Linux Wayland | Native vector stage | Expanded paint coverage, touch and IME |
| iOS 27 | [UIKit and Metal](#goobase-on-the-same-phone) in Simulator and a signed Goobase build on iPhone | Device timing and accessibility |
| macOS | [Offscreen Metal probe](#apple-offscreen-probe) and gallery benchmarks | Interactive desktop validation |
| Android and Windows | Browser target | Native hosts and physical device validation |

The opt-in [Unicode profile](../petafab-type/README.md) includes a finite set of fonts and monochrome emoji. See [the device matrix](../goo/PLATFORMS.md) for separate evidence from the editor and Explorer.

## Testing

Start with `check unit` for a local Node and Bash check. With [Playwright installed](DEVELOPING.md#toolchain), use `--build` on the first run or after changing Foil. Subsequent runs can reuse the same sites.

```sh
engine=extras/mounts/petafab-engine
"$engine/check" --list
"$engine/check" unit
"$engine/check" foil
"$engine/check" --build studio guide browser
"$engine/check" --build portable type editor
"$engine/check" --build gallery interaction
"$engine/check" all
```

| Group | Requires | Checks |
| --- | --- | --- |
| foil | Node and Wisp | Native Foil tests for actors, Goo, geometry, the engine, both editor mounts, live surfaces and profiling |
| unit | Node and Bash | Asset selection, mount inventory, isolated stage state, device encoding, retained paint, uniforms and cleanup |
| live | Editor and monitor builds, Wisp, Playwright | Foil discovery, real selection, Unicode replacement, two windows, stale tickets and disconnects |
| studio | Starter and monitor builds, Playwright | Headless dispatch, real pointer capture, keyboard, cursor-only reuse, pause, resume and budget changes |
| guide | Handbook build, Playwright | Sidebar, touch menu, article width, rotation and scroll |
| browser | Pelagic build, Playwright | WebGL pixels, gestures, activation, keyboard, rotation and 3,001 positions |
| portable | Starter and Playwright | Set `PETAFAB_BROWSERS=chromium,firefox` for cross-engine input, resize and render checks. |
| type | Typography build, Playwright | Multilingual shaping, fallback, byte offsets, selection and rendering |
| editor | Editor build, Playwright | Full Goo comparisons, moving targets, undo, IME, guarded selection edits |
| gallery | Goobase build | Enki pin graph, catalog coverage, inspector pickers, Foil component regressions, retained filters, editors, overlays and tables |
| interaction | Goobase build, Playwright | Reflected actions, worker startup fallback, renderer handoff, pointer, selection and navigation |

Override build and driver paths with `STARTER_SITE`, `PERF_SITE`, `DOCS_SITE`, `PELAGIC_SITE`, `TYPE_SITE`, `EDITOR_SITE`, `GOO_WASM_SITE`. Set `PLAYWRIGHT_PACKAGE` and `CHROMIUM` for shared installations. The runner starts isolated servers on ephemeral loopback ports and stops them after each group. It reports individual failures and exits nonzero if any fail.

The registry check verifies module ownership, root order, local documentation links, Eden browser assets and test registration. Run `x/eden-foil-test` separately for the [native publication path](#shrine-publication). The [Foil group](DEVELOPING.md#choose-the-smallest-useful-test) runs named cases before export. The gallery and interaction groups use the deployed pin.

Set `GOO_SCREENSHOTS=.check/goobase-shots` when running `check interaction` to [capture each route](../goo/wasm/test-gallery-visual.mjs) at desktop and phone widths. Set `PETAFAB_TEST_WEBGPU=1` to require WebGPU loss recovery and compare WebGPU and WebGL 2 pixels. See [Goo](../goo/README.md) for the compiler and differential suites.

### Native iOS Simulator

Package the same exported vector site as a UIKit application with the
[Apple toolchain](#apple-offscreen-probe) below. Use the directory containing
`site.pin.json` and `assets/paths.json`. For an existing, booted Tomacco phone
named `mondoprobe`, run from the Shrine root

```sh
extras/mounts/petafab-engine/native/build-metal app .check/ios-app "$site"
tomaccoctl call ios.sim.install_app "$(jq -nc --arg path "$PWD/.check/ios-app/Mondo.app" \
    '{device:"sim:mondoprobe",path:$path,bundle_id:"org.axsys.mondo"}')" --wait
```

[UIKit](native/uikit.mm) delivers contacts in safe-area points. Stages can
request [multiple pointers](DEVICES.md#multiple-pointers) at mount time.
Foil owns hit testing, scrolling and navigation. MetalKit requests a drawable
when the stage changes, using the [shared atlas encoder](native/atlas-metal.hpp)
at display resolution. Only the offscreen probe waits for readback.
This target builds a simulator app. Signing and physical iPhone deployment
are separate.

#### Goobase on the same phone

Use the [native gallery package](../goo/README.md#build-the-native-workspace)
containing `gallery.p6`, its root, matching generated headers, `paints.slang`,
fonts and images.
Set `PETAFAB_ROOT` to the renderer checkout with the SDL-independent
`shrine/scene_items.hpp`. The two apps have separate bundle IDs.

```sh
extras/mounts/petafab-engine/native/build-metal gallery .check/ios-app .check/goo-host
tomaccoctl call ios.sim.install_app "$(jq -nc --arg path "$PWD/.check/ios-app/Goobase.app" \
    '{device:"sim:mondoprobe",path:$path,bundle_id:"org.axsys.goobase"}')" --wait
```

[Goobase](native/goobase.hpp) opens the compiled Foil gallery in Enki and
uses the same retained frames, bindings and hit targets as the desktop driver.
[UIKit](native/gallery-view.hpp) supplies device samples, scroll momentum
and text entry. The [Foil gesture kernel](gesture_input.foil) owns capture,
tap recognition, scroll direction and cancellation for each contact.

The [gallery text stage](../petafab-goo/fonts.foil) publishes Goo's faces
through [`typeset/mount`](../petafab-type/text.foil). Prepared lines keep
their baselines. Raw multiline fields use the same Foil break function as
the Type and Editor mounts. The [shared shaper](native/typography.hpp)
retains the font sources, glyphs and UTF-8 stops together. The Apple
provider uses Core Text. Code font requests fall back to the bundled
monospace face. UIKit still handles the active field's native input.

The native drivers use the [Foil placement rule](../goo/placement.foil)
to choose cached coverage below 24 logical points and Slug for larger type
or magnification beyond 96 physical pixels. Add `goo_paint/bitmap` or
`goo_paint/slug` to an item's property row to override it. Both paths
consume the same positions. Only missing masks upload to the R8 array.
In Goobase on Metal, Core Text shapes the run and supplies each glyph's
outline once. The [Slang coverage pass](native/coverage.slang) uses the
same Slug bands as direct drawing. A tile describes a destination rectangle,
path transform, band mapping, first band and page. One workgroup fills
each new tile including its gutter. Changing ink or position reuses the
mask. A new pixel size reuses the outline and allocates a new tile.
Pinned paths use this same policy and coverage pass. The published outline
index identifies the shape across pages, independently of font glyph IDs.
Paths too large for a page go straight to Slug without evicting other tiles.

Mesh bindings use [viewport/local](../geometry/viewport.foil) on a host
without the actor service. The opening job publishes a private Enki session
to the main queue. A detached view ignores its completion. Slang prepares
picking and camera transforms on the CPU and renders the indexed color and
depth pass on Metal. Pass any number of packed `NAME.mesh` files after the gallery
package to include them in the bundle. For example, after running
[`petafab-sculpt --pack`](../goo/README.md) with key `bunny`, use
`native/build-metal gallery OUT PACKAGE .check/goo-sculpt/bunny.mesh`.
A fresh output includes only the named packs. Procedural terrain needs
none. See [provider resolution](../goo/COMPONENTS.md#resolve-service-dependencies). This fallback
does not provide remote actor sharing, the memory observer, live shader
compilation or file export.

For a physical iPhone use `native/build-metal gallery-device OUT PACKAGE
[ASSET.mesh|MAP.rgba ...]` with the same inputs. It produces an unsigned
ARM64 `OUT/Goobase.app` for iOS 27.0 or newer. Sign with a development
profile covering the phone before installing. The simulator binary targets
a different platform.

Each window retains its indexed pipelines and the last successfully
loaded immutable mesh up to 4 MiB. Each mount must still admit the asset.
Views share geometry within a binding and keep separate camera poses,
color and depth targets. Mesh patches, indexed draws and the enclosing
Goo frame run in order on one command buffer. Editable sessions stay
local to their binding.

The same `bunny.mesh` supplies Bunny Market and Field Journal. Those views
use the normals in the file and the [Foil model shader](../geometry/stl.foil).
Orbit and finish changes update draw parameters. For Materials, pass the
packed `NAME.rgba` files from [petafab-materials](../goo/bin/petafab-materials)
alongside the mesh. The build copies only explicitly named material packs. Use a fresh output directory when removing assets. A reused bundle containing unrequested meshes or textures fails validation.
Effects uses the published paint library on the button and both glyph paths.
Glass samples a snapshot taken just before the glass draw.

Run `native/build-metal bench-sim OUT PACKAGE` or `bench-mac` with the same
package used for the app. Both produce `gallery-bench`. On the target, run
`gallery-bench Goobase.app routes.txt 48` with one route per line, such as
`component/button` or `studio`. Each mode starts with a fresh cache.
Frames −2 and −1 are warmup. Rows marked `redraw` have no scroll range.
After the initial five-point capture, each measured scroll sends a contact
move through Foil and verifies the resulting offset. Timings include
the wait for Metal completion and exclude page initialization and display
presentation. Set `GOO_GEOMETRY` to the directory containing matching
`local.h` and `indexed-args.h` to reuse a previous kernel export.

Set `GOO_TRACE_METAL=1` to append commit time, GPU duration, quad count,
draw run count, new path bytes, allocated path bank bytes, uploaded and
resident image bytes, geometry upload bytes, scene draws, indexed pipeline
builds, page initialization time and indexed pipeline preparation time to
the CSV. Frame −2 records the
first draw. Its separate `mount` column includes synchronous resource
opening in the benchmark. The `pipeline` column is part of paint.
UIKit prepares the mesh and its pipeline together on the loading queue.
`tiles` counts newly rasterized masks. Times are microseconds. Commit is part of
`encode`. The GPU interval can overlap commit and the completion wait, so
do not add it to the frame total. A GPU duration of −1 means the driver
didn't report valid timestamps.

The Apple atlas uses a 4.25 MiB private path bank and a 2 MiB R8 array
when masks are needed. One Metal queue orders path copies, coverage writes
and draws across resets. Only appended bands and curves are copied.
Three staging slots hold quads, tile descriptors and new path data. A slot
is reused after its command buffer finishes. If all three are busy, Metal
retains a temporary set for that submission.

The [Metal image bank](native/image-metal.hpp) reads immutable bundle images
directly into staging buffers and copies them before drawing in the same
command buffer. Revisiting a page repeats Foil admission but reuses resident
pixels by bundle path. Each atlas caches up to 128 textures or 16 MiB of
RGBA pixels, evicting the least recently used first. Active pages and
in-flight draws can keep evicted textures alive until their last use.

For a focused check, put `market`, `journal`, `effects` and `materials` in the
routes file. Run with `GOO_VERIFY_RENDER=1` to print mounted provider reports
and fail on unserved rendering requirements. This checks the initial view
under each glyph policy. Actor observation is independent of rendering.

Set `GOO_RESIDENT=1` to measure navigation with one automatic renderer.
For example, use `market`, `journal`, `market` in that order. Trace the
first draw on each visit. Only the first should build a pipeline and
upload mesh bytes. Moving the camera can cause another scene render
without changing the geometry. Leave this option unset for cold tests.

### Apple offscreen probe

[build-metal](native/build-metal) cross-compiles an ARM64 command-line probe on Linux
with Tomacco's Darwin SDK, Clang, Slang, nlohmann/json and FreeType headers.
Set `SLANGC` if `slangc` is outside PATH. As on Linux, use `PETAFAB_ROOT`
for an existing NoGraphicsAPI checkout and `ENKI_ROOT` to override the lock.
Enki's Makefile generates its P6 headers with Python. Set `ENKI_GENERATED`
to an existing matching generated directory to reuse them.

```sh
native=extras/mounts/petafab-engine/native
"$native/build-metal" sim .check/ios
"$native/build-metal" mac .check/mac
```

Keep the two Metal files together with a site directory containing
`site.pin.json` and `assets/paths.json`. On macOS, from that folder, run
`./mount site 1280x800 key=ArrowRight 390x760` for the handbook.
For an x86Sim launch job place the files and site under `$HOME/mondo`
inside a dedicated guest. Enable Metal for the executable name with
`X86SIM_METAL=mount`. Pass the same arguments to the ARM64 simulator binary.
Each event writes a numbered, tightly packed RGBA8 file starting at `frame-0.rgba`.
Use `site=DIR` followed by a size to switch pins. Only run trusted mounts.

The [adapter](native/metal.mm) uses the same FoilStage, Paint, Slug and atlas
shader as Linux. It selects the indexed shader layout because the simulator
rejects nested Metal argument buffers. Enki's portable C sources compile to
Mach-O with the native session ABI. The simulator build masks PLAN pointer
tags before calls into host memory routines. It requires no browser runtime.
The probe waits for each IOSurface readback. It tests vector paint and stage
events, without UIKit, physical presentation or real-time pacing.
