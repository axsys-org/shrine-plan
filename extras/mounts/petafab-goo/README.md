# Goobase on the Petafab stage

[Gallery instructions](../goo/README.md#run-goobase-from-foil) · [Foil entry](catalog.foil) · [Stage contract](../petafab-engine/API.md) · [Live inspection](../petafab-engine/REFLECTION.md)

The source mount depends on Goo and Petafab. It exports `goo_stage/program`, a nine-string closure around the Goo catalog. The same pin drives the native and browser galleries. Run from the Shrine root with [the gallery toolchain](../petafab-engine/DEVELOPING.md#toolchain).

```sh
extras/mounts/petafab-engine/dev gallery
```

Open [the local preview](http://127.0.0.1:8775/). Filter the catalog from the page or from the preview's console.

```js
const app = window.petafab
const action = async (id, op) => (await app.describe()).controls
    .find(c => c.id === id).actions.find(a => a.op === op).ticket
await app.invoke(await action('catalog/search', 'input'), 'checkbox')
await app.invoke(await action('catalog/go/component/checkbox', 'activate'))
console.table((await app.describe()).controls)
```

## Typed components

A [`goo_component/definition[t]`](../goo/component.foil) holds an initial value, update function, full paint function, effects and an optional retained program. [Mounting and keyed children](../goo/README.md#retain-a-component-in-foil) describes how to keep a separate cache for each instance. Use `goo_mixed/group` for the checkbox group, `str` for an editor draft and `goo_pane/position` for the virtual list. The heterogeneous gallery uses `goo_component/stored[t]` to adapt a typed definition to its existing string sessions.

Compare **All files** and **All layers** in the gallery. [All layers](../goo/mixed_checkbox_renderer.foil) tints the active indicators blue. The empty boxes stay white. The [component test](../goo/component_tests.foil) applies the same overlay to one of two copies of **All files**.

```foil
= group goo_mixed_demo/initial
  choices (goo_mixed_scene/mounted group).fall(row[goo_checkbox_paint/choice]/empty)
  original (goo_mixed_scene/component group choices)
  blue (goo_component/overlay[goo_mixed/group] original "indicator" goo_mixed_scene/accent)
  left (goo_component/mount[goo_mixed/group] blue "left")
  edited (goo_component/dispatch[goo_mixed/group] blue left "activate" "left/all-files" "")
```

`left.state` still holds the mixed group. `edited.after.state` has every file selected. The caller decides whether to keep the new instance and run `edited.effects`. Pin the definition once if you want to reuse that variant. The definition's ordinary Foil setters also let you replace `items`, `update` or `effects` independently.

During preparation, `goo_component/part` gives an item a local name and an owning control. The overlay can change `fill`, `ink`, `stroke` and `focusStroke` on matching items. The original control keeps its bounds, focus and binding. Use `goo_component/parts` on a prepared row or [inspect the visible parts from Eden](../petafab-live/README.md#inspect-a-components-parts).

### Mount a retained calendar

Import `goo_app/styled_calendar`. Keep the instance returned by each frame.
The prefix scopes input and every child binding. Two calendars can reuse
the same definition without sharing a selection or a cache.

```foil
= story goo_styled_calendar/story
  calendar story.definition
  area (goo_paint/bounds 0 0 680 400)
  first (goo_component/render[str] calendar (goo_component/mount[str] calendar "due") area)
  id "due/cal/single/day/0/0001-01-02"
  change (goo_component/dispatch[str] calendar first.after "activate" id id)
  next (goo_component/render[str] calendar change.after area)
  taller (goo_component/render[str] calendar next.after area.set_h(401))
taller.items
```

The example uses the initial calendar before a host supplies its local
date. A height-only change keeps the same day paint. When the parent
needs a popup, use the [Date Picker composition](../goo/styled_date_picker.foil)
to place the grid relative to its anchor. The calendar publishes the
unplaced child, and the parent adds the surrounding controls and clip.
For a correctness check, compare the frame with
`(goo_component/prepare[str] calendar taller.after area.set_h(401))`.

## Inspect and reuse a variant

Run `extras/mounts/goo/bin/petafab-gallery --page files` or open `?page=files` in the WASM gallery. Choose **Inspect** in the story header.

1. Click the edge of the **All files** checkbox in either preview. If you hit the mark, press **‹** to select the indicator underneath. **‹** and **›** traverse the prepared paint order. The property button cycles through available color channels.
2. Pick a swatch or enter a six-digit hex color starting with `#`. **Original** and **Preview** share the current story state. The [Foil inspector](../goo/inspector.foil) routes clicks to the picker and suppresses story effects during preview.
3. **Apply** replaces the active edit for this story. **Cancel** drops the draft. **Reset** clears the applied edit and keeps the story state. Uncheck the box and check it again. The tint applies only while the original color matches.
4. **Copy pin** and **Save pin** export the draft without applying it. To reopen in a fresh session, open the same story, paste the copied text or the contents of `variant.goo` into the pin field, then choose **Load** and **Apply**.

The [variant API](../goo/variant.foil) stores a `pin[goo_variant/edit]`. The file is a portable text encoding of its data. It contains the format version, story, item ID, color channel, original color and replacement. The gallery does not write to the Enki bundle store. Reconstructing the pin in a writable Foil runtime produces the same `PinHash`, as checked by [the Foil tests](../goo/component_tests.foil). A mismatched story, missing or ambiguous item, or changed source color leaves the paint alone.

Use a variant on an existing typed definition before mounting it. This example imports `goo_app/variant` and `goo_app/base_fields`.

```foil
 + edited
   \ code=str
   ^ goo_component/definition[str]
   = editor (goo_field/component "editor")
   > {./some held=_} (goo_variant/decode code) editor
   | goo_variant/project[str] "base/editor" held editor
```

Try `goo1|base/editor|base-form/editor/title|ink|#171717|#5856d6`. Applications can build the same edit directly with `goo_variant/address` and `goo_variant/edit`. The pure `goo_variant/preview` function returns an optional paint row. The projected definition keeps the original update and effects functions.

After building the gallery, run `node extras/mounts/goo/wasm/catalog-inventory.mjs .check/petafab-gui/goobase-wasm/site --require-complete --inspect` to open every story, check for selectable paint and verify that story actions stay out of the preview.

## Follow a binding

1. [The resident session](../goo/wasm/enki.mjs) loads the verified program. Each gallery instance has its own stage. The manifest declares `profile: "goo"` and inline layout. Initialization selects the catalog, files or layers story.
2. [The prepared scene](../goo/wasm/prepared-scene.mjs) maps visible control IDs to active Foil bindings, applies viewport, modal and scroll rules and translates input. The stage passes the binding in `event.target` and the operation payload in `key`. Foil returns a token and prepared items.
3. The [browser adapter](../goo/wasm/browser-scene.mjs) opens the Enki pin in a module worker when available. The main thread reuses the pin's filter records and compiled viewport rules for search and scrolling. The adapter forwards the last query and subsequent scroll in order before resolving a read, click or command. The read-only `project` operation supports differential tests, record lookup and exports from a captured token.
4. [The native host](../goo/host/gallery.hpp) compares the normalized PLAN row with the previous rooted row. It reuses matching items and [borrows changed records](../goo/host/borrow.hpp) to fill NoGraphicsAPI's item and scroll-pane vectors directly. [The browser client](../goo/webgpu/client.js) renders with WebGL 2 or WebGPU. Both expose the same portable `goo_stage/program` pin. Both P6 packages also include [the resident step](catalog.foil). Its private PLAN values stay in Enki's rooted stack. Portable pins keep their nine-argument entry.

Set `retainValue` only on a binding whose entire immediate effect is the new
field or slider value. The visible control owns the current value. Repeated
changes coalesce until the next Foil transition, which incorporates the dirty
values before handling the new action. Reflection sees the visible value and
selection immediately. Leave the flag absent when an edit can change another
node, validate input, move layout or produce an effect. Such edits go straight
through the reducer. See [fields](../goo/base_fields.foil) and
[controls](../goo/base_controls.foil) for examples.

## Browser execution

The canvas shows the active Enki host in `data-execution` (`worker` or `main`). This choice is independent of the renderer. If workers are unavailable, a module is blocked or initialization takes over ten seconds, the same verified bundle opens on the main thread. Both modes share one boot routine and fetch the compiled package and evaluator once. Heavy updates can compete with painting in main-thread mode.

The canvas also exposes `data-renderer`. In automatic mode WebGPU startup failure or device loss switches to WebGL 2. The new painter keeps the same Enki session, current page and drafts. Force a specific renderer with `?renderer=webgl2` or `?renderer=webgpu` when diagnosing a driver. The gallery requires at least one working GPU interface. The [vector host](../petafab-engine/DEVICES.md) has separate software paths.

Once the app opens, a worker failure stops the session. Reload to start a fresh one. This keeps drafts and actions from being silently replayed against another session.

The browser opens `wasm/gallery.p6` with the matching `wasm/wisp.wasm`. The
portable `wasm/checkbox.pin.json` remains available for inspection and existing
launchers. Rebuild the pair when the entry or runtime changes.

```sh
site=.check/goobase
extras/mounts/goo/wasm/build-gallery "$site"
GOO_WASM_SITE="$site" extras/mounts/petafab-engine/check gallery interaction
node extras/mounts/goo/wasm/catalog-inventory.mjs "$site" --require-complete
```

[The headless test](test.mjs) reads the pin graph and schemas, filters the real catalog, rejects stale and missing targets and invokes a checkbox. [The browser test](test-browser.mjs) interleaves typed input with reflected commands in worker and main-thread modes. It covers both a blocked worker script and a missing Worker API.
