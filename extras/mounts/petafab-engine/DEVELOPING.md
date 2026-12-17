# Developing with Petafab

[Start here](README.md) · [Foil API](API.md) · [Small application](../petafab-starter/README.md) · [Performance](../petafab-perf/README.md) · [Wayland traces](RESIZE.md)

Run commands from the Shrine repository root. Keep your application in a sibling mount. The browser and SDL examples share a stage entry and Wisp session adapter. The native scene examples use a Foil actor and NoGraphicsAPI.

## Pick a starting point

| Goal | Source to read | Command |
| --- | --- | --- |
| Build a control with pointer capture and keyboard activation | [Counter](../petafab-starter/counter.foil) | `extras/mounts/petafab-engine/dev` |
| Run a pin with no window, GPU or HTTP | [Headless counter](../petafab-starter/headless.mjs) | `extras/mounts/petafab-starter/build && node extras/mounts/petafab-starter/headless.mjs` |
| Reflow retained text at a breakpoint | [Handbook](guide.foil) and [outlines](letters.foil) | `extras/mounts/petafab-engine/dev handbook` |
| Combine graphics, gestures and animation | [Pelagic](../pelagic/README.md) | `extras/mounts/petafab-engine/dev pelagic` |
| Edit text while the next field moves | [Editor](../petafab-editor/README.md) | `extras/mounts/petafab-engine/dev editor` |
| Shape multilingual text | [Type profile](../petafab-type/README.md) | `extras/mounts/petafab-engine/dev type` |
| Operate a browser or SDL window from Eden | [Live sessions](../petafab-live/README.md) | `extras/mounts/petafab-engine/dev --live editor` |
| Inspect inherited fields and projection reads | [Grove card](../petafab-card/README.md) | `x/eden-foil --mount petafab-card --mount petafab-live --repl` |
| Inspect and invoke prepared controls | [Gallery](../petafab-goo/README.md) and [reflection](REFLECTION.md) | `extras/mounts/petafab-engine/dev gallery` |
| Keep drafts and focus across virtual pages | [Workspace](../goo/workspace.foil) and [cases](../goo/workspace_tests.foil) | `extras/mounts/goo/wasm/compile-pin --test goo_app/workspace_tests` |
| Place an anchored panel or scroll a filtered list | [Geometry](../goo/placement.foil) and [catalog](../goo/catalog_scene.foil) | `extras/mounts/petafab-engine/check --build gallery` |
| Test a prepared control in Foil | [Story fixture](../goo/styled_fixture_tests.foil) and [interactions](../goo/styled_tests.foil) | `extras/mounts/goo/wasm/compile-pin --test goo_app/styled_tests` |
| Profile a static build locally | [Monitor](../petafab-perf/README.md) | `extras/mounts/petafab-engine/dev .check/my-site` |
| Check camera, GPU graph and render pass behavior without a GPU | [Geometry](../geometry/tests.foil) and [render](../render/tests.foil) | `extras/mounts/geometry/device/check --foil` |
| Check the native renderer toolchain | [Native setup](../geometry/README.md#start-with-a-live-property) | `extras/mounts/geometry/device/check --doctor` |
| Edit a shared GPU material from Eden | [Slots](../geometry/finish.grove), [bindings](../geometry/particles.foil) and [live edits](../render/README.md#editing-a-shared-field) | `extras/mounts/geometry/device/check --play` |
| Publish a closure and HTTP routes in Eden | [Publisher](mount.foil) and [exporter](bundle.foil) | `x/eden-foil --mount petafab-engine --port 8772` |

The `dev` commands serve [the preview](http://127.0.0.1:8775/) on loopback. Use one at a time or pass a different port as the last argument. A preview is a snapshot. Restart after edits. Eden has its own [network and publication model](README.md#shrine-publication).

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
- **SDL** needs [the desktop dependencies](README.md#sdl-desktop-shell). If headers are separate, set `NODE_HEADERS` to the directory that contains `node_api.h`. The Skia package must resolve from [sdl/host.mjs](sdl/host.mjs). The engine runs the same exported WASM pin under Node.
- **Editor and type** use npm to install the [locked shaping and font packages](../petafab-type/package-lock.json) with install scripts disabled. The default outline profile skips this step.
- **Goobase comparison suites** use the prepared Goo profile of the stage. Rebuilding the gallery additionally requires the shader toolchain described in [Goo](../goo/README.md#run-goobase-from-foil). Set `SLANGC` if the compiler is outside PATH and the adjacent NoGraphicsAPI build.

```sh
engine=extras/mounts/petafab-engine
npm install --prefix .check/petafab-tools playwright
.check/petafab-tools/node_modules/.bin/playwright install chromium
export PLAYWRIGHT_PACKAGE="$PWD/.check/petafab-tools/node_modules/playwright"
"$engine/check" --build unit studio guide browser
```

## Choose the smallest useful test

Run `extras/mounts/petafab-engine/check foil` for a fresh native Wisp evaluation of the registered Foil cases. The command uses `WISP` when set, otherwise the Enki lock. It shares mount staging with static export and calls Shrine's `foil-test-runner`. It does not need a browser, SDL, Python, installed fonts or a deployed site. For a single suite use `FOIL_MOUNT=petafab-editor extras/mounts/goo/wasm/compile-pin --test petafab_editor/tests`.

| What could break | Where to check it |
| --- | --- |
| Model transitions, action availability, projection or layout | Write a `testing/case` in a mount test module. Examples include [control permissions](tests.foil), [full vs retained layout](../petafab-editor/tests.foil) and [prepared catalog bindings](../goo/base_tests.foil). |
| Compiler or wire format | Compare independent producers and consumers. Keep the Enki pin, codec, session isolation, replay and retained projection checks at that boundary. |
| Browser or native behavior | Test the actual device, event delivery, glyphs, clipboard, GPU or accessibility client. A check on a Foil value alone cannot observe those effects. |
| Timing or transport | Use independent clocks, application processes and compositor feedback. These probes can measure the implementation without adding counters to production Foil. |

Register a runnable Foil suite once under `tests` in its mount manifest.
Export a `tests` row of named cases. Each case must produce at least one check.
[The runner](check) reads the suites from Geometry, Goo, Petafab Engine and
Petafab Editor. Use `check --list` to see the selected modules.

For a helper shared by tests, add its source path to `files` and import it from
a suite. For example, [the Goo manifest](../goo/mount.json) maps
`src/foil/goo_app/placement_oracle.foil` to [the oracle](../goo/placement_oracle.foil).
[The placement suite](../goo/placement_tests.foil) imports it. The runner checks
that helpers are reachable and that production modules stay independent of tests.

## Package a stage

The [starter descriptor](../petafab-starter/mount.json) declares the module and its dependency on `petafab-engine`. Keep module source files flat. Each public module has one matching `["lib", module]` root. Register Foil tests separately under `tests`. A test module must never be imported by production code.

```sh
engine=extras/mounts/petafab-engine
"$engine/build" petafab-starter petafab_starter/counter counter/program .check/counter
"$engine/build" petafab-engine petafab_engine/guide handbook/program .check/guide --factory
"$engine/build" pelagic pelagic/dive pelagic/program .check/ocean extras/mounts/pelagic/assets/*.webp
```

The arguments are mount, module path, Foil entry and output directory. A direct entry takes the [nine stage arguments](API.md#input). With `--factory` the exporter applies the entry to zero first. The returned closure captures values such as prepared glyph runs. Additional files go into `assets/` by basename. Use unique names and an empty, application-specific directory. Keep the font and runtime notices with the application.

Serve a site with `node extras/mounts/goo/wasm/serve.mjs .check/counter 8776`. A deployable site contains `index.html`, `engine/`, `assets/`, `enki.mjs`, `site.pin.json` and `wisp.wasm`. Deploy a complete directory together, especially after changing the ABI. The preview's two frames and sampler belong only in development.

If only the web driver changed, `"$engine/install-web" .check/counter` refreshes the shell, vector layer and PLAN adapter. Rebuild the site for changes to Foil, Wisp or application assets. Restart Eden to refresh its snapshot.

## Follow a frame

1. [Boot](browser/boot.mjs) loads the pin and WASM interpreter in parallel. Each stage owns its program. Open another instance for another independent session.
2. [The host](browser/host.mjs) loads the manifest's paths and textures and calls `resize`. The first resize produces `init`. Applications can return plate replacements inline or supply a complete `layout` before each resize.
3. [The device bridge](browser/devices.mjs) sends logical coordinates, modifiers and device details. The application handles the sample synchronously. Apply capture, input consumption and single-use effects to that event. Only the last token, retained items, controls, runs and plates cross the next dispatch.
4. A request for `tick` schedules a Foil clock sample. A shader can keep drawing with `animate` while reusing the vector surface. A clean vector-only hover needs no new browser draw. After invalidation the host repaints the retained list.
5. [The vector layer](vector.mjs) traverses paint in order. The shader runs behind the vectors. Browser size changes and the next paint share one callback so a cleared canvas is never deliberately exposed between them.
6. Call `close()` when disposing a host. Browser listeners, outstanding animation work, audio, GPU objects and the PLAN program share this lifetime. SDL owns one active window per Node environment.

## Extend a driver

| Change | Update together | Regression to keep |
| --- | --- | --- |
| Device sample | [Foil event](stage.foil), [string encoding](core.mjs), [browser](browser/devices.mjs), [SDL](sdl/device.cpp) | Exact encoding, pointer identity, cancellation, touch and keyboard |
| Vector primitive | [Foil paint helpers](stage.foil), [shared traversal](vector.mjs), [contract](API.md) | A browser pixel and an offscreen SDL capture at two sizes |
| Typeface | [Metrics](letters.foil), [outlines](assets/paths.json), licenses | Advance and outline indices, line breaks and translated offsets |
| Shader uniform | [Packet](core.mjs), [WebGL](browser/gpu.mjs), [GLES](sdl/device.cpp) | Physical size, sampler indices, fallback and reduced motion |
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
