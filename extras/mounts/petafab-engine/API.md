# Stage API v1

[Quickstart](README.md) · [Foil definitions](stage.foil) · [Browser stage](core.mjs) · [Linux subset](README.md#native-linux) · [Retained example](guide.foil) · [Reflection](REFLECTION.md) · [Devices](DEVICES.md)

## Minimal application

Use the runnable [counter](../petafab-starter/counter.foil), [descriptor](../petafab-starter/mount.json) and [headless host](../petafab-starter/headless.mjs) as a starting point. Its only mount dependency is `petafab-engine`. Follow [one click](../petafab-starter/README.md#follow-one-click) through the code.

```sh
extras/mounts/petafab-starter/build
node extras/mounts/petafab-starter/headless.mjs
```

For an inline vector application, pass a title and an update function to
[`goo_engine/inline`](stage.foil). The update receives the current token,
a typed `goo_engine/event`, width and height. It returns the usual stage
reply. The wrapper publishes the manifest and decodes the device sample.
Use `inline_with` to add manifest options. Use [`portable`](DEVICES.md#declare-services-at-mount-time)
to combine options with provider requirements. The [editor](../petafab-editor/surface.foil)
uses `typeset/mount` to publish its font family and require a shaper.

The [counter](../petafab-starter/counter.foil) uses one `goo_paint/bounds` for
`surface/inside`, paint and the reflected control. Pass the hit ID or an
empty string, previous press ID, owner pointer and shortcut to
`goo_engine/button`. Retain the returned `held` and `owner` across events.
A single button can supply its constant ID. For multiple buttons see the
[performance monitor](../petafab-perf/monitor.foil).

## Lifecycle

One stage owns one resident PLAN program. Initialization closes the program on an unsupported manifest. Call `resize` before the first input. The session token is opaque to the host. All nine arguments are UTF-8 strings. The return value is a JSON value from the pin. The exporter wraps the application once with [`petafab_reflect/stage`](reflection.foil). It reserves `@surface` for read-only control projection and permission checks. A successful check permits the driver to dispatch the ordinary action. Rebuild earlier pins before inspecting them.

| Operation | Result | When |
| --- | --- | --- |
| `manifest` | Object with `engine: 1`, title, reflected `protocol` and optional resources | Once at startup |
| `providers` | Resolution report for the pipe-separated inventory in `key` | Before `init` if the manifest declares `provision` |
| `layout` | Array of arrays of paint items | Before initialization and on resize unless `inlinePlates` is true |
| `breaks`, `shaped` | Break positions or a resumed stage reply | Optional [Unicode profile](../petafab-type/README.md) |
| `init`, `resize` | Token plus initial paint or a partial resize update | After layout |
| Input, `prefs`, `resume`, `clock` | Reply with token and optional updates | On an event, or while ticks are requested |

Call `createStage(program)`, then `stage.resize(logicalWidth, logicalHeight, milliseconds, preferences)`. Feed device samples through `stage.dispatch(event, milliseconds)`. Process single-use effects immediately, then call `stage.present(renderer, milliseconds)` once per submission. It supplies `renderer.submit(state, plates, dirty, time)`. On a lost or replaced surface call `stage.invalidate()`. Dispose with `stage.close()`.

## Input

Pass the arguments after the token in this order.

| Argument | Meaning |
| --- | --- |
| op | `down`, `move`, `up`, `enter`, `leave`, `cancel`, `wheel`, `key`, `keyup`, `focus`, `activate`, lifecycle or supported text event |
| x, y | Logical pointer coordinates. Natural numbers clamp negative values to zero. For wheel, forward and backward vertical deltas are separate positive magnitudes. |
| key | Key name, wheel unit, text payload or binding ID |
| time | Monotonic milliseconds |
| width, height | Logical viewport dimensions |
| flags | Eight digits followed by pipe-separated device kind, pointer ID, pressure in thousandths and button mask |

Drivers can use the [manifest key lists](DEVICES.md#key-subscriptions) to skip unneeded key events before entering the pin.

The eight Boolean digits represent reduced motion, fullscreen, Shift, Control, Alt, Meta, secondary pointer and non-left button. Use `goo_engine/input` for decoding. Browser wheel units are 0 for pixels, 1 for lines and 2 for pages. The optional suffix appends `safeTop|safeRight|safeBottom|safeLeft|scale|keyboardHeight|target`. Insets and keyboard height use logical pixels. Scale uses thousandths and defaults to 1000. The decoder rejoins remaining fields for target IDs containing a pipe. A resize carries these preferences into later dispatches. See [device events](DEVICES.md) for focused native text input and composition.

## Reflected commands and text

Include `goo_engine/protocol` in the manifest. A control can supply an `actions` array of operation names. An omitted array defaults to `["activate"]`. Supply `[]` for display-only controls. Expose `anchor` and `caret` in UTF-8 bytes for an editor. The host checks a current ticket before setting `device="action"` and `event.target`. The key is the ID for `activate` and `focus`, otherwise the supplied value. The [Goo adapter](../petafab-goo/README.md) resolves target IDs to prepared binding IDs before dispatch. See [the console walkthrough](REFLECTION.md) for conflict handling.

A `shape` request suspends an update. The driver measures the request, consulting the pure `breaks` operation for line policy, then calls `shaped` with the continuation token and measurements. Only the final reply updates the public session. A missing provider, failed call or ninth request rejects the update and leaves the previous geometry, token and tickets intact. Use the [editor source](../petafab-editor/surface.foil) to follow the exchange.

## Replies

- Return `token` every time. Return `items`, `runs` and `controls` when they change. Omission preserves the previous value. An empty array clears items or controls. An empty object clears runs. Other reply fields expire on the next dispatch.
- For on-demand layout set `inlinePlates` to true in the manifest. Foil supplies a `plates` object with numeric keys in the same reply as the items that reference them. A reply with `{"plates":{"0":[]}}` clears only plate 0. Omitted plates survive input and resize. Supply each plate before its first use.
- Set `capture` on a press to request pointer capture. Set `consume` to prevent the browser's default action. A control needs an ID and label for the accessibility mirror. Use `focus` to identify the active descendant and `cursor` to request a pointer shape.
- Set `tick` while the Foil session needs a clock update. For a continuously animated fragment shader, use `animate` to present without recomputing the display list. When both are false a shell can wait for input.
- `effect` requests fullscreen entry or exit. The browser also supports HTTPS link requests. Use only trusted application bundles. Driver permissions and supported effects differ.

## Retained text in Foil

Use `typecase/line` for one-off labels. When text survives multiple layouts, use `typecase/prepare id style text` once per input string and face. It stores glyph indices, prefix advances in thousandths of an em and space-delimited word boundaries. The style selects the face and spacing. Supply size and ink at placement time. This uses the same ASCII font banks and fallback glyph as `line`.

```text
= run (typecase/prepare "description" (typecase/sans 17 "#162520") description)
  runs (json/obj [run.data])
  lines (typecase/flow run 17 "#162520" 24 50 26 available_width)
```

Pass the prepared run into the pinned dispatcher. Return `(jkv "runs" runs)` with the first display list and when the text or font changes. Each new `runs` object replaces the whole table, so give every run a unique ID. Omit it while resizing. Return `lines` in the updated plate. The last four placement arguments are x, first baseline, line spacing and available width in logical pixels. For a single unwrapped line use `typecase/place run px ink x baseline`.

Foil chooses line breaks from the prefix advances, including the rule that the first word always fits on a new line. Each `instances` command references a run and specifies the first glyph, count, scale and fixed-point shift. The browser and Linux drivers apply that transform directly to the outline range. Keep labels and accessible controls in the pin.

The [handbook](guide.foil) builds its static runs in a factory. For this form pass `--factory` after the output directory in the [build command](build). It applies the entry to zero and pins the resulting nine-argument function. Eden does the same in [publish](mount.foil). This trades a larger publication for less work on each input. Dynamic applications can prepare new runs as their content changes.

## Paint and submission

A `group` is a solid rectangle. The vector layer also supports filled or outlined circles, stroked SVG paths, gradients, cropped images, translated layers, retained plates and indexed path instances. Colors are CSS hex. Alpha and path scale use thousandths. Standalone glyph offsets use thousandths of a pixel. Shared offsets use thousandths of an em. A plate index selects a retained list. Use `goo_engine/plate_at` for a horizontal offset in logical pixels. Never reference a plate recursively.

For text, import `petafab_engine/letters` and include `paths: "paths.json"` in the manifest. The [type profile](letters.foil) indexes 380 static outlines in four banks covering ASCII 32 through 126. Advances and outlines were extracted with HarfBuzz at 1,000 units per em. The banks use Inter 400 and 520, Instrument Serif Italic and Roboto Mono 400. Change the outline data and advances together. All three licenses ship beside the assets.

For a GPU pass, supply `fragment` as GLSL ES 3 source without the version line, a [`wgsl` variant](DEVICES.md#webgpu-variant), or both. The shared triangle provides `in vec2 uv` with the origin at the top left. A texture descriptor has an asset filename in `file` and optional focal coordinates `x` and `y` in percent. Bind it by index with `goo_engine/sampler`. The optional focal uniform is a vec2. Supply scalar or 2–4 component numeric uniforms in thousandths. The driver sets `size` to the physical render size and `time` in seconds. Use `still` for a fallback texture if no supplied shader can run. Read `host.backend` and `host.fallback` on a running vector stage to see which path opened and why.

The vector layer is separate. A transparent canvas overlays the shader. The browser uses [vector traversal](vector.mjs) and [uniform conversion](core.mjs).

## Driver observations

Attach an observer only for development. Pass it as the second argument of `createStage` or the `observer` property of `mount` or `openWindow`. The stock browser entry emits one synchronous `petafab:boot` event before it opens the pin. An embedding script can register before boot.

```js
window.addEventListener('petafab:boot', ({detail}) => {
    detail.observer = {
        reply(op, delta, state, plates) {
            if (op === 'resize') console.log(Object.keys(delta.plates ?? {}))
        }
    }
}, {once: true})
```

| Optional callback | Boundary |
| --- | --- |
| `begin(op)` | Start of a stage update. Includes any separate layout call. |
| `reply(op, delta, state, plates)` | After validation and retention, before the host applies effects. Read the supplied objects synchronously and treat them as immutable. |
| `submit(dirty)`, `submitted()` | Immediately before and after a successful renderer call. The latter does not imply presentation. |
| `idle()` | Browser discarded a clean event with no pending frame. |
| `ready(host)` | The stock browser shell can receive `host.send(event)` and [inspection requests](REFLECTION.md). The gallery exposes only the inspector here. |
| `worker(duration, requested)` | Optional gallery observer reporting accumulated worker stage time and request start in milliseconds. |
| `pinStart()`, `pinEnd()` | Optional low-level markers around the actual WASM call, including manifest and layout. Pass the observer when opening the PLAN program for these markers. |

Hooks run inline. A slow callback changes the timings, and a thrown exception interrupts execution. Use the bounded [sampler](../petafab-perf/meter.mjs) for routine measurement. Avoid storing session objects or logging arbitrary event contents.

## Common paint arguments

| Constructor | Meaning |
| --- | --- |
| `goo_engine/box x y w h ink` | Solid fill in logical pixels |
| `goo_engine/dot x y r ink stroke` | Circle with center and radius. An empty color omits that pass. |
| `goo_engine/path x y scale weight d ink` | Stroke an SVG path. Scale 1000 is 1×. Width is in tenths before scaling. |
| `petafab_geometry/stroke path x y size width ink` | Place a [prepared contour](../geometry/README.md#stroke-an-outline-in-petafab). Size is pixels per unit and width is thousandths of a unit. |
| `goo_engine/gradient w h ax ay bx by ink end` | Linear gradient over a rectangle starting at the local origin |
| `goo_engine/photo index x y w h` | Cover a rectangle using the texture's focal point, defaulting to its center |
| `goo_engine/group opacity up down items` | Layer with opacity in thousandths and vertical translation `down - up` |
| `goo_engine/plate_at index x alpha up down` | Retained list with a horizontal offset. `plate` omits the x argument. |
| `typecase/line style text x baseline` | One-off glyph instances. Use `prepare` and `flow` for repeated paragraphs. |

`goo_engine/group` emits the wire kind `layer`. The wire kind `group` is the underlying solid box. Keep opacity between 0 and 1000. Draw order follows list order. A plate must be defined before use and cannot contain a cycle.
