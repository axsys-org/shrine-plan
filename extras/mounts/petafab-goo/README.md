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

A [`goo_component/definition[t]`](../goo/component.foil) holds an initial value, update function, full paint function, effects and an optional retained program. [Mounting and keyed children](../goo/RETENTION.md#retain-a-component-in-foil) describes how to keep a separate cache for each instance. Use `goo_mixed/group` for the checkbox group, `str` for an editor draft and `goo_pane/position` for the virtual list. The gallery holds an immutable Shrine record (`myth`) per story. New components use `goo_catalog/record_page` or `record_line` and receive that record in update, paint and effect functions. See the [Files example](../goo/catalog_runtime.foil).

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

### Inspect the component model

Choose **Model** to see the mounted story's receiver. Each slot shows its declaring role. Select a slot to see both canonical paths. These come from [Grove declarations](../goo/models.grove) resolved through `#with` during publication. They are independent of which paint item you picked.

- In **Files**, select **first · mixed**, toggle it to 0 and apply. The parent checkbox recomputes from the three children. Change another child, reopen **Model**, select **first** and revert. The sibling change survives.
- In **Base Editor**, type a draft. Apply **state**, edit through the ordinary editor, then revert that slot. This discards the local copy and restores the draft. **draft · editing** instead masks just that field.
- In **Effects**, override **depth · material**. The same value drives the control and the shadow calculations.

Each receiver in [models.grove](../goo/models.grove) inherits the heading (`/sys/lede`) and the interaction gate (`enabled`). The inspector adds a **state** command to fork the current record. Only fields with an editing rule appear beside the common controls. An unlisted slot can still carry live data, such as an editor selection or a scroll anchor.

#### How a read works

Files uses `/o/1/3/gov/goo/overlay/3/goo/window/files`. [Shrine's resolver](../../../src/foil/namespace.foil) looks up case 1 of the definition at `/gov/goo/overlay` and applies its `felt` weft to the live input subtree at `/goo/window/files`. The root contains the base record and its `local` child holds just the validated replacements. Revert removes a local value. An empty string and zero are explicit replacements.

The [window reader](../goo/models.foil) supplies these two pages through a scoped namespace reader. The same path resolves against each window's own model. No global namespace publication or persistent write occurs. Edits target the window's source data. The derived `/o` address is read-only. For a state fork, the lens resolves the window checkpoint before applying field overrides. Edits made to unmasked fields flow back through the component's own reducer. Paint variant pins remain separate.

#### Publishing a field

```grove
files =
  @role
  #with ; ;/mixed
  #meta ;
    ;/first: "1"
    ;/second: "1"
    ;/third: "1"

"/files" =
  @tree
  ;/first: "1"
  ;/second: "0"
  ;/third: "0"
```

A role name follows the story ID with dashes and slashes replaced by underscores. Here the three slots come from `mixed`. The `@tree` provides initial values. The numbers in `#meta` are inclusive upper bounds. Use `text`, `bool`, `otp` or a closed set such as `48px|Large|Medium|Small|XSmall` for other editors. Metadata never specifies storage offsets.

[Publication](../goo/host/export.rvr) compiles the role schemas, contracts and template with the Grove backend. [Goo](../goo/roles.foil) checks declaration order and validates each initial record before binding it to a story. The catalog publishes the owner of each inherited field and the editing rules with the pin. Ordinary frames use the resident record. Use the [typed readers and writers](../goo/COMPONENTS.md#reduce-a-grove-record) for the declared slot codec.

The [session checkpoint](../goo/catalog.foil) records each modified story by slug and saves only its differences from the published seed. Each difference names a slot by its canonical path. Removing the last edit drops that story from the checkpoint. Replaying a checkpoint uses the current seed for omitted fields. A checkpoint does not preserve a historical version of the gallery.

Use `record_page` or `record_line` for compound models. The single-value constructors bind one text or natural field at publication. Both the inspector's whole-state fork and the session loader read named slots. Legacy positional `catalog:+` sessions reset to the initial state. To preserve one, load it in the previous build and save a named `catalog:@` checkpoint before upgrading.

The retained stage can reuse effective content on view and resize. Its public token still identifies the original state and layer. Edits go through full dispatch. Heading, interaction gate and paint overrides use full preparation when they change the chrome or controls. The inspector itself also uses full preparation.

### Inspect a paint part

1. Click the edge of the **All files** checkbox in either preview. If you hit the mark, press **‹** to select the indicator underneath. **‹** and **›** traverse the prepared paint order. The property button cycles through available color channels.
2. Pick a swatch or enter a six-digit hex color starting with `#`. **Original** and **Preview** share the current story state. The [Foil inspector](../goo/inspector.foil) routes clicks to the picker and suppresses story effects during preview.
3. **Apply** commits just the selected property to this window's session. Reopen **Inspect**, choose **Radius**, type `0` and apply again. The tint remains. Uncheck the box and check it again. The tint applies only while the original color matches. **Revert** removes one property. **Cancel** discards the preview. **Reset** clears this story's edits and theme override without resetting the component state.
4. **Copy pin** and **Save pin** export the draft without applying it. To reopen in a fresh session, open the same story, paste the copied text or the contents of `variant.goo` into the pin field, then choose **Load** and **Apply**.

The inspector shows the selected paint ID, bounds and, where available, its owning control and binding. A palette path starts at the winning source and continues through the lower priority layers it shadows. This describes the surface palette. Individual paints can also use literal colors. A tagged radius exposes the corresponding corner slot. **Use app** inherits application styling and direction. **Isolate** uses local defaults. Both switches take effect immediately and close the inspector.

Declare a decorative text child with `(goo_component/optional_part owner "label" item)` to let the user **Hide** it. Try this on the All files label. The owner keeps its layout, accessible name and interaction. Reopen the inspector and **Revert** to restore the label. The original pane always remains available as a picker. Hidden paint does not remove children from the application model.

The slot buttons pair each editable property with its declaring Grove role. In **Files**, select the indicator. `fill · surface` comes through `part → control → surface`. Select **lede · labelled**, type a caption and choose **Apply**. The caption and accessible name change together. The check state stays put. Try this on an existing draft in **Base Editor** too. **Reset** removes the story's overrides.

Every gallery story mounts the same [Grove edit view](../goo/controls.grove) over its prepared parts. The [publisher](../goo/roles.foil) takes the receiver from `#on`, walks `#with` and keeps only declared fields with matching lowered `input` controls. The receiver belongs to the part, not the story's private state. Adding a story requires no inspector registration. Palette origin is a separate question from slot ownership.

The picker projects only values present on the selected part with a supported codec. A label requires one unambiguous optional caption linked to the owning control. A saved override must still match the story, unique target, field and original value. These window-local overlays do not mutate a published role, replace reducers or grant access to the entire model. See [the Eden example](../petafab-card/README.md) for application record views.

`node extras/mounts/goo/wasm/enki-test.mjs "$output/wasm" --all` enumerates the gallery, exercises preview, apply and revert on each story and checks that reverting restores the exact state token.

The [variant API](../goo/variant.foil) stores a `pin[goo_variant/edit]`. The file is a portable text encoding of its data. It contains the format version, story, item ID, property, original value and replacement. The gallery does not write to the Enki bundle store. Reconstructing the pin in a writable Foil runtime produces the same `PinHash`, as checked by [the Foil tests](../goo/component_tests.foil). A mismatched story, missing or ambiguous item, or changed source value leaves the paint alone.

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
3. The [browser adapter](../goo/wasm/browser-scene.mjs) opens the Enki pin in a module worker when available. The same resident Foil session handles search, scrolling, reads and commands in order. The read-only `project` operation supports differential tests, record lookup and exports from a captured token.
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
