# Device drivers

[Stage contract](API.md) · [Editor](../petafab-editor/surface.foil) · [Browser adapter](browser/devices.mjs) · [SDL host](sdl/host.mjs) · [Presentation traces](RESIZE.md)

## Renderer selection

Read `host.backend` for the active presenter and `host.fallback` for the latest reason a preferred pass failed. The browser exposes both on `window.petafab` in inspection mode. Selection follows the stage manifest and actual device creation. It is independent of how Enki evaluates the pin.

| Stage | Browser | SDL |
| --- | --- | --- |
| Vector only | Canvas 2D, no shader module or adapter request | Skia and an SDL streaming texture |
| `wgsl` declared | WebGPU, then any declared GLSL variant | Uses GLSL if supplied |
| GLSL `fragment` declared | WebGL 2 | GLES 3 if compiled in and available |
| No usable shader pass | Canvas 2D with the current `still` texture if supplied | SDL texture with the current `still` if supplied |

Vector drawing stays on the same surface when the browser loses a GPU device. WebGPU loss switches to WebGL 2 when a GLSL variant exists. Losing WebGL shows the static layer until the context returns. A missing pass cannot reproduce an animation, so supply a useful `still` texture index in each reply. Shader source is never translated between APIs. Pelagic currently provides GLSL and a still.

The native vector path tries SDL's Metal, Vulkan, Direct3D, OpenGL, OpenGL ES and software presenters, in order, skipping unavailable drivers. A given SDL build may omit any of them. Use `SDL_RENDER_DRIVER=software` to isolate the CPU path, or provide a comma-separated SDL driver preference. The optional GLES pass requires a matching shader. A GLSL stage without fallback textures fails explicitly on native shader startup failure. The build detects GLES via pkg-config. Set `PETAFAB_GLES=0` to omit this dependency. These are SDL presenters, independent of NoGraphicsAPI.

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

The [browser device test](test-device.mjs) verifies fallback through rendered pixels. It uses whatever Chromium can open. On a trusted local test build, `PETAFAB_TEST_WEBGPU=1` enables Chromium's experimental WebGPU flag and requires WebGPU startup for this test. The [SDL test](sdl/test-device-sdl.mjs) checks color and orientation on the actual readback.

## Key subscriptions

A Foil manifest can supply `keyDown` and `keyUp` arrays of logical key names. Omit either list for the full stream in that direction. An empty list declines that direction. Modifiers are still encoded on the accepted key. [The editor](../petafab-editor/session.foil) publishes its navigation and command keys and declines all releases. This lets a Shift+Arrow chord cause one stage update. A game tracking held keys can leave both lists absent.

The browser and SDL call `stage.accepts(event)` after native clipboard and editing decisions. Skipping a key does not change focus, capture, the token or the revision. An explicit `stage.dispatch` still delivers its event. Committed text, composition updates, selection and reflected actions are independent of both lists.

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
- Navigation and deletion use `key`. The browser delegates copy and cut to the textarea and accepts plain text paste. The SDL adapter maps desktop clipboard shortcuts using the same byte gaps. SDL starts platform text input, updates its candidate rectangle and converts text-editing events to preedit.
- A window blur or loss of capture can produce `cancel` without `up`. Reset selection dragging and preedit while preserving committed text. Keep the pointer ID as a string to avoid rounding 64-bit SDL touch IDs.

## Viewports and scheduling

The browser requests safe-area insets, tracks pixel ratio changes and observes the visual viewport. At normal zoom the stage height already excludes any area obscured by the virtual keyboard. Do not subtract `keyboardHeight` again. The browser estimates this value from the difference between layout and visual heights. Some mobile browsers resize the layout itself, in which case the estimate can be zero. Pinch zoom keeps the existing logical layout. The adapter compensates for visual viewport panning in pointer coordinates.

Use `safeTop`, `safeRight`, `safeBottom` and `safeLeft` to position controls inside the visible bounds. The SDL device reads the system safe rectangle and drawable size. It has no separate keyboard occlusion measurement. Treat scale as a raster concern. The wire carries it in thousandths.

Browser animation callbacks pause while hidden. Restoring a page from the back-forward cache reuses the session, refreshes the viewport and invalidates the surface. Ordinary page disposal releases listeners, pointer capture, GPU state and type resources. The SDL runner sleeps on idle or suspension and repaints on resume. For applications that need only the latest pointer position, the SDL pump accepts `coalesceMoves: true` in the Foil manifest. It merges adjacent motion samples only when device, pointer and buttons match. Keep the default raw stream when drawing strokes. Key, wheel, press and release boundaries remain intact.

Both hosts expose the current stage description, pin inspection, revision and guarded invocation. Successful invocations apply the same device effects as interactive dispatch.

## Verification

```sh
engine=extras/mounts/petafab-engine
"$engine/check" --build guide browser sdl
```

[Browser device replay](test-device.mjs) uses Chromium's real input method protocol, emulated touch and a simulated keyboard viewport. It verifies exactly one committed insertion, cancellation, UTF-8 selection direction, safe insets, restoration and cleanup. [SDL device replay](sdl/test-device-sdl.mjs) injects normalized events into a real offscreen window. Physical keyboards, pens, screen readers and phone hardware still need device validation. Native mobile packaging, OS-specific application callbacks and native accessibility bridges remain platform work.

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
