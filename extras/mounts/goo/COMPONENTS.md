# Grove models and Goo interactions

[Goo](README.md) · [Field access](#reduce-a-grove-record) · [Services](#resolve-service-dependencies) · [Input](#window-interaction) · [Retained preparation](RETENTION.md#retain-a-component-in-foil)

## Render a mounted Grove collection

Grove owns the shared records and admits operations on them. A consumer
owns its draft, selection, page cursor and camera. Keep the resulting
paint and GPU allocations local to the view. Moving the camera does not
require another resource read.

Import `goo_app/resource` and read at the observation boundary. For a
[desk](../../../src/grove/fixtures/chat_desk.grove) with a room mounted
under it, the first two pages are

```foil
= read (goo_resource/read desk.snoc('room) ['messages] ./none)
  first (read ./none 32 state)
  next (read first.page.last_key 32 state)
```

Only advance when `first.page.has_more` is true. The cursor is exclusive.
The first `./none` preserves the collection's declared order. The read uses
the current Shrine principal and preserves Grove's observation status.
Refresh on authority changes too. Pass an empty or revoked result through
preparation so old rows leave the view.

Use `goo_resource/collection name measure arrange` as a retained section.
It passes individual entries and available width to `measure`. The row key
includes the canonical resource, its occurrence and the entry path. A row
survives a reorder while its version and width constraints remain valid.
The parent arranges rows in the current page order. A consumer that already
has a Grove page can use `goo_resource/project` directly.

For writes, declare a `group(remote = desk.history, stencil = send, ...)`
in Grove. Publication resolves `send` against the imported interface.
[Action discovery](../shrine-actions/actions.foil) and
[Goo invocation](../../../src/foil/stdlib/runtime/goo/runtime.foil) both
resolve the current authorized callable. Supply a stable invocation ID
for retries. Grove checks the arguments, admission and receipt. The
mounted records remain read-only. Editing an existing scene would need
an explicit operation with its own conflict rules.

See the [retained page test](resource_tests.foil) and
[action and revocation tests](../shrine-actions/tests.foil) for complete
examples with a provider and a consumer.

## Reduce a Grove record

Declare the role, inherited fields, initial values and inspector permissions
in [Grove](models.grove). A record reducer receives the effective `myth` for
one event. Read the slots needed for that branch and return the record with
only those edits. The inspector resolves its local changes through Shrine's
[`/o` lens](models.foil) and restores masked base values after the reducer
runs. An ordinary typed field grants no inspector permissions.

A role selects its [Grove codecs](../codecs/value_codecs.grove). Read
with [the compact readers](../../../src/foil/stdlib/runtime/grove/fields.foil)
`card.field_text(slot)`, `card.field_nat(slot 0)` or `card.field_flag(slot .false)`.
Use `card.field_value(slot)` for the optional raw pail. Missing or foreign
values return the requested fallback, or empty text for a text read.
These laws share one lookup into the large base unit. The
[observation pass](../../../src/reaver/foil-observe.rvr) recognizes them by
module, name and arity.
Choose the codec on the declaring role. For example, the slider uses
`drag` as a flag and Tabs uses it as a numeric width preset. Keep text
for drafts, formatted values and fields where empty differs from zero.
Named checkpoints read the stored spelling using the destination codec.
For read/write access use a
[Grove field](../../../src/foil/stdlib/runtime/grove/access.foil).

| Role type | Record value | Field |
| --- | --- | --- |
| `text` | `pails/t` | `grove_access/text` |
| `natural` | `pails/n` | `grove_access/number` |
| `boolean` | `pails/b` | `grove_access/flag` |
| `naturals` | `pails/ns` | `grove_access/numbers` |

For example, the following Foil clears an open menu and advances the scroll
offset without decoding the rest of a table.

```foil
  + advance
    \ card=myth pixels=nat
    ^ myth
    = y (grove_access/number '/gov/goo/models/scrollY)
      menu (grove_access/text '/gov/goo/models/menu)
    | grove_access/edit card [menu.change("") y.change((add y.get(card) pixels))]
```

Use `y.set(value card)` for a single write. Changes in a batch apply in
order. The last write wins when two target the same slot. A field can
also use a generated Grove role's typed `extract` and `put` functions.
`through` composes a reader and writer with an existing field. A failed
read uses the field's fallback without changing the record. Use
`separated` only for values that cannot contain the separator. Use
`goo_models/bank` for nested, length-prefixed strings.

For `numbers`, pass an empty default row for arbitrary lengths. A nonempty
default defines a fixed length. Writing the default stores the empty row.
A missing or differently sized bank reads back as the default. Use the
declared codec when writing. The projection reader checks the brand but
does not check which role owns a slot. The seed supplies the brand when
replaying earlier decimal and delimited values from a checkpoint.

## Retain a field projection

The standard slot readers and Grove fields share `myth/lookup`. It
compares whole paths, including each segment's brand. It follows the
ordered tree down to a small subtree and checks at most 16 keys there
without comparing their order. This needs no secondary index. The
ordinary `mop/get` still works on the same record.

Use `grove_access/retain` to reuse a field's interpretation, or
`grove_access/project` to reuse a calculation on that interpretation.
The following Foil retains a table's measured column widths.

```foil
    = held (grove_access/project[row[nat] goo_stocks/measures]
              goo_stocks/widths goo_stocks/measure card)
      next held.refresh(edited)
    | next.value.left
```

Keep the projection with the mounted component and pass the effective
record to `refresh`. A single-pail decoder can reuse its result on unrelated
edits. A custom `set_extract` reader can inspect any slot, so the projection
runs it on each refresh, including through a codec. Use `derived` for
selective multi-slot invalidation. Construct a new projection if the reader,
fallback or captured parameters change.

[Data Table](styled_stocks.foil) retains measurements, option flags and
column order independently. Even when a selection changes and the cell
painter needs replacing, these projections can survive. Rank lookup uses
the numeric row directly. [Combobox](styled_combobox.foil) keeps its
offset and reveal flag typed and reads just the open slot for popup
visibility.

The resident catalog also keeps the text encoding of changed numeric rows
in its private frame. Scrolling after sorting can then reuse the rank
string. The reader depends only on the slot and its pail. Each checkpoint
rebuilds the set of live projections, so reverting the last change drops
the cached spelling. A cold encode starts empty and produces the same
token. Serialization and UI state have separate lifetimes.

The portable and resident entry points share a single immutable catalog
pin. Each mounted window owns its own session, projections and overrides.

## Retained input

[Styled Input](styled_inputs.foil) gives each of its 31 fields a slot in
[the Grove model](models.grove). The `component_input` tree supplies initial
values. An edit writes the field and focus into the current `myth`. An email
edit also updates the disabled mirror. Clearing a nonempty default writes
an explicit empty string. Moving through the size menu updates its cursor
independently of the chosen size.

Use `goo_catalog/record_page` when paint depends on both dimensions,
`record_line` when it ignores height, and `record_popup` to consume height
only while an overlay is visible. Pass the painter as
`(derived/capture[goo_retain/painter] draw)`. The same function paints
the full reference and supplies the retained program's model reads.
`goo_retain/record_responsive` reuses measurements until a section's inputs
or width constraints change. Input binds each section's field paths at
publication. Its focused caption and size menu have separate dependencies.
For [Textarea](styled_jz_textarea.foil) and [Questionnaire](styled_jz_questionnaire.foil),
`measured_call` infers the paths from the section's measurement function.
For a dynamic collection like Input, `watched` takes the field paths from
the controls themselves. A shared field can affect several sections. If a
new measurement at the same width produces equal content and constraints,
the section keeps its existing child and revision. Use `measured` for a
custom equivalence rule.
`grove_access/watch` indexes those paths once. It compares the previous and
current immutable records, skipping equal subtrees. A change wakes each
interested reader once. Leave the watch empty for a dynamic dependency
such as the focused caption. Changes to the record's key set or tree shape
force a full read. Width validity still applies when no field changed.

Treat the session token as opaque. [The checkpoint](models.foil) stores
the story ID and changed slot paths relative to the published seed.
Saving skips unchanged branches of the persistent record. Replaying a
checkpoint looks up the slots by name and rejects unknown fields.
The inspector's whole-state fork uses the same path/value pairs and includes
explicit empty values. Reordering role declarations leaves both kinds of
checkpoint readable. A legacy positional `catalog:+` session opens at the
initial state. Save a named `catalog:@` checkpoint with the previous build
before upgrading if you need to carry an old session forward.

Keep edits on the supplied record so other fields survive. A leaf that operates on a
single text value can still use `line` or `page`. At publication
`bind_story` resolves the role's sole field and rejects compound roles on
that path. A retained event handler must match both its owner and its
observed record. Changing a slot through the inspector therefore invalidates
a stale handler even when the viewport is unchanged.

For nested payloads such as message bodies and undo history,
`goo_form/pack` prefixes a sequence of netstrings with `~`. Lengths count UTF-8
bytes. Each enclosing form can skip a nested document by length without
escaping the document again. `goo_form/strings` also reads earlier JSON arrays.
Use `goo_form/unpack` with defaults when a component has a fixed number of fields.

The story sets `inputPatch` on fields whose edits can
often reuse the current layout. The native gallery asks for `input-patch`.
[The catalog](catalog.foil) runs the ordinary `input` reducer once. A callback
registered with `goo_catalog/record_patch` receives the previous record,
the new record and the binding ID. It can return one `changes` array containing
`{id, value}` for inputs and `{id, text}` for single-line captions. Include
every dependent item. The renderer only applies those writes.

Return an empty row whenever an edit needs new geometry, bindings
or other effects. The catalog then prepares the whole scene from the same
new state. Showing or removing a clear button takes this path. Inspection,
saved paint variants and ordinary browser input also use full preparation.
[Catalog tests](catalog_tests.foil) compare both transitions.

## Retained search and scroll

The gallery token stores changed story slots and restores untouched defaults
from the pin. A pane can declare an inclusive `preparedFrom` to `preparedTo`
scroll range. Within that range the native host moves the prepared children
and hit regions together. Crossing a boundary requests a new window from Foil.
Before a semantic action the host sends the latest absolute offset to Foil.
For simple hover effects, Foil can supply colors or a `hoverText` map keyed
by hit ID. Controls with semantic hover still go through their reducer.

Use [`goo_pane/around`](base_pane.foil) to bound the extra content and
`covers` to include every row that can enter the clip. Publish that interval
with `prepared` only while translation preserves the whole interaction.
Keep fixed paint, such as [Theme's checkerboard](styled_theme.foil), outside
the moving pane. For a scroll thumb, `stationary` narrows the interval to
offsets that produce the same pixel position. For variable heights,
[Message History](message_history.foil) gets the bounds from the first
and last loaded rows.

When the visible range label or selection changes, keep processing scroll
events in Foil. Use `goo_pane/project` to place retained children from a
local origin. The [virtual grid](styled_jz_virtual.foil) reuses overlapping
rows and subtracts the offset before sending coordinates to the GPU.

[List](styled_jz_list.foil) keeps its section layout until the query, row
count or drag order changes. It binary-searches the line bounds and reuses
overlapping rows with `goo_retain/window`. Two extra row heights on either
side let the host move the viewport between preparations. Lazy loading
uses the exact offset so its prefetch trigger still runs. Use
`goo_pane/absolute` for the full projection of a translated group so
fractional label baselines move with the controls.

At publication, [Foil](catalog_scene.foil) prepares each card once, folds its
search terms and indexes their bytes by card number. A query checks only the
candidates for its first byte. The [resident frame](../petafab-goo/catalog.foil)
holds the ordered matches across scrolls and resizes. Visible cards reuse
local paint with a shared clip and two horizontal offsets. Search, wheel,
Return and Back update one session token on both targets.
The [browser adapter](../petafab-goo/README.md#browser-execution) forwards
events to the chosen Enki host in order. Compare the retained output to
independent pin calls with
`node extras/mounts/goo/wasm/test-retained-filter.mjs SITE`.

## Resolve service dependencies

A mount can use [provision/resolve](../../../src/foil/stdlib/runtime/provision.foil)
without a renderer. Pass typed requirements and the host's advertised
addresses. Each slot picks the first available choice in declaration order.

```foil
(provision/resolve
  [(provision/need '/io/execution ["shared" "local"] .true)
   (provision/need '/io/assets ["bundle" "local" "grove"] .false)]
  ["/io/execution/local"])
```

This selects local execution. Assets remain unbound and optional. Check
`plan.missing` before starting work. Resolution grants no permissions.

Combine independently declared requirements with
`(provision/compose [viewport controls])`. Resolution also combines repeated
slots in a flat declaration. Required consumers must agree on one provider.
Optional preferences are pooled in order when there is no requirement.
`(provision/report plan)` exposes the selected addresses and unmet needs.

For a Goo service, add a `provision/contract` to the [declarations](devices.foil)
and name it in the capability request. Declarations with the same name
compose. An explicit empty declaration succeeds. An unknown name fails
with `unknown contract`. The native driver resolves the contract on first
attachment and drops the report when the page closes.
[Mesh](../goo-paint/viewport.foil) requires indexed drawing, execution
and shaders. A packed mesh also requires an asset source. [Memory](memory.foil)
requires the actor observer.

The Apple gallery resolves visible drawing requirements through this
projection too. A read-only `model` needs a model pipeline and an asset source.
It opens the same file as an editable mesh without a private working heap.
`paint` requires the published Slang library, `backdrop` needs a snapshot
of earlier draws, and `surface` requires sampling and an asset source.
A missing or malformed model fails its binding. A bitmap with the same
name cannot satisfy it. See the [Metal checks](../petafab-engine/README.md#goobase-on-the-same-phone).

A host advertises only implementations wired
to that service. The WASM gallery has neither live service.

On a paired gallery in Eden, compare the host inventory and the mounted
bindings. Reopen the document after navigating or loading an asset.

```foil
(surface/providers (surface/open "goo_stage/program"))
(surface/capabilities (surface/open "goo_stage/program"))
```

A missing requirement gives `missing` and the unsatisfied addresses.
A selected mesh moves from `resolved` through `loading` to `active` or
`failed`. For example, the local file provider can exist while a requested
mesh file is absent. Terrain Studio keeps that failure visible in the
report when it falls back to procedural terrain.

## Request a platform capability

Use `goo_paint/request "clock-date" "today"` in the component effects to
ask the host for a local date. The prepared surface contains a single
`capability` record with `kind` and `binding`. The reducer receives that
kind, the same binding and the answer as a string. Clear the request on
receipt or advance to the next one.

The host samples once on demand. [Foil](devices.foil) resolves the chain
against one Grove record, so the date and time agree even at midnight.
An empty binding, unknown kind or repeated read ends the chain. Reading
notification availability grants no permission to send.

| Window-local address | Input | Value |
| --- | --- | --- |
| `/io/window/platform` | `platform` | native or web |
| `/io/notifications/available` | `notification-capability` | true or false |
| `/io/clock/date` | `clock-date` | local YYYY-MM-DD |
| `/io/clock/time` | `clock-time` | local HH:MM:SS |
| `/io/display/reducedMotion` | `watchMotionPreference` | last observed preference, initially false |

From [Eden](../petafab-live/README.md#inspect-a-component), open a story
such as Questionnaire and use the gallery handle from `(surface/list 0)`
in place of `"goo_stage/program"` when more than one window is attached.

```foil
(surface/devices (surface/open "goo_stage/program"))
(surface/device (surface/open "goo_stage/program") '/io/display/reducedMotion)
(surface/invoke (surface/action (surface/open "goo_stage/program") "catalog/inspect" "activate") "")
(surface/invoke (surface/action (surface/open "goo_stage/program") "catalog/paint/motion" "activate") "")
```

Read again to compare `source` (host), `value` (effective) and `owner`
(`/host` or `/local`). **Inspect → Motion** uses Shrine’s `/o` lens to
request reduced motion in just this window. Repeat both actions with fresh
tickets to restore the system setting. A local choice can never force
animation against the system preference. The other slots are read-only.

## Deliver a one-shot effect

Declare the effect in the Foil response. [The device module](devices.foil)
marks transient keys for both hosts to consume once. Repainting retained
items cannot replay a notification or export.

Attach a [chunk producer](styled_stocks.foil) with `goo_catalog/exporter`.
The producer binds the effective Grove model to a function from chunk
index to text. The portable `file-chunk` projection uses that same function.
The native export foot captures the token on activation and binds it once
after destination selection. Its private heap shares the window's compiled
package. Navigation leaves the export unchanged. A second request while
busy is declined. Closing cancels pending work. Only a completed temporary
file replaces the destination.
See [Eden job counters](../actors/README.md#shared-native-runtime).

## Window interaction

[Interaction](interaction.foil) owns the state transition. A window supplies
its current phase and the facts listed in `goo_input/edges`. The four results
are the next phase, command, focus or keyboard-ring flag, and whether to
close an expanded combo. The window keeps the opaque device and control IDs,
maps the command to the current binding and runs platform effects. Two
windows can share a pin without sharing a capture, focus or draft.

- A touch can become a tap or lock to one scroll axis. A pan stays a pan
  through release. A different pointer cannot finish it.
- A held toggle commits on a matching key release with the same focus.
  Composition takes priority. A child's Escape binding precedes dismissal.
- On a new scene the driver resolves IDs again. A press survives movement
  while its enabled ID, kind, binding and modal scope still match. The native
  gallery compares only the active binding, including its projected suffix.
  Foil chooses explicit focus, restoration or an eligible fallback.
- A scroll pane can name a previously declared `parent`. An edge forwards
  motion along that chain. Each pane keeps the fraction left over after
  rounding to a pixel. Unmounting the pane releases that fraction.
- Prepare one `tabStop` per radio group, on the enabled selection or the
  first enabled choice. Other options keep their accessible controls and
  arrow navigation. See [the group preparation](styled_jz.foil).

`goo_input/binds` decides which enabled controls and panes may receive
events. Both drivers use `goo_input/expose` and `goo_input/semantic` to
choose accessible controls and roles. The browser creates DOM proxies.
The Linux ATK bridge maps buttons, checkboxes, radios, switches, tabs,
tree items, list options, menu items, sliders, comboboxes and text fields.
Give the action a `label` even if a separate item paints its caption.
For checks with surrounding labels, use [goo_styled_check/named](styled_check.foil).
Unnamed secondary hit areas can set `tabStop` to false. Radios and roving
selections stay discoverable outside the Tab sequence. Native ATK also
keeps named actions such as calendar days when their parent owns Tab.

ATK exposes text, caret and selection in Unicode character offsets. The
native editor keeps UTF-8 byte offsets. Password, sensitive and OTP fields
expose a protected role without their contents. The bridge supports focus
and selection requests. Typing and IME still use the platform input path.
For a [custom slider](styled_jz_slider.foil), publish `role` as `slider`,
the integer position as `valueNow`, the upper limit as `maximum` and the
human-readable value as `value`. Handle absolute changes through `input`.
The lower limit is zero. Native actions carry the control snapshot version.
Changing a selection, opening a modal or replacing a control can invalidate
queued actions.

`goo_input/traits` declares which controls share an interaction rule.
The browser and native adapters supply focus, scope, visibility and group
membership. `goo_input/candidate` decides whether to skip a control, focus
it or focus and invoke it. The adapter traverses the prepared order and
applies the result. Keep these predicates in Foil when adding controls.

[Placement](placement.foil) supplies hit bounds, caret midpoints, scroll
geometry, atlas packing and the painted parts of Base choices and sliders.
[Geometry](geometry.foil) evaluates the expressions in Foil tests and emits
the same functions for WASM and C++. A conditional branch skips inactive
transition arms. Changing the event list requires rebuilding both targets.
The reader calls `geom/selected` for runs and `geom/visible` for table bands. In `goo_placement/layout`,
`(geom/predicate "selected" (derived/predicate geom/selected))` compiles
the same rule for local previews. The compiler reads a named predicate’s
typed body and folds its natural arguments, additions, strict comparisons
and conjunctions into target operations. Byte offsets fit exactly in the
host scalar. Visibility extends addition and comparison to signed fractional
pixels. A body outside this subset yields arity zero. Keep the ordinary
function for PLAN callers. Geometry export rejects unsupported predicates
before generating either target.

- The browser instantiates a closed WASM module from the pin. The worker
  shares its compiled module with the window. The module has no imports,
  memory or state. Each gallery keeps one unclipped source and one immutable
  display stream. Replacing the stream changes its identity even when the
  new bytes have the same length. The painter indexes the visible order
  separately, so scrolling can reuse the stream.
- Body scrolls project locally when the worker queue is empty and no one-shot
  effects need clearing. The next worker request carries the latest offset
  so binding checks and reflection tickets see the new viewport. Other panes
  still dispatch their own events. See the [browser test](wasm/test-browser-navigation.mjs).
- On a stable scroll the browser keeps the last quad buffer and hit bands.
  It updates a vertical offset for the moving draws and maps pointer positions
  back into the stored bands. The fixed prefix stays in place. The window
  still projects visible items for focus, accessibility and inspection.
  A changed order, clipped field, new paint, animation, overlay or fractional
  device-pixel shift can require a fresh batch. The [pointer test](wasm/test-pointer-hover.mjs)
  checks reuse and a jump to newly visible rows.
- Native builds compile `placement.hpp` into the window driver and check its
  WASM digest against the pin when opening a gallery. The standalone renderer
  includes `examples/goo_atlas/shrine/foil_input.h` in NoGraphicsAPI. After
  changing an input rule, run `extras/mounts/goo/host/build-workspace`. If
  the header differs, copy the generated file from the reported path, rebuild
  `example_goo_atlas`, and rerun the driver build. Keep the generated header
  with the renderer so standalone builds need no Shrine checkout.

## Edit masked fields and navigate text

[Text input](text_input.foil) defines the edit commands, mask transitions
and caret decisions. The generated header is compiled into the SDL adapter
and the WASM text module. Rebuild both whenever these rules change. The
[text bridge](text_api.foil) exports the formatter alongside hit testing and
movement. The browser can show the mapped caret before a worker replies.

- Set `inputPattern` to a printable ASCII pattern up to 128 bytes. Use
  `9` for a digit, `A` for a letter and `#` for either. Other characters
  are literals. Replacing a selection updates the formatted caret.
- Use `inputFraction` for numbers with grouped thousands and 0–12 decimal
  places. Use one mask per field. Invalid edits leave the old value intact.
- An `otp-input` defaults to six cells. Set `otpCells` for other lengths.
  Digits append at the trailing edge, including full-width digits from a
  paste. Shortening the limit allows an existing code to shrink one
  character at a time.
- Field positions are UTF-8 byte offsets on SDL and UTF-16 offsets in the
  browser. The text engine supplies visual rows, grapheme stops and their
  measured positions. Foil decides how to move, extend a selection, snap to
  a token and keep a caret on the upstream side of a soft wrap. Masked
  values contain only ASCII, so the resulting indices agree directly.

The native [driver test](../petafab-goo/test-retained.cpp) and
[browser test](wasm/test-browser.mjs) replay the same edits. The
[painted selection test](wasm/test-browser-glyph-selection.mjs) checks row
boundaries, drag selections and the visible caret at three display scales.
