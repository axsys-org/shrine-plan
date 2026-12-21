# Device drivers

[Stage contract](API.md) · [Editor](../petafab-editor/surface.foil) · [Browser adapter](browser/devices.mjs) · [Native Linux](README.md#native-linux) · [Presentation traces](RESIZE.md)

## Declare services at mount time

Use [`goo_engine/portable`](stage.foil) when a stage depends on a device service.
The arguments are the title, needs, manifest options and ordinary update function.

```foil
| goo_engine/portable "Map"
    [(provision/need '/io/input/pointer ["multi" "single"] ./true)
     (provision/need '/io/cursor ["system"] ./false)]
    row[jkv]/empty update
```

The host advertises installed providers. [Shrine](../../../src/foil/stdlib/runtime/provision.foil)
intersects required choices for each slot, then selects the first available match.
An absent optional service leaves its selection empty. A required miss stops the
mount before `init` and names the slot. The result belongs to that stage instance.
Remount to change providers. No resolution runs on motion, resize or paint.

| Slot | Implementations in the inline stage drivers |
| --- | --- |
| `/io/render` | `vulkan` on Wayland, `metal` on Apple, `canvas` in the browser |
| `/io/input/pointer` | `single`, `multi` via Wayland touch, UIKit, browser Pointer Events or Metal replay |
| `/io/cursor` | `system` on Wayland and in the browser |
| `/io/text/outlines` | `bundle` for packaged vector outlines |
| `/io/text/shape` | `harfbuzz` on Linux and WASM, `coretext` on Apple with the [Type profile](../petafab-type/README.md) |

Pointer support describes which streams the driver can deliver. A mouse-only
machine can run a multi-contact stage. Event pressure depends on the input device.
The Metal probe accepts an event as one argument, for example
`'event=["down",100,80,"","00000000|pen|7|750|1"]'`.

Inspect the live [editor through Eden](REFLECTION.md#use-the-eden-repl).
The same queries work with Goo's gallery contracts. Addresses describe available
implementations and carry no permission to invoke them.

```foil
(surface/providers (surface/open "editor/program"))
(surface/capabilities (surface/open "editor/program"))
```

## Renderer selection

The [native Linux stage](native/stage.hpp) uses Wayland for input and NoGraphicsAPI for Vulkan submission. It accepts a [subset of vector commands](README.md#native-linux). The following renderer negotiation and browser text services apply to web previews.

Read `host.backend` for the active presenter and `host.fallback` for the latest reason a preferred pass failed. The browser exposes both on `window.petafab` in inspection mode. Selection follows the stage manifest and actual device creation. It is independent of how Enki evaluates the pin.

| Stage | Browser |
| --- | --- |
| Vector only | Canvas 2D, no shader module or adapter request |
| `wgsl` declared | WebGPU, then any declared GLSL variant |
| GLSL `fragment` declared | WebGL 2 |
| No usable shader pass | Canvas 2D with the current `still` texture if supplied |

Vector drawing stays on the same surface when the browser loses a GPU device. WebGPU loss switches to WebGL 2 when a GLSL variant exists. Losing WebGL shows the static layer until the context returns. A missing pass cannot reproduce an animation, so supply a useful `still` texture index in each reply. Shader source is never translated between APIs. Pelagic currently provides GLSL and a still.

### WebGPU variant

The optional Foil manifest field `wgsl` contains `source`, an optional ordered array of `uniforms` and a `samplers` count that defaults to zero. A fragment receives top-left UV coordinates in location 0. Each uniform occupies a zero-padded `vec4f` in group 0 binding 0. The values use the [same units](API.md) as GLSL. Binding 1 is a linear sampler when textures are present. Bindings 2 onward are `texture_2d<f32>` slots in the current submission's sampler order.

```json
{
  "wgsl": {
    "uniforms": ["time"],
    "source": "@group(0) @binding(0) var<uniform> clock:vec4f; @fragment fn main(@location(0) uv:vec2f)->@location(0) vec4f { return vec4f(uv, 0.5+0.5*cos(clock.x), 1.0); }"
  }
}
```

The [browser device test](test-device.mjs) verifies fallback through rendered pixels. It uses whatever Chromium can open. On a trusted local test build, `PETAFAB_TEST_WEBGPU=1` enables Chromium's experimental WebGPU flag and requires WebGPU startup for this test.

## Key subscriptions

A Foil manifest can supply `keyDown` and `keyUp` arrays of logical key names. Omit either list for the full stream in that direction. An empty list declines that direction. Modifiers are still encoded on the accepted key. [The editor](../petafab-editor/session.foil) publishes its navigation and command keys and declines all releases. This lets a Shift+Arrow chord cause one stage update. A game tracking held keys can leave both lists absent.

The browser calls `stage.accepts(event)` after native clipboard and editing decisions. Skipping a key does not change focus, capture, the token or the revision. An explicit `stage.dispatch` still delivers its event. Committed text, composition updates, selection and reflected actions are independent of both lists.

## Committed text and preedit

The Foil session owns the committed value, selection, undo history, layout and paint. To start editing, return a stable `focus` ID, a control with `role: "textbox"` and a `textInput` record. A typical reply fragment for a backward selection over the three-byte middle character of `A猫B` is shown below.

```json
{
  "focus": "lower",
  "controls": [
    {"id": "lower", "role": "textbox", "label": "Answer", "value": "A猫B"}
  ],
  "textInput": {
    "id": "lower", "label": "Answer", "value": "A猫B",
    "anchor": 4, "caret": 1, "x": 120, "y": 256, "w": 2, "h": 20
  }
}
```

Supply the updated target when moving the caret. The rectangle uses logical viewport coordinates. `textInput: false` ends editing. A simple `true` requests a blank input target. Use the record for reliable selection and clipboard synchronization.

- The browser focuses a visually clipped native textarea. The same element carries the accessible name, selection, clipboard and input method. No browser text pixels are painted over the application. Browser UTF-16 indices convert to UTF-8 byte gaps at this boundary.
- `compositionstart` and `compositionupdate` carry transient preedit. `compositionend` clears preedit. Only `beforeinput` commits the text in `key`. Cancellation clears the draft composition without inserting it. A printable key can generate several composition samples or commit many characters at once.
- `selection` carries the control ID in `key` and the anchor and caret in `x` and `y`. Keep their order for a backward selection. Preserve the underlying selection while previewing composition.
- Navigation and deletion use `key`. The browser delegates copy and cut to the textarea and accepts plain text paste.
- A window blur or loss of capture can produce `cancel` without `up`. Reset selection dragging and preedit while preserving committed text. Keep the pointer ID as a string to avoid rounding 64-bit touch IDs.

## Multiple pointers

Build the [gesture pad](gesture_pad.foil) from the Shrine root and open the
[local preview](http://127.0.0.1:8775/).

```sh
engine=extras/mounts/petafab-engine
"$engine/build" petafab-engine petafab_engine/gesture_pad gesture_pad/program .check/gesture-pad
"$engine/dev" .check/gesture-pad
```

Drag anywhere to pan the dots. Spread or twist two fingers to zoom or rotate.
Lift either finger and continue dragging with the other. The rings show contact
pressure. Mouse movement uses a Foil-drawn cursor. Resize to reset.

Declare `(provision/need '/io/input/pointer ["multi"] ./true)` with
`goo_engine/portable`. Pass the active contacts, event and hit ID to
[`gesture/step`](gestures.foil). A nonempty hit on press captures the contact
for that target. Keep the returned `active` row and send `capture` back to the
driver. Apply `gesture/project` to the target's signed `geometry/point` values,
using 1 for pixels or 1000 for thousandths of a pixel. Keep projected points
even when they move offscreen. Panning back restores their original coordinates.
A named cancellation releases one contact. An unnamed cancellation releases all.

Goobase on UIKit uses the same [contact stream](native/touches.hpp) and
[`gesture/step` in a resident Foil kernel](gesture_input.foil). Each press
captures a control ID and the eligible scroll ancestors. A five-point pan
locks the dominant axis and chooses a pane that can move in that direction.
Separate controls can receive simultaneous input. A stroke, slider or pane
has one writer at a time. Cancellation suppresses taps and momentum. UIKit
drives deceleration after a fast release. The [phone benchmark](native/gallery-bench.mm)
warms the same capture threshold before timing each series of moves.

## Viewports and scheduling

The browser requests safe-area insets, tracks pixel ratio changes and observes the visual viewport. At normal zoom the stage height already excludes any area obscured by the virtual keyboard. Do not subtract `keyboardHeight` again. The browser estimates this value from the difference between layout and visual heights. Some mobile browsers resize the layout itself, in which case the estimate can be zero. Pinch zoom keeps the existing logical layout. The adapter compensates for visual viewport panning in pointer coordinates.

Use `safeTop`, `safeRight`, `safeBottom` and `safeLeft` to position controls inside the visible bounds. Treat scale as a raster concern. The wire carries it in thousandths.

Browser animation callbacks pause while hidden. Restoring a page from the back-forward cache reuses the session, refreshes the viewport and invalidates the surface. Ordinary page disposal releases listeners, pointer capture, GPU state and type resources.

The stage exposes the current stage description, pin inspection, revision and guarded invocation. Successful invocations apply the same device effects as interactive dispatch.

## Verification

```sh
engine=extras/mounts/petafab-engine
"$engine/check" --build guide browser portable
```

[Browser device replay](test-device.mjs) uses Chromium's real input method protocol, emulated touch and a simulated keyboard viewport. It verifies exactly one committed insertion, cancellation, UTF-8 selection direction, safe insets, restoration and cleanup. [Portable checks](test-portable.mjs) cover a generated counter. Test physical keyboards, pens, screen readers and phone hardware separately.

## Canvas timing investigation

A fresh handbook build was measured with the [private Wayland compositor](RESIZE.md) configured for 240 Hz, on an RTX 5080 Laptop GPU using Chromium ANGLE Vulkan, Pixman composition and no screencopy. The workload changed the same-origin iframe across desktop, phone and breakpoint widths. The requested cadence is a target. Frames may start slower than 240 Hz even when every requested size appears.

The first sweep used 160 requests per width profile, then repeated in reverse order. Each variant used a separate copy of the same build. Only the options passed to the vector canvas's first `getContext('2d', options)` changed. The experiment verified that Chromium accepted the requested options using `getContextAttributes()`. The measurements below pool the two runs at nearest-rank p95 in milliseconds. Commit measurements require matched compositor feedback. Replaced frames count against the presentation total.

| Context | Presented / submitted | Request to submission | Submission to Wayland commit | Request to presentation |
| --- | ---: | ---: | ---: | ---: |
| Default | 960 / 960 | 4.00 | 9.11 | 15.07 |
| `desynchronized: true` | 948 / 960 | 4.20 | 11.24 | 18.14 |
| `alpha: false` | 960 / 960 | 4.00 | 8.32 | 14.27 |
| `willReadFrequently: true` | 960 / 960 | 3.50 | 8.85 | 14.34 |
| Desynchronized and opaque | 911 / 960 | 3.30 | 10.87 | 17.48 |

Opaque vectors would cover the shader behind them. The readback hint varied by profile. Desynchronization lost visible updates and increased the delay to surface commit.

A second experiment hid the unused background canvas for the handbook and applied `will-change: transform; contain: strict` to the canvases. The first comparison favored this combination. The larger interleaved confirmation with 256 requests per profile in default, modified, modified, default order reversed the result.

| Confirmation | Presented / submitted | Request to submission | Submission to Wayland commit | Request to presentation |
| --- | ---: | ---: | ---: | ---: |
| Default | 1,526 / 1,536 | 3.00 | 8.84 | 14.52 |
| Hidden background and containment | 1,529 / 1,536 | 4.30 | 10.02 | 15.69 |

The shipping driver keeps the synchronized, transparent canvas. In these runs the largest measured interval was between submission and surface commit. The trace covers browser processing, graphics work and buffer transfer together in that interval. It cannot attribute all of that time to a single cause or establish physical scanout latency. Repeat on the target hardware and compositor before changing presentation policy.
