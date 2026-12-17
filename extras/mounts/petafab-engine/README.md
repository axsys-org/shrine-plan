# Petafab engine

Build a Foil application once and run the same pin in a browser or an SDL window. The [handbook](guide.foil) runs on this engine. [Pelagic](../pelagic/README.md) adds touch gestures, a shader, photos and a field guide.

[Quickstart](#quickstart) · [Developer guide](DEVELOPING.md) · [API](API.md) · [Runtime reflection](REFLECTION.md) · [Device events](DEVICES.md) · [Performance](../petafab-perf/README.md) · [Testing](#testing) · [Platform status](#platform-status)

For native GPU work start with the [Foil and Grove walkthrough](DEVELOPING.md#where-to-put-a-change).
It follows a property from its slot to a live shader and includes a
[GPU-free test command](../geometry/README.md#start-with-a-live-property).
For a data-backed GUI, see [adding a workspace](../goo/README.md#add-a-workspace-from-an-ordinary-mount).

## Quickstart

From the Shrine root with Bash, Node and Nix installed, start the [counter](../petafab-starter/counter.foil) with the [live performance panel](../petafab-perf/README.md).

```sh
extras/mounts/petafab-engine/dev
```

Open [the local preview](http://127.0.0.1:8775/). Click **Add one**, release outside the button or press Enter. Use the panel to pause sampling, reset statistics or change the CPU budget. Press Ctrl+C to stop. Try `dev editor` for a live selection, `dev type` for multilingual shaping, `dev gallery` for Goobase, `dev pelagic` for a continuous animation or `dev handbook` for text reflow. The [live session inspector](REFLECTION.md) can follow focus and invoke current actions. To operate the preview from a [Foil prompt](../petafab-live/README.md), use `dev --live editor`. The monitor is packaged separately from the deployed app.

Read [the starter walkthrough](../petafab-starter/README.md) to build your own mount. The [developer guide](DEVELOPING.md) covers packaging, driver changes, debugging and headless execution.

### Run the handbook in Eden

Run the handbook in a disposable Eden world. The launcher uses Bash, GNU tools and flock on Linux. It resolves Wisp from the Enki revision in flake.lock using Nix. Set `WISP` to the matching binary to skip Nix. The mount ships the browser runtime and packages its program during publication.

```sh
x/eden-foil --mount petafab-engine --port 8772
```

Open [the handbook in Eden](http://127.0.0.1:8772/petafab-engine/). Keep the trailing slash for relative asset URLs. Eden serves the site directly. Press Ctrl+C in the launching terminal to stop it. Wisp listens on all IPv4 interfaces, so use a trusted network or restrict incoming access to this port.

### Static builds

Standalone builds use Node and Nix. Use a separate directory for each application.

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

### SDL desktop shell

Use `--perf` with the SDL launcher for a periodic [submission summary](../petafab-perf/README.md#other-hosts). The optional SDL driver needs a C++17 compiler, Node development headers, pkg-config, SDL3 and nlohmann_json. GLES 3 enables custom GLSL passes when available. See [backend selection](DEVICES.md) for the WebGPU, Vulkan, Metal and software paths. Set `NODE_HEADERS` to the directory containing node_api.h when using a separate development package. This target uses the optional Skia package.

```sh
engine=extras/mounts/petafab-engine
npm install --prefix "$engine" --include=optional
"$engine/sdl/build" .check/goo-sdl
node "$engine/sdl/run.mjs" .check/pelagic --driver .check/goo-sdl/goo-sdl.node
```

Substitute `.check/petafab-docs` to open the handbook. For a deterministic single-frame capture without a visible desktop, run

```sh
SDL_VIDEODRIVER=offscreen node extras/mounts/petafab-engine/sdl/run.mjs \
  .check/pelagic --driver .check/goo-sdl/goo-sdl.node --capture .check/frame.png
```

## Architecture

| Owner | Responsibility |
| --- | --- |
| [Goo paint](../goo-paint/README.md) | Basic paint records shared with the [Goo library](../goo/README.md). |
| [Stage](stage.foil) | Device samples, vector commands, retained plates and texture bindings. |
| [Geometry](../geometry/README.md) | Pinned points and connectivity. The [stage adapter](geometry.foil) prepares contours for repeated strokes. |
| [Reflection](reflection.foil) | Foil projects permitted fields and actions and validates each invocation. [The host](core.mjs) binds the resulting templates to the current controls and revision. |
| [Unicode profile](../petafab-type/README.md) | Opt-in shaping, bidirectional runs, fallback fonts, grapheme-aware selections and Foil break policy. |
| [Outline profile](letters.foil) | Pen positions, line breaking and vector instances for four bundled outline banks. |
| [Session](core.mjs) | Calls the pin, retains plates and paint, passes the same uniforms to both drivers. |
| [Browser](browser/host.mjs) | Pointer and keyboard transport, accessibility mirror, audio, Canvas 2D, WebGPU and WebGL 2. |
| [SDL](sdl/host.mjs) | Node hosts the same WASM evaluator. A [Node-API adapter](sdl/device.cpp) owns the window, event queue and SDL or GLES presenter. Skia fills the shared vector commands. |
| [Application](../pelagic/dive.foil) | State, hit tests, input policy, navigation, typography, layout and effects. |

`petafab-engine` is a version-1 Shrine source mount. It depends on [goo-paint](../goo-paint/README.md) and [geometry](../geometry/README.md). The separate `pelagic` mount depends on `petafab-engine`. These are source registrations. The web build exports a PLAN closure and copies the platform runtime separately. The handbook is a separate entry and the build includes only the selected entry's closure.

The [retained two-field editor](../petafab-editor/README.md) and [Goobase](../petafab-goo/README.md) use the same stage entry and inspection API. The editor shares the Goo data model with the separate [Eden editor](../petafab/mount.json). The gallery uses its richer prepared scene profile with NoGraphicsAPI or the browser GPU renderer. SDL draws the vector profile with an optional full-screen shader pass.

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

| Target | Exercised | Outstanding |
| --- | --- | --- |
| Chromium desktop | Real browser input, offline interaction after load, vector output, WebGPU device loss, WebGL 2 fallback | Firefox, Safari, screen reader review |
| Mobile browser | Chromium emulation, touch, cancellation, portrait and landscape, narrow navigation, simulated insets and keyboard, Chromium IME events | Physical phones, platform keyboards and assistive technology |
| Linux SDL | Offscreen Vulkan, GLES and software rendering, framebuffer readback, same pin at two sizes, device binding build | Physical SDL input and touch, accessibility, audio and link integration |
| Native Android, iOS, macOS and Windows | No platform release tested here | Platform packages, window lifecycle, graphics drivers and device validation |

The stock SDL launcher has no audio or browser link handler. The browser provides both. The opt-in [Unicode profile](../petafab-type/README.md) includes a finite set of fonts and monochrome emoji. See [the device matrix](../goo/PLATFORMS.md) for separate evidence from the editor and Explorer.

## Testing

Start with `check unit` for a dependency-free Node check. With [Playwright installed](DEVELOPING.md#toolchain), use `--build` on the first run or after changing Foil. Subsequent runs can reuse the same sites.

```sh
engine=extras/mounts/petafab-engine
"$engine/check" --list
"$engine/check" unit
"$engine/check" foil
"$engine/check" --build studio guide browser
"$engine/check" --build sdl type editor
"$engine/check" --build gallery interaction
"$engine/check" all
```

| Group | Requires | Checks |
| --- | --- | --- |
| foil | Node and Wisp | Native Foil tests for reflection, the editor, Goo preparation and catalog behavior |
| unit | Node | Mount inventory, isolated stage state, device encoding, retained paint, uniforms and cleanup |
| live | Editor and monitor builds, Wisp, Playwright | Foil discovery, real selection, Unicode replacement, two windows, stale tickets and disconnects |
| studio | Starter and monitor builds, Playwright | Headless dispatch, real pointer capture, keyboard, cursor-only reuse, pause, resume and budget changes |
| guide | Handbook build, Playwright | Sidebar, touch menu, article width, rotation and scroll |
| browser | Pelagic build, Playwright | WebGL pixels, gestures, activation, keyboard, rotation and 3,001 positions |
| sdl | Pelagic build, driver and Skia | Offscreen pixels, navigation and vector upload reuse |
| type | Typography build, Playwright, optional SDL driver | Multilingual shaping, fallback, byte offsets, selection and rendering |
| editor | Editor build, Playwright | Full Goo comparisons, moving targets, undo, IME, guarded selection edits and optional SDL readback |
| gallery | Goobase build | Enki pin graph, descriptors, Foil component regressions, retained filters, editors, overlays and tables |
| interaction | Goobase build, Playwright | Reflected actions, worker startup fallback, renderer handoff, pointer, selection and navigation |

Override build and driver paths with `STARTER_SITE`, `PERF_SITE`, `DOCS_SITE`, `PELAGIC_SITE`, `TYPE_SITE`, `EDITOR_SITE`, `GOO_WASM_SITE` and `GOO_SDL_DRIVER`. Set `PLAYWRIGHT_PACKAGE` and `CHROMIUM` for shared installations. The runner starts isolated servers on ephemeral loopback ports and stops them after each group. It reports individual failures and exits nonzero if any fail.

The registry check verifies ownership, local documentation links, Eden browser asset mappings and test registration. Run `x/eden-foil-test` separately for the [native publication path](#shrine-publication). The [Foil group](DEVELOPING.md#choose-the-smallest-useful-test) runs named cases in the checkout before export. The gallery and interaction groups use the deployed pin. Set `PETAFAB_TEST_WEBGPU=1` to require WebGPU loss recovery and compare WebGPU and WebGL 2 pixels. The existing Goo compiler and differential suites have their own [test commands](../goo/README.md).
