# Developing with Petafab

[Start here](README.md) · [Foil API](API.md) · [Small application](../petafab-starter/README.md) · [Performance](../petafab-perf/README.md) · [Wayland traces](RESIZE.md)

Run commands from the Shrine root. The [toolchain](#toolchain) depends on the target.

## Pick a starting point

```sh
dev=extras/mounts/petafab-engine/dev
"$dev" --list
"$dev" starter
```

Open [the preview](http://127.0.0.1:8775/). Pass a different port after
the example name to serve a second preview. Stop with Ctrl+C. To build
a static site without serving it use `"$dev" --build starter .check/my-site`.
Run `"$dev" .check/my-site` to add [the monitor](../petafab-perf/README.md)
in a disposable preview. The original site stays unchanged.

| Example | Start here |
| --- | --- |
| `starter` | [Handle pointer and keyboard input](../petafab-starter/counter.foil) or [run headlessly](../petafab-starter/README.md) |
| `editor` | [Edit while layout moves](../petafab-editor/README.md). Use `--live editor` to [attach Eden](../petafab-live/README.md) |
| `type` | [Shape multilingual text](../petafab-type/README.md) |
| `handbook` | [Reflow retained text](guide.foil) |
| `pelagic` | [Combine gestures, animation and shaders](../pelagic/README.md) |
| `gallery` | [Inspect a Goobase component](../petafab-goo/README.md) and [edit its Grove model](../goo/COMPONENTS.md#reduce-a-grove-record) |

For the native gallery, [fetch the pinned renderer and build `example_goo_atlas`](../goo/README.md#build-the-native-workspace) first. Stop after the CMake build. The [Goobase launcher](../goo/bin/petafab-gallery) uses that executable.

```sh
gallery=extras/mounts/goo/bin/petafab-gallery
"$gallery" --page journal
"$gallery" --paint-repl
```

The first command opens Field Journal. The second opens the [Aurora shader editor](../goo/README.md#edit-aurora-live). Use `"$gallery" --help` for all gallery options.

### Create an application

```sh
dev=extras/mounts/petafab-engine/dev
"$dev" --new sketch-book
"$dev" sketch-book
```

Edit `extras/mounts/sketch-book/main.foil` and restart the preview.
The only other file is `mount.json`. The mount name becomes the Foil namespace
with dashes replaced by underscores. Use an unused name.

```sh
"$dev" --build sketch-book .check/sketch-book
"$dev" --inspect .check/sketch-book
"$dev" --repl sketch-book
```

Inspection reads the exported pin. Pass a second site to find the first
changed subgraph. The REPL mounts the current sources in its own Eden world.
Try one activation at the prompt. This returns the new token `"1|"`.

```foil
(grove_dev/text (grove_dev/field "token" (sketch_book/program "" "activate" "0" "0" "add" "1" "360" "640" "")))
```

For a browser preview with Eden inspection, run `"$dev" --live sketch-book` and follow
the printed [pairing instructions](../petafab-live/README.md#select-and-replace).

For [native Linux](README.md#native-linux), run `"$dev" --native sketch-book` or reuse the same pin with `"$dev" --native .check/sketch-book`.

### Choose a mount

Keep an application in its own mount. Import the smallest layer that supplies its inputs.

- [goo-paint](../goo-paint/README.md) supplies measurements, controls and local paint. [goo](../goo/README.md) supplies components and workspaces.
- [petafab-engine](API.md) hosts a stage. [petafab-goo](../petafab-goo/README.md) adapts the gallery to that stage. [petafab](../petafab/README.md) is the separate Eden editor service.
- [geometry](../geometry/README.md) owns immutable scene data. Use [render](../render/README.md#liquid-glass-studio) when an effect samples another pass. See [glass.foil](../render/glass.foil) for a working graph.

| Goal | Source to read | Command |
| --- | --- | --- |
| Inspect inherited fields and projection reads | [Grove card](../petafab-card/README.md) | `x/eden-foil --mount petafab-card --mount petafab-live --repl` |
| Keep drafts and focus across virtual pages | [Workspace](../goo/workspace.foil) and [cases](../goo/workspace_tests.foil) | `extras/mounts/goo/wasm/compile-pin --test goo_app/workspace_tests` |
| Reuse measured paragraphs around an interactive model | [Field Journal](../goo/README.md#field-journal) and [measurement tests](../goo/journal_tests.foil) | `FOIL_MOUNT=petafab-editor extras/mounts/goo/host/export-pin --test goo_app/journal_tests` |
| Place an anchored panel or scroll a filtered list | [Geometry](../goo/placement.foil) and [catalog](../goo/catalog_scene.foil) | `extras/mounts/petafab-engine/check --build gallery` |
| Test a prepared control in Foil | [Story fixture](../goo/styled_fixture_tests.foil) and [interactions](../goo/styled_tests.foil) | `extras/mounts/goo/wasm/compile-pin --test goo_app/styled_tests` |
| Check the native renderer toolchain | [Native setup](../geometry/README.md#start-with-a-live-property) | `extras/mounts/geometry/device/check --doctor` |
| Sample a live camera texture in five Goo controls | [Foil view](../render/universe.foil) and [offscreen test](../geometry/README.md#switch-a-running-simulation-through-eden) | `extras/mounts/geometry/device/check --switch` |
| Compare native and WASM preparation | [Build the runner and replay the same resize sequences](../goo/RETENTION.md#compare-native-and-wasm-preparation) | [Foil workload](../goo/resize_bench.foil) |
| Edit a shared GPU material from Eden | [Slots](../geometry/finish.grove), [bindings](../geometry/particles.foil) and [live edits](../render/README.md#editing-a-shared-field) | `extras/mounts/geometry/device/check --play` |
| Publish a closure and HTTP routes in Eden | [Publisher](mount.foil) and [exporter](bundle.foil) | `x/eden-foil --mount petafab-engine --port 8772` |
| Test passes and materials without a GPU | [Graph tests](../render/tests.foil) | `extras/mounts/geometry/device/check --foil` |
| Run an offscreen material proof | [STL and steel map setup](../render/README.md#run) | `extras/mounts/render/check "$RABBIT_STL"` |

## Where to put a change

Follow a value from its declaration to the device. The shared finish is
a small example that also exercises both cameras.

1. **Name the property in Grove.** Declare an `@slot` with its units and
   meaning, then expose its root in the [mount manifest](../geometry/mount.json).
   Each application chooses its own path. Mounting a name gives it an
   identity. An editor still needs an authorized actor and a current revision.
2. **Define the behavior in Foil.** [particles/finish](../geometry/particles.foil)
   maps each path to its owner and range. [arena/values](../geometry/scene.foil)
   groups initializers by owner. A mouse drag belongs to a single view,
   while a material edit goes to the shared actor. Test this distinction
   with ordinary Foil values first.
3. **Use reflection at installation.** Slang describes the physical
   layout. [live/pack](../render/live.foil) resolves names, typed links
   and offsets once per migration. A scalar edit can then use a pinned
   writer. For a new effect see the [studio](../render/studio.foil) and
   its [pass declarations](../render/glass.foil).
4. **Verify the boundary.** Run `--foil` for the rules, then `--material`
   for GPU readback. Check that a rejected edit preserves the old value,
   that both cameras see a shared edit and that camera motion changes
   only one view. Native code owns platform events, shader compilation,
   GPU addresses, resource lifetime and submission.

For a GUI-only change, follow the same split using [workspace state](../goo/workspace_host.foil)
or [gallery search](../goo/catalog.foil). Keep hit testing and display
geometry in agreement by projecting both from the same Foil state.
Compare a retained update with full preparation before measuring it.

## Toolchain

- **Static sites** use Bash, jq, GNU coreutils and Nix with access to the locked Enki sources. The first build may need the network. [compile-pin](../goo/wasm/compile-pin) uses native Wisp and the WASM interpreter from the same lock. [export-pin](../goo/host/export-pin) stages the declared dependencies, [Wisp](../goo/host/export.rvr) compiles the selected entry and [pack](../goo/host/pack.c) encodes it directly from the Enki store. Work directories live under `.check`. A finished site needs an HTTP server with correct module and WASM MIME types.
- **Eden** can use a matching native Wisp supplied via `WISP` and the checked-in browser interpreter. It needs neither Node nor Python for the handbook server. The integration client uses Node.
- **Browser tests** need Playwright and Chromium. For a private install, use the commands below. With an existing browser set `CHROMIUM` to its executable. `PLAYWRIGHT_PACKAGE` can point at an absolute package directory.
- **[Native Linux](README.md#native-linux)** needs a Wayland session and a GPU meeting NoGraphicsAPI's Vulkan requirements. Run `extras/mounts/goo/host/renderer --fetch` to obtain the pinned renderer, or set `PETAFAB_ROOT` to your checkout. The [build](native/build) uses Nix, CMake, a C++20 compiler, Slang and SPIR-V tools. Install the [development dependencies](native/CMakeLists.txt) for Vulkan, FreeType, nlohmann_json, pkg-config, Wayland client, cursor, scanner, protocols and xkbcommon.
- **Native builds** share [one CMake configuration](../goo/host/configure). It reads Slang and Vulkan header paths from the renderer’s `build-goo/CMakeCache.txt` when present. Set `SLANGC` or `Vulkan_INCLUDE_DIR` to override those paths. Run `extras/mounts/geometry/device/check --doctor` to compile the Slang reflection tool without opening a window.
- **[iOS](README.md#goobase-on-the-same-phone)** uses the same published gallery package. Choose `gallery` for the simulator or `gallery-device` for a physical phone. Signing happens separately.
- **Native text** requires HarfBuzz 7+ and ICU (`icu-uc`) on Linux or Core Text on Apple. Nix fetches the [locked fonts](../petafab-type/fonts.nix) for Type and Editor. Set `PETAFAB_FONTS` to an existing site containing `assets/type` for offline packaging. Browser builds use npm with install scripts disabled. The default outline profile skips the extra fonts.
- **Goobase comparison suites** use the prepared Goo profile of the stage. Rebuilding the gallery additionally requires the shader toolchain described in [Goo](../goo/README.md#run-goobase-from-foil). Set `SLANGC` if the compiler is outside PATH and the adjacent NoGraphicsAPI build.

```sh
engine=extras/mounts/petafab-engine
npm install --prefix .check/petafab-tools playwright
.check/petafab-tools/node_modules/.bin/playwright install chromium
export PLAYWRIGHT_PACKAGE="$PWD/.check/petafab-tools/node_modules/playwright"
"$engine/check" --build unit studio guide browser
```

## Choose the smallest useful test

Run `extras/mounts/petafab-engine/check foil` for a fresh native Wisp evaluation of the registered Foil cases. The command uses `WISP` when set, otherwise the Enki lock. It shares mount staging with static export and calls Shrine's `foil-test-runner`. It does not need a browser, Python, installed fonts or a deployed site. For a single suite use `FOIL_MOUNT=petafab-editor extras/mounts/goo/wasm/compile-pin --test petafab_editor/tests`.

| What could break | Where to check it |
| --- | --- |
| Model transitions, action availability, projection or layout | Write a `testing/case` in a mount test module. Examples include [control permissions](tests.foil), [full vs retained layout](../petafab-editor/tests.foil) and [prepared catalog bindings](../goo/base_tests.foil). |
| Compiler or wire format | Compare independent producers and consumers. Keep the Enki pin, codec, session isolation, replay and retained projection checks at that boundary. |
| Browser or native behavior | Test the actual device, event delivery, glyphs, clipboard, GPU or accessibility client. A check on a Foil value alone cannot observe those effects. |
| Timing or transport | Use independent clocks, application processes and compositor feedback. These probes can measure the implementation without adding counters to production Foil. |

Register a runnable Foil suite once under `tests` in its mount manifest.
Export a `tests` row of named cases. Each case must produce at least one check.
[The runner](check) reads declared suites from the Petafab mounts, Actors,
Geometry, Goo, Goo Paint, Pelagic, Profiler and Profiler View. It stages dependencies
together under the editor and profiler view mounts. The standalone Petafab
world runs separately.
Use `check --list` to see the selected modules. The gallery group also
opens every published inspector and compares the mounted stories with
the [Goobase route inventory](../goo/wasm/gallery-fixture.mjs).

For a platform probe that needs prepared input, export a pure Foil function
returning `str` with `goo/host/export-pin OUTPUT MODULE ENTRY --text`. It takes
`unit` by default. Set `FOIL_TEXT_ARGS` to a JSON array of nonnegative integers
up to 2⁵³ − 1 to supply a `row[nat]`. The [virtual page benchmark](../goo/workspace_tests.foil)
publishes expected cache hits alongside each event. The [gallery sweep](../goo/RETENTION.md#compare-native-and-wasm-preparation)
feeds identical events to two clocks. These test modules stay outside the
application's published roots.

Each Wisp process shares one compilation cache and deadline across its
Foil suites. The default limit is 15 minutes for one suite and an hour for
a batch. Set `GOO_TEST_TIMEOUT` in seconds to override it. For a focused
rerun, pass the last reported module to `compile-pin --test` with the
corresponding mount, for example
`FOIL_MOUNT=goo extras/mounts/goo/wasm/compile-pin --test goo_app/catalog_tests`.

For a helper shared by tests, add its source path to `files` and import it from
a suite. For example, [the Goo manifest](../goo/mount.json) maps
`src/foil/goo_app/placement_oracle.foil` to [the oracle](../goo/placement_oracle.foil).
[The placement suite](../goo/placement_tests.foil) imports it. The runner checks
that helpers are reachable and that production modules stay independent of tests.

## Package a stage

The [starter descriptor](../petafab-starter/mount.json) declares a public module and its dependency on `petafab-engine`. Give each module a flat source file and a matching `["lib", module]` root. Register tests separately under `tests`.

`dev` discovers the optional `surface` hook in each manifest. It names a Foil export.

```json
{"surface": {"module": "petafab_starter/counter", "entry": ["counter", "program"]}}
```

The entry takes [nine stage arguments](API.md#input). Set `surface.factory` to
`true` for a [closure built by applying the entry to zero](mount.json).
List extra filenames from the mount's `assets/` directory in
[`surface.assets`](../pelagic/mount.json). A direct `petafab-type` dependency
includes Unicode support. Use an empty output directory and keep the notices.

Serve a site with `node extras/mounts/goo/wasm/serve.mjs .check/sketch-book 8776`. A deployable site contains `index.html`, `engine/`, `assets/`, `enki.mjs`, `site.pin.json` and `wisp.wasm`. Deploy a complete directory together, especially after changing the ABI. The preview's two frames and sampler belong only in development.

If only the web driver changed, `extras/mounts/petafab-engine/install-web .check/sketch-book` refreshes the shell, vector layer and PLAN adapter. Rebuild the site for changes to Foil, Wisp or application assets. Restart Eden to refresh its snapshot.

## Follow a frame

On [Linux](native/main.cpp), [Wayland](native/window.hpp) sends input to the [Enki stage](native/stage.hpp). The [paint traversal](native/paint.hpp) turns the retained list into quads, reusing the Slug outlines uploaded at startup. NoGraphicsAPI submits a draw for a nonempty frame and waits for the previous use of a frame slot before writing it again.

The browser follows the same Foil event contract.

1. [Boot](browser/boot.mjs) loads the pin and WASM interpreter in parallel. Each stage owns its program. Open another instance for another independent session.
2. [The host](browser/host.mjs) loads the manifest's paths and textures and calls `resize`. The first resize produces `init`. Applications can return plate replacements inline or supply a complete `layout` before each resize.
3. [The device bridge](browser/devices.mjs) sends logical coordinates, modifiers and device details. The application handles the sample synchronously. Apply capture, input consumption and single-use effects to that event. Only the last token, retained items, controls, runs and plates cross the next dispatch.
4. A request for `tick` schedules a Foil clock sample. A shader can keep drawing with `animate` while reusing the vector surface. A clean vector-only hover needs no new browser draw. After invalidation the host repaints the retained list.
5. [The vector layer](vector.mjs) traverses paint in order. The shader runs behind the vectors. Browser size changes and the next paint share one callback so a cleared canvas is never deliberately exposed between them.
6. Call `close()` when disposing a host. Browser listeners, outstanding animation work, audio, GPU objects and the PLAN program share this lifetime.

## Extend a driver

| Change | Update together | Regression to keep |
| --- | --- | --- |
| Device sample | [Foil event](stage.foil), [browser encoding](core.mjs), [browser events](browser/devices.mjs), [Wayland](native/window.hpp) | Exact encoding, pointer identity, cancellation, touch and keyboard |
| Vector primitive | [Foil paint helpers](stage.foil), [browser](vector.mjs), [Linux](native/paint.hpp), [contract](API.md) | Check pixels at two sizes in each supported driver |
| Typeface | [Metrics](letters.foil), [outlines](assets/paths.json), licenses | Advance and outline indices, line breaks and translated offsets |
| Shader uniform | [Packet](core.mjs), [WebGL](browser/gpu.mjs) | Physical size, sampler indices, fallback and reduced motion |
| Browser module | [Static installer](install-web), flat asset alias and [Eden manifest](mount.json) | `check unit` followed by `x/eden-foil-test` |
| Observer or benchmark | [Stage](core.mjs), [sampler](../petafab-perf/meter.mjs), [timing probe](bench-resize.mjs) | Deterministic clock, idle, coalesced inputs and no self-sampling |

For incompatible changes, introduce a new manifest version and validate it in the host. Test each affected profile. The gallery uses prepared Goo scenes. The retained editor uses vector paint. Explorer and the Eden editor have separate integrations.

## Debugging

| Symptom | First check |
| --- | --- |
| Module or entry missing | Verify the dependency, module path, root, namespace and entry. For a factory verify that applying zero returns the dispatcher. |
| Pin loads but execution fails | Check the manifest version, all nine string arguments and returned token. Run the headless example before looking at graphics. |
| Bare or stale site | Use HTTP and the trailing slash. Check pin and WASM requests. Rebuild after changing Foil. A running Eden world serves its existing snapshot. |
| Missing text | Declare `paths.json`. Send the complete run table before referencing a run ID. Each supplied table replaces its predecessor. The default profile covers printable ASCII. For other scripts, enable [Unicode typography](../petafab-type/README.md). |
| Press gets stuck | Pair capture with release and cancellation. Cancel on focus loss or a geometry change. Verify the stored pointer ID. |
| Shader fallback | Check `host.backend` and `host.fallback`. Supply [authored variants](DEVICES.md#webgpu-variant) for the intended targets and a `still` index for devices without a suitable pass. |
| A low CPU p95 still feels slow | Compare scheduling wait, renderer work and [actual presentation](RESIZE.md). The monitor does not read GPU timestamps. |
| Fixture missing or outdated | Use `check --build` with the selected [test groups](README.md#testing). Reuse the resulting builds for the next `check`. |
