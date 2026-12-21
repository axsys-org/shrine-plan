# Retained preparation in Goo

[Goo](README.md) · [Field observation](#observe-a-pure-record-computation) · [Components](#retain-a-component-in-foil) · [Layout](#retain-measurements-across-widths) · [Benchmarks](#compare-native-and-wasm-preparation)

## Retained display list

Each window compiles a prepared scene into one ordered list. The Foil
`goo_display` kernels in [placement.foil](placement.foil) choose the paint
operation, brush and animation curve. At pin export, `goo_packet/recipe`
specializes those rules, the field defaults and the paint-only field set
into `display-plan.h`. Rebuild both targets after changing the recipe.
The standalone interaction module omits these paint-only kernels.

Both hosts compile the generated emitter against the same [PLAN value
accessors](wasm/paint-source.h). They read normalized Foil values while
the reply is current. No heap address survives the next Enki call.

- [Native](host/borrow.hpp) writes the op, brush and common paint fields
  directly into the retained item. It keeps the existing typed lines and
  input state. Native items built without a PLAN reply can use the
  `foil_input.h` kernels directly.
- [Wisp](wasm/paint-stream.h) emits one default record and a sequence of
  word-aligned commands. Each carries a bit mask, the words that differ
  from the defaults and its length-prefixed UTF-8 labels. The renderer
  and evaluator have separate WASM memories. The browser copies the
  stream in bulk and passes a row order of byte offsets with the input
  target in the low bit.

The [resident Foil step](../petafab-goo/catalog.foil) returns the next
private frame and a public reply. Enki roots the frame and previous
projection on its traced stack. The [WASM adapter](wasm/scene.h) walks
normalized values directly, using WebAssembly `externref` to populate
host objects for bindings, accessibility and input. A worker still uses
structured cloning to send those values to the window. The explicit
string-returning `program.call` API remains available for tools.

For an ordinary item the adapter checks the previous rooted PLAN value at
the same index. A hit copies its record and inline labels from the previous
stream, adjusting the offset if a preceding item grew or shrank.
The two stream buffers belong to the WASM instance and are released on close.
Bindings, clips and key lists returned to callers are separate from the
cached objects.

For a clipped group at the same stream offset, the adapter compares its
child row by PLAN identity and checks the origin and pane. On a hit it
keeps the command range, reapplies the parent clip and reuses the child
records held in the instance's reference table. Leaving the group drops
its references. A changed child row rebuilds the group. Two horizontal
offsets can stretch the same row to a new width. Table bands also apply
the declared track clips, row positions and binding suffixes.

Ordinary frame replies omit paint-only properties. Inspection queries
and observers receive full properties. [The session test](wasm/enki-test.mjs)
checks direct value delivery, command reuse and retained search, the public pin
identity and equivalence with a full projection across width and height
changes. Run `node extras/mounts/goo/wasm/enki-test.mjs SITE/wasm --all`
with the matching WASM and P6 package to discover the catalog, check
every story's live graph and compare ten layouts per story. For Settings
the comparison excludes the additional offscreen scroll buffer.

In NoGraphicsAPI, `examples/goo_atlas/shrine/display.h` stores clipped commands
and indexes eligible targets in up to 64 horizontal bands. A pick walks one
band in reverse paint order and checks the exact bounds, clip and arc. The
result is a source index valid for this scene only. Capture and focus use
stable control IDs across projections. Dense overlapping targets can still
require scanning the whole band.

The native `View::compile_display` and [browser adapter](wasm/display-list.h)
rebuild the list on a new projection. Hover, press, focus and local reader
highlights can replay it. The browser retains static glyph spans and can
change their tint during replay. A new atlas generation, raster mode or
pixel scale invalidates the spans. Editable values, animation and material
parameters remain live. Each submission still sends the visible instance
buffer to the GPU.

Open a browser story with `&inspect=1` and read `petafab.display`. The
`builds`, `labels` and `reused` counters accumulate list builds, label
emissions and cached label replays. `visible` counts current commands.
[The hover test](wasm/test-pointer-hover.mjs) checks colors, reuse and one
submission per changed button. On browsers with `pointerrawupdate`, an
uncaptured pointer can paint a new hover target before `pointermove`.
The latter still delivers Foil actions and is the fallback for paint.
The `raw` count records which event triggered the submission. Timings end at
canvas submission and exclude physical presentation.
[The glyph test](wasm/test-browser-glyph-selection.mjs) exercises
clipping, tint changes, atlas reset and pixel scaling.

## Inspect the decision through Shrine

[Input view](input_view.foil) exports a read-only `dyed` weft over one
record. Install `goo_input_view/definition` at a transform path. Place a
`goo_input_view/sample` in the window record's `system_vocabulary/content`
slot. Read the same slot at `overlay_cache/path version transform input` as
`goo_input_view/decision`. Use the transform's x case for `version`.
The [executable example](input_view_tests.foil) installs the overlay,
materializes it outside the input subtree and checks isolation from a
sibling window.

```foil
(goo_input_view/inspect (goo_input_view/sample "touch" "motion" [1 4 15 1 1 1]))
```

The owner moved 4 pixels horizontally and 15 vertically with both axes
available. The result selects the vertical pan. Unknown phases, incorrect
arity and invalid flags produce no decision. The overlay carries neither
editor text nor permission to invoke an action. An app can publish samples
for observers explicitly. The standalone gallery executes the same rule
locally with no namespace write, connection or per-motion history.

Run `extras/mounts/goo/host/export-pin --test goo_app/input_view_tests goo_app/placement_tests`.

## Shared text engine

Both builds need the matching NoGraphicsAPI checkout with
`examples/goo_atlas/shrine/text.h`, `display.h` and `foil_input.h`. The default is
`../NoGraphicsAPI` relative to the Shrine checkout. Override it with
`PETAFAB_ROOT` for the native driver or `NOGRAPHICSAPI_ROOT` for the site.
Rebuild both targets when any of these headers changes.

[text_api.foil](text_api.foil) imports the font order and declares paint flags and
text functions. During pin export Foil emits the C++ declarations and
the loader in `wasm/text-api.mjs`. The compiler checks the definitions.
The loader checks the signatures before the first frame. Rebuild and
deploy the site together when changing this interface.

The [WASM build](wasm/text.nix) compiles [the font libraries](wasm/fonts.nix)
with Enki's pinned WASI toolchain. Serve `wasm/text.wasm` as
`application/wasm`. The browser reads the packaged font bytes and uploads
grayscale patches through `font.upload`. The module has no filesystem access.
Keep the generated font notices and `licenses/` directory with the site.

The native renderer and [browser adapter](wasm/text.cpp) use the same
FreeType fallback and coverage routines in `raster.h`, the same directional
run cache in `scene_bidi.hpp`, and the same glyph cache, row and hit-test
code in `text.h`. Masks are keyed by face, pixel size and glyph index.
Layout can measure offscreen glyphs without allocating texture slots.
Resetting a full atlas retries the visible batch with fresh coordinates.
The browser converts between UTF-16 input offsets and UTF-8 shaping offsets.
Native offsets are UTF-8 bytes. Carets on either side of a soft wrap remain
distinct. Platform IME composition, clipboard, accessibility and event
delivery still belong to the hosts.

## Observing mounted properties

[TextView](base_reading.foil) uses [derived](../../../src/foil/stdlib/derived.foil)
on native and WASM. A mounted reader owns the document, visible runs and a
small immutable scope. Selecting text updates the anchor and caret. The
highlight pass uses the positioned runs and their UTF-8 stops without waking
flow or the visible window. Scrolling updates the window. Changing the
effective width runs flow again. A subscriber to height only wakes if the
measured height changes.

[Goo publishes the page programs](catalog_runtime.foil) with the reader and
chart fields already bound. The [resident factory](../petafab-goo/catalog.foil)
pins the resulting catalog and its session entry points. Two definitions can use `system_vocabulary/goo/geometry` even when
their port numbers differ. Shared names come from the
[slot catalog](../../../slots/README.md). The chart's private properties
use [Grove slots](chart.grove) under the mount-relative root
`/gov/goo/chart`. Eden qualifies this root with the publisher when installing
the records. The standalone gallery uses the relative names directly.

Declare each input once, with a canonical key and a typed projection. For
example, these two widths can vary independently even though both are
numbers.

```foil
+ widths
  ^ maybe[[derived/source[goo_chart/input] derived/port]]
  = col derived/field/of[goo_chart/input]
    width (col system_vocabulary/goo/layout/width (\ p=goo_chart/input p.layout.width))
    clip (col system_vocabulary/goo/clip/width (\ p=goo_chart/input p.area.w))
  < bound (derived/source/bind[goo_chart/input] [width clip]
      [[system_vocabulary/goo/transform]])
  = [d source] bound
  < size (derived/definition/resolve d width.key)
  | ./some [source size]
```

1. During publication, `derived/source/bind` creates the name rows and the
   input projection together. It rejects empty and duplicate paths across
   all producers. Resolve dependency ports against `d` and retain `source`
   and the ports in the pinned closure. Reordering fields changes their
   local offsets and moves the projections with them. A new definition
   gets a fresh scope. Never persist an ordinal as a record key.
2. Give `derived/watch` the resolved ports for fixed inputs. For conditional
   reads use `./need`. An overlay takes prebound candidates in priority
   order. `derived/overlay` observes missing higher layers and stops at the
   first present value, including zero.
3. Call `derived/refresh` with the bound source, scope, state, typed input
   and build function. The projection produces the source row directly.
   The first call schedules every consumer. Subsequent calls notify only
   subscribers of changed outputs. For independent sources or absent
   properties use `derived/run` with `derived/pending` edits. Reserve missing
   slots with `./none`. Keep the returned scope and typed state together.
   The [sculpt editor](../geometry/README.md#inspect-a-stroke-from-eden)
   uses this sparse path to separate a live vertex override from a
   committed mesh update.
4. Attach a `derived/snapshot` containing `source.names`, resulting scope and
   previous clock to the prepared parts. Eden resolves the names only on
   inspection. Foil can also read a resolved port with `derived/scope/read`
   or query its current dependencies with `derived/explain`.

Each evaluation reads current values. While the sequence of distinct
ports matches, it reuses the previous list of reads. A changed branch
replaces the suffix and updates subscriptions even if the output stays
equal. Only changed output values wake downstream consumers. Explicit
publishes and removals take precedence over those wakeups.

## Observe a pure record computation

Mark the computation that is worth retaining. Its body uses ordinary
Foil reads. This example uses the same boundary as [Tabs](styled_jz_tabs.foil).

```foil
 + label
   \ m=myth
   ^ str
   ? m.field_flag('/enabled ./false) m.field_text('/title) "Disabled"
 + observed_label
   ^ derived/call[{\ myth ^ str}]
   | derived/observe[str] label
```

The compiler examines the typed body of a direct `derived/observe` call.
`reader.slots` describes possible keys. `reader.dependencies(card)` gives
the current paths for inspection. While disabled only `/enabled` is live.
Enabling the label reads the latest title. At run time `reader.active`
returns local ordinals. Resolve them to the owning graph's ports once
at publication. The [standard library example](../../../src/foil/tests/derived.foil)
shows how to do this for a single reader. Calling `reader.run` directly
always computes the result. A mounted scope owns the retained result.

For a column, give each `goo_retain/observed` a stable section name
and a reader returning a `goo_retain/strip_paint`. Pass the sections to
`goo_retain/observed_sequence`. Goo joins the slot names, watches the
effective Grove record, and supplies the column's x, y, width and the
preceding bottom edge. Parent height is unavailable to a strip.
Each distinct slot has one revision shared by all its readers. A resize
with the same record can carry the subscriptions forward while reading
the new layout edges. The full projection runs the same painters directly.

The [compiler pass](../../../src/reaver/foil-observe.rvr) follows direct
slot reads, local aliases and up to four levels of fully applied helpers,
including imports whose typed definitions are available. It generates a
small companion function for simple,
pure predicates, including equality and boolean reads. This rechecks
the predicate when collecting subscriptions. A path can be a literal,
a captured key, or a conditional choice. An unsupported predicate watches
both arms. Opaque uses of the record and unknown keys observe the whole
record, represented by an empty path and published as `<owner>/record`.
Inside an observed reader, `(grove_access/number '/count).get(m)` watches
the same slot as `m.field_nat('/count 0)`. Direct `text`, `flag`, `numbers`
and `separated` fields also participate. An externally supplied extractor
can read any slot, so the compiler conservatively observes the record.
Keep side effects outside the observed boundary.

Use `derived/capture` for a painter that also takes bounds or children.
The first remaining argument after any fixed prefix must be the Grove
record. The owner declares the layout constraints and child edges.
[Editor Diff](styled_code.foil) uses `observed_parts` to draw each side
from its own document and selection. Moving a selection can reuse the
measured document. [Button](styled_buttons.foil) observes the shared
model reader once per definition and decodes the model once per view.

Use `derived/field/via` for an explicit typed projection. The selector
runs on the old and new inputs. Equal selections reuse the numeric output.
A reader that needs geometry must include it in the selection or use
`field/of`.

Goo passes the previous input to `derived/refresh_from` automatically.
`goo_retain/band/via` uses the same rule for a sequence of sections.
Outside Goo, pass the input that produced this scope, or `./none` for
a fresh projection. Start a new scope when replacing the definition.
The selector still runs per field. For sparse edits, `run` accepts just
the edited producers and follows their subscribers. A high node ID
doesn't reserve space for the IDs below it.

[Grove bindings](../../../src/foil/stdlib/runtime/goo/slots.foil) derive
the names from published role fields and collect receiver references from
the expanded view. [Explorer](../explorer/goo_bridge.foil) always checks the
full role first. A summary reading only `note.lede` can reuse its paint on
a body edit, even though a missing required body still rejects the record.
Views containing inputs conservatively observe the full card because an
input can dereference another slot. [The wire adapter](../explorer/goo_wire_browser.foil)
passes the mounted result between pane widths and refreshes controls and
publication evidence on each call. An independent request starts fresh.

[The reordering test](../../../src/foil/tests/derived.foil) swaps width
and clip width. It checks both the numeric port and the resulting wakeups.
Run it alongside the reader and chart tests from the repository root.

```sh
extras/mounts/goo/host/export-pin --test tests/derived goo_app/base_tests goo_app/catalog_tests
```

See [dependency tests](../../../src/foil/tests/derived.foil),
[reader tests](base_tests.foil) and [Grove tests](../explorer/test_goo_browser.foil).

[Chart and Plot](styled_jz_charts.foil) share one implementation. For
Cartesian marks the reference grid has one unit per data interval. The
horizontal displacement at edge `i` is `floor(i * plotWidth / n) - i`.
`goo_paint/anchor_x` attaches the two edges of a mark to entries in the
group's `xOffsets` row. Using the same entry twice keeps a dot or stroke
at fixed size. Native and WASM apply the offsets to the original bounds
for both paint and hit testing. Circles and radar charts recenter when
there is spare width and regenerate when their diameter actually changes.

[Inspect the live graph from Eden](../petafab-live/README.md#inspect-mounted-dependencies)
to distinguish geometry, placement and caption changes. The chart series
are immutable in the program pin. Replacing the program drops the scope.

## Retain a component in Foil

Import [`goo_app/component`](component.foil). A standalone application
can mount a definition, send an event and keep the resulting frame.
For a single paint function, attach one of the two shared [leaf
programs](../goo-paint/retain.foil) to a string-backed definition.
A typed component can use `goo_component/stored` at its session boundary.

```foil
= component (goo_component/automatic goo_retain/intrinsic definition)
  child (goo_component/mount[str] component "sidebar")
  frame (goo_component/render[str] component child bounds)
  reply (goo_component/dispatch[str] component frame.after "activate" "sidebar/open" "")
  next (goo_component/render[str] component reply.after bounds)
```

Deliver `reply.effects` once. Draw `next.items` and keep `next.after`.
The binding above assumes the component has an `open` control. The
mount strips its own prefix before dispatch and scopes outgoing bindings.
A sibling’s event leaves the instance unchanged. A tick with no binding
can reach a mounted child.

`goo_component/prepare` returns just the items from `render` with an
empty cache. Both run the same plan, including constraints and placement
groups. Compare cold and warm paint at the same state and bounds. The
inspector, saved variants and independent reference checks also need an
absolute-coordinate representation. They use `definition.items`, which
is also the fallback for a definition without a plan or a declined paint.

`goo_retain/intrinsic` observes the state token, x, y and width. Use it
when the painter ignores the height in **every** state. The default
`goo_retain/bounded` also observes height. The equivalent catalog
constructors are `goo_catalog/line` and `goo_catalog/page`. Both share
the compiled schema across instances. Each mount owns its own revisions
and paint. A leaf rebuilds all its items when an observed input changes.

Use `goo_component/constrain` to project the effective bounds. For
example, [Command](styled_commands.foil) uses `goo_catalog/popup` to
ignore height while its dialog is closed. Opening it reads the current
window height. To check the constraint itself, compare the positioned
result with the absolute painter at the original bounds.

## Carry private state between paints

Use `goo_retain/record_continued[c]` when a component needs a typed cache
such as a partially prepared column. Attach it at publication.

```foil
| goo_catalog/record_retained (goo_retain/record_continued[goo_stocks/cache] '/gov/goo/data_table goo_stocks/project)
| goo_catalog/record_page "component/data-table" "component/data-table" "DataTable"
    goo_stocks/change (derived/capture[goo_retain/painter] goo_stocks/draw) goo_stocks/notify
```

The step receives an optional `c`, the current `myth`, bounds and an optional
event. Reconstruct from the record when the cache is absent. Return
`goo_retain/record_output[c]` with the new cache, record, items and an
optional Eden snapshot. The default snapshot tracks bounded paint. For
layers with independent subscriptions, [Dialog](base_overlays.foil) uses
`goo_retain/record_compose` to observe the draft only while the editor is open.

The next function captures the publication bindings and the new `c`.
Keep only data needed by the next step in `c`. Storing the previous
mount or a closure over it would keep every preceding frame reachable.
The private function stays in the mounted PLAN value. Only the public
token is needed to restore a session.

For a mounted scroll, `goo_catalog/passive` checks ownership, record and
bounds. [Data Table](styled_stocks.foil)
checks the binding and pending work before accepting it. Acceptance
commits the new record and paint together. A declined event goes through
the ordinary reducer and effects. [Message Scroller](styled_jz_threads.foil)
keeps a slot per conversation. Scrolling reuses the pane geometry, and
a draft edit affects only the main pane.

String-backed components can use `goo_retain/continued[c]` and
`goo_retain/output[c]`. [Chart and Plot](styled_jz_charts.foil) supply
their own geometry graph and use distinct owner paths.

When input needs prepared state, use `goo_retain/listening[c]` to bind
a pair of handlers to the current `c`. Attach the program once, as in
[TextView](base_reading.foil).

```foil
= plan (goo_reading/program slug)
| goo_component/retained plan definition
```

A handler can run only when its owner and public token match. Update
reads the previous paint. If the state changes, dispatch refreshes the
listening component at the last painted bounds before collecting effects.
The following render can reuse that frame. A cold dispatch uses
the definition's own callbacks until a frame is available.

The [catalog adapter](catalog_runtime.foil) feeds the same mounted program
to [scoped projection](skin.foil) in every theme and writing direction.
The program retains original paint, handlers and subscriptions. Foil resolves
palette aliases when the scope changes. The resident reply carries one
`paintScope` after the component has prepared its items. It identifies the
first styled row, the palette and direction, the reflection edge and the
resolved color tables. Default light LTR and local resets need no packet.
The [Foil display recipe](placement.foil) applies these rules while decoding
the original rows. Neither target builds a second tree of styled items.

An appearance change invalidates decoded records. A change of reflection
edge moves retained groups and invalidates absolute coordinates. Never
retain a borrowed palette pointer across a call to Enki. Full preparation
still expands the style in Foil for inspection and comparison tests.
An RTL group reflects its origin about the container, then reflects child
coordinates about local zero. The same operation reverses track clips,
signed displacements and stretch anchors. A clipped sprite's texture
origin can be negative even when its visible pixels lie inside the group.
Mirror the visible crop before applying the far anchor. When an item adds
overrides to a base record, the last width and control kind win.

The shared [property resolver](../goo-paint/properties.foil) observes
local overrides, the application and defaults in that order. Base stories
reset both values locally. The direction demo owns its own mirror.
Use `goo_type/label` with a `goo_type/role` to measure the chosen face
and size before layout. Chart and Plot supply semantic ink names this way.
Paint can also specify e.g. `fillToken` or `strokeToken`. Existing paint
without tokens still uses the original palette mapping. A palette change
cannot change font metrics. Supply new metric inputs to the component when
changing a face or size.

[Input Group](styled_input_group.foil) keeps its observation clock while
a menu or tooltip needs absolute anchors. It releases the local panels
and reconstructs them on dismissal. [Theme](styled_theme.foil) keeps the
current palette and the two panes' independent scroll positions.

## Retain measurements across widths

Use `goo_retain/fit[t]` for a value that stays valid across a range of
available widths. For example, a paragraph with a 162 px line that rejected
the next word at 194 px can reuse that line at every width from 162 through
193. Start with `goo_retain/any_width`, use `require_width` for accepted
candidates and `below` for rejected ones. The bounds apply to the whole
measurement. Zero as the upper bound means unbounded. Use `exact` for a
result that changes continuously, such as a scaled image.

```foil
= measure (goo_dashboard/wrap text size)
  fit (goo_retain/reuse[row[str]] previous available measure)
```

Keep the returned fit on the mounted child. Pass `./none` when text,
typeface, size or any other input to the measurement changes. Only the
width check is automatic. Use the inner width in the same units as
`measure`. Always place the result with the **current** bounds.

For fixed copy, call `goo_type/measure_words` when declaring the section.
It keeps the words, face and unrounded advances together. Call
`goo_type/reflow` with the current width and font size. Changing the text
or face requires new measurements. [Input](styled_inputs.foil) uses this
for descriptions. One-shot labels can still use `goo_type/fit_words`.

For a left-aligned row, `goo_retain/strip widths gap width` returns the
interval that preserves every wrap and child width. Supply the natural
child widths after their individual caps, before clipping to the row.
[Tabs](styled_jz_tabs.foil) reuses the triggers inside that interval and
stretches the heading. Changed content, a new origin, trailing controls
or evenly divided space require separate placement or a fresh layout.

For flexible columns, pass intrinsic minimum widths, including padding,
to `goo_retain/tracks`. Each line fills the available width. Tracks wrap
in declaration order, share the extra pixels and shrink to the available
width when a single minimum is too large. The returned `x` and `line` are
relative to the parent and start at zero.

```foil
= tracks (goo_retain/tracks width 8 [120 120 120])
  slot tracks.at(i)
  bounds (goo_paint/bounds (add left slot.x) (add top (mul slot.line 94)) slot.w 86)
```

Recompute the tracks on resize. [Sidebar](styled_jz_sidebar.foil) uses
one set for its cards. [Table](styled_jz_table.foil) shares a set across
the header and all rows so cells stay aligned when a column wraps.

For nested rows, columns, wrapping groups and overlays, compose
[`goo_box/node` values](../goo-paint/README.md#compose-a-layout).
[Notification](styled_jz_notifications.foil) places the selectors and each
group of commands in a padded column and anchors the menu to the resulting
field bounds. `goo_type/paragraph_box key face text size leading` supplies
a measured text leaf with the same line breaks as `paragraph_face`. Retain
the plan while its declaration is unchanged. Repositioning a measured
tree does not call the text measurement function.

Choose the smallest layout that owns the relationship between siblings.

- For a line of measured controls, `goo_retain/packed width gap ./end widths`
  returns each control's line, x and width. Use the same slots for drawing,
  hit targets and anchors, as in [Hover Card](styled_hover_card.foil).
  [Tag](styled_jz_tag.foil) uses `goo_box/strip` to paint uniform-height
  lines and advance the following section by the resulting child height.
- For nested labels and controls with stable content, declare the tree
  once. [Radio, Switch and Toggle](styled_jz.foil) use `goo_box/bind` to
  keep the measured plan when selection changes and `goo_box/project` for
  full preparation. Text leaves carry their measured lines into paint.
  Use `goo_box/program` when the structure itself depends on state.
- Put an outside-click target in viewport coordinates with
  `goo_paint/backdrop`. Mirror the anchored panel with its content and
  leave the viewport cover fixed, including over the sidebar.

The [gallery stage](../petafab-goo/catalog.foil) keeps the last two distinct
sizes per unchanged session. Returning to either restores its layout. When
the sizes straddle the sidebar breakpoint, WASM retains a separate display
buffer for each layout. During a continuous resize,
new sizes derive from the most recent compatible layout. Width-only changes
in desktop mode preserve the sidebar. Session changes drop the alternate.
Effects always come from the current event. Measure first visits separately
from reversals.

For a variable-height label, `goo_type/paragraph id text x y width size
leading ink` returns a `goo_paint/child`. Append `child.items` and advance
by `child.height`. All lines share one item ID. Use `paragraph_face` with
the face as the first argument to change the default Sans400.
[Questionnaire](styled_jz_questionnaire.foil) uses this for validation
messages and the event history. [Data Table](styled_stocks.foil) stacks
its counters when their measured widths exceed the footer. An oversized
word breaks at UTF-8 code point boundaries. Use the editor's text
services for grapheme-aware editing.

The short-label path skips measuring a line only when it has no hard
break and even the widest possible advance for each byte fits. The
[font check](base_tests.foil) verifies this bound against primary faces and
exercises the wide Arabic ligature that bypasses it.
If the bound fails, Goo measures the text at its requested size.

For a captioned control use [caption](styled_surfaces.foil) once. Its
`y` locates the card and `inset` locates the first control inside it.
Use that same origin for the hit target, menu anchor and following
section. [Date Picker](styled_date_picker.foil) shows how the popup
stays attached after the description wraps.

[Input Group](styled_input_group.foil) uses `centered` and `place_center`
to separate width-independent labels, validation and editor content from
placement. A fixed child needs no annotation. Use `goo_retain/stretch`
for the background, border and editable viewport, and
`goo_retain/trailing` for suffix controls that move together. These
helpers emit the same two edge slots used by the chart renderer.
Apply them to children inside the measured group. The direct painter
continues to emit ordinary absolute items.

Intersect two valid intervals with `goo_retain/intersect` or combine a row
of sibling intervals with `goo_retain/common`. The empty row permits any
width. Convert each child interval to parent coordinates before combining.
Use `goo_retain/inset` to lift an interval through padding. The
`line_count` helper accepts one intrinsic advance per hard line and
models the integer division used by auto-growing editors. A line exactly
as wide as the usable area starts another row in this model. For
word wrapping, use the actual accepted and rejected words instead.
[Typography](typography.foil) exposes this as `goo_type/fit_words` and
`goo_type/fit_text`. Keep the result only for the same text, font and size.
Use `goo_type/paragraph_fit` to get both the painted child and its interval.
The first word on each line sets a lower bound too. When a word splits
internally, reuse only at the measured width. For a stable set of labels,
`goo_type/measure_words` stores advances in font units. Apply
`goo_type/advance` at the current pixel size. It checks the label at the
requested index and measures a replacement if the label has changed.
If the child receives a fraction of the available width, lift both
thresholds through that fraction with `goo_retain/scaled`. For example,
[Message Scroller](styled_jz_threads.foil) gives outgoing messages
`floor(available * 8 / 10) - 26` pixels. It first lifts the word interval
through the 26 pixels of padding, then through the 8/10 ratio. Both
inverse bounds round up. A clamped bubble can still need fresh paint
inside the interval where its words fit.

For a stretching child use `goo_retain/inset_edges`. It requests an exact
measurement while the padding exceeds the available width. This keeps a
zero-width editor from expanding before its padding fits.

[TextView](base_reading.foil) retains paragraph bounds including margins.
While the breaks hold, a left-aligned paragraph at the same origin is
reused whole. If an earlier paragraph changes height, its successors move
by the difference. Centered and trailing lines realign to the available
width. Table cells retain breaks independently of column placement.
Keep only the latest measurement per part.

[Calendar](styled_calendar.foil) uses `goo_retain/viewport` to place
the month body from local coordinates. Navigation icons have their own
atlas crops and need individual clip intersections. For a scrolling row
with several anchors, `viewport_at` accepts the vertical displacement
and a row of horizontal edge shifts. Message Scroller uses leading,
trailing and centered anchors. The parent supplies the viewport and pane
identity even if the child itself stayed unchanged.

Use `goo_retain/responsive` for a collection of independently measured
children. Build a section with `goo_retain/measured` by passing a path, a
content key reader and a local painter returning `fit[goo_paint/child]`. The reader
must cover all state used by the painter. The constructor checks these
keys on model changes, checks width intervals on resize and keeps one
measurement per section on the mounted instance. It builds the dependency
graph and owns the previous frame. Writers of sections supply no cache.

`goo_retain/arrange` places these children in a column. Mark a surface
with `stretch`, a fixed accessory with `trailing` or a full-width frame
with `surround`. All displacements are relative to the width used to
measure the child, including after many consecutive one-pixel changes.
The same offsets move paint and hit bounds. Below the declared minimum
width, placement receives an empty row of shapes. Use the ordinary
painter there to handle clamped coordinates. The graph remains mounted.
Palette and direction changes leave the section graph mounted.

[Settings](styled_settings.foil) uses a custom placement function.
Its navigation depends on toolbar wrapping and sidebar width. Each
visible settings row can reuse local controls while its description
keeps the same line breaks. A height change updates the viewport.
Below 420 px of section width, **Browse settings** switches between the
directory and the active page. Choosing a destination returns to the detail
pane. The disclosure state lives with the other page disclosures. The
splitter and the hidden pane have no hit targets in this layout.
Inspect `/gov/goo/settings/toolbar`, `/gov/goo/settings/navigation`,
the children of `/gov/goo/settings/field` and `/sys/goo/transform` in Eden.

[Button](styled_buttons.foil) uses `goo_paint/run_at` to position
a wrapped line. Give each line a unique group ID based on its first and
last controls, and pass the previous lines only when their order, style
and contents agree. The callback paints in local coordinates. A change
of line membership replaces that line. A change of origin moves it.

[Data Table](styled_stocks.foil) uses `goo_paint/bound` to attach
current dimensions to a row of local control bindings. Rebind from
the original child so a resize never appends a second suffix. The
portable painter still emits absolute controls for comparison.

For long sequences, keep the measured children and flatten them once.
Foil's [row binding](../../../src/reaver/foil-builtins.rvr) uses PLAN
`Weld` directly for `row/weld` and `row/append`. It still copies both
rows. Appending every paragraph to a growing document in a loop makes
the total amount copied quadratic.

## Retain independent parts

[Questionnaire](styled_jz_questionnaire.foil) projects the available
rectangle through `goo_retain/column area 58 14 660` and then
`goo_retain/horizontal`. The column has a 58 px top inset, 14 px side
padding and a 660 px maximum width. The horizontal projection drops height.
Use it when height cannot affect placement. Keep the height for a clipped
pane like Settings. Pass `watch` as true if placement also reads state beyond
the measured children, as Settings does for navigation.

For a variable number of children, use `goo_retain/collection` as a section.
Supply a path, the ordered keys to mount, a content revision per key, a
measurement function and an arrangement function. Keys must be unique.
Reordering preserves measurements, insertion measures the new key, and
omitting a key releases its entry from the next frame. A changed revision
or an invalid width interval remeasures just that child. The collection
still scans the supplied keys. For a virtual list, supply the visible range
plus any overscan and keep drafts in the model. The
[component tests](component_tests.foil) show a collection in a clipped
viewport, including reordering, editing and removal.

For uniform rows, `goo_retain/coverage pitch count end` gives the exclusive
prepared row index and the interval of viewport ends that reuse it.
At a 384 px end with 32 px rows and enough data, prepare rows 0 through 12.
Only rows 0 through 11 are visible. [Data Table](styled_stocks.foil)
keeps row 12 ready for the next pixel. Compute visibility and clipping
from the actual viewport so an offscreen row has no active controls.

For known keys, `goo_retain/fixed` specializes the collection at publication.
It emits a measured section per name. [Questionnaire](styled_jz_questionnaire.foil)
uses this form so Eden can still address `/gov/goo/questions/section/main`
and siblings independently. Only the open dialog observes the original height.
Each section combines its paragraph, inset and action-row intervals.
Within that range, `goo_retain/arrange` moves the edges of the retained
items. A change from 660 to 659 px can move controls without measuring
any text. Compare the placed items with the full painter when testing
this path, since two equivalent frames can use different local origins.

Use `goo_retain/overlay` for an optional layer with its own reader and
painter. The reader must cover every input used to draw the layer beyond
the projected rectangle. Include the original height in the reader if an
open menu uses it and the projection drops height. Pass `none` for components
without a layer. In Eden, inspect the anchor and overlay independently of
`/sys/goo/transform` and the measured sections.

## Compose retained layers

`goo_retain/compose` takes shared fields, ordered layers and a model reader.
Each `layer[s]` owns its additional fields and paint jobs. Publication
resolves the combined graph once. Names must be unique and each producer
must precede its consumers. Declare shared fields on the parent and pass
their paths to the layers that read them. `scrolling` uses the canonical
window and transform slots. Mount independent scrolling panes in separate
component scopes.

| Constructor | Behavior | Example |
|---|---|---|
| `document` | Retain content independently of the selection and viewport. | [Editor Diff](styled_code.foil) |
| `scrolling` | Read the data and visible range for rows, then offsets and clip for placement. | [Scrollable](styled_scroll.foil) |
| `gated` | Subscribe to visibility switches from the outside in. A closed layer releases inner subscriptions and paint. | [Dialog and Sheet](base_overlays.foil) |
| `motion` | Position sampled paint after a measured edge without subscribing the preceding controls to time. | [Motion](base_animation.foil) |

For dense ranges, `goo_retain/window[t]` takes the new first index and count,
the old first index and rows, and a builder receiving a **local** index.
Pass an empty old row when the dataset or its content changes. [Data
Table](styled_stocks.foil) uses this for visible lines and the partially
prepared cells on either side. The [nested document test](component_tests.foil)
shows how to mount the same graph outside the gallery and check which
subscriptions survive when a parent closes.

When different parts change independently, give them a typed input model
and a more detailed program. [Live Region](live_region.foil) is a small example.

1. Define each source with `derived/field/of` or `derived/field/via`.
   `goo_retain/bounds` adds the
   horizontal and vertical origins, layout width and clip height. Project
   effective values where possible. Motion caps its width at 640 before
   collecting inputs.
2. Declare parts in paint order, with producers before consumers. Pass
   their input paths to `paint` or `flow`. Wrap an optional layer in
   `goo_retain/gated` for each visibility switch. The first closed switch
   stops observation. Opening it reads the latest values further inside.
   Low-level parts now take a `gates` row in outermost-first order. Use
   `[]` for an always-visible part.
3. Call `goo_retain/compose` for layers or `goo_retain/bind` for a flat
   list of parts at publication. Both resolve the paths and
   reject missing inputs, duplicate names, forward references and
   invalid edge types. The resulting program takes the previous cache,
   token and bounds. Keep its cache local to this mounted instance. Start
   with `none` when switching pages or replacing the program.
4. Attach the program to the [component definition](component.foil) with
   `goo_component/retained`. The catalog convenience function
   `goo_catalog/retained` does this for a story at publication. A resolver
   hands back the same definition. Call `goo_component/render` with the
   instance and bounds, paint `frame.items`, and keep `frame.after` for
   subsequent dispatches. The instance owns the cache. `prepare` always
   computes fresh paint for comparison or recovery.

A parent reconciles child names with `goo_component/children` using the
previous `derived/children` for that definition. Use unique local names
that survive reordering. The returned order controls paint order and the
immutable `bee` holds each child's state and prepared output. Duplicate
names reject the reconciliation. A removed name loses its state. Changing
the definition starts a fresh collection. For a sparse update, call
`publish` with the affected keys and a function returning the next child.
The [mount tests](component_tests.foil) exercise this with scoped drafts.

Use `derived/delta` when a set of active keys changes. For instance, moving
selection from day 2 to day 3 invalidates those two dates. [Calendar](styled_calendar.foil)
maps the dates into every visible month, including copies in adjacent
grids. A different month or size replaces the grid. The same calendar
projection serves Date Picker, Form and Layers. The host owns placement,
clipping and dismissal. Closing the popup releases its day paint.

Use `goo_component/decorate` to transform final items on both full and
retained paints. Named part overlays and `goo_variant/project` compose
their decorations in order and keep the underlying cache unstyled.
The catalog's interactive inspector still uses full projection for its
address and stale-value checks. A producer that manages its own cache
can expose final paint as a leaf. Its revisions describe that boundary only.

| Use | Example | What can stay retained |
| --- | --- | --- |
| `gated` | [Dialog, Sheet, Alert Dialog](base_overlays.foil) | A draft edit leaves the trigger, backdrop and actions alone. Closing releases the hidden paint. |
| `flow` and `motion` | [Live Region](live_region.foil) and [Motion](base_animation.foil) | The next section observes the preceding edge separately from its pixels. A clock tick leaves tab layout alone. |
| `scrolling` | [Scrollable](styled_scroll.foil) | A pixel scroll inside a row moves a clipped group. Crossing a row boundary rebuilds the visible row window. |
| `record_sequence_with` | [Button](styled_buttons.foil) | Each band observes its projected state and publishes a bottom edge. |
| `observed_sequence` | [Tabs](styled_jz_tabs.foil) | Each painter supplies its own inferred Grove reads. A stationary strip patches the old and new selection and keyboard focus. |
| `incremental` | [Calendar](styled_calendar.foil) | A section can use its previous model, top edge and paint to replace individual days. |
| `document` | [Editor Diff](styled_code.foil) | An editor selection or resize keeps both lexical scans and row annotations. |
| `fixed` with `overlay` | [Questionnaire](styled_jz_questionnaire.foil) | A menu edit can leave the column and its children alone. |
| `responsive` | [Input](styled_inputs.foil), [Textarea](styled_jz_textarea.foil), [Settings](styled_settings.foil) | A child holds its local geometry across a range of widths. The parent can move, stretch or clip it. |

Each form projects its actual text size separately from the menu state.
Its section IDs supply the value and paint paths. For instance,
`textarea/grow-nowrap` keeps its control ID and publishes
`/gov/goo/textarea/section/grow_nowrap`. Hyphens become underscores at
publication. Ambiguous or invalid section keys fail publication.

The program tracks the declared reads, including conditional reads.
Adding a new model read to a painter also requires declaring that input.
Recomputation can produce identical paint. In that case the existing
paint revision survives and subscribers to it stay asleep. The
[Eden profiler](../petafab-live/README.md#profile-a-native-window)
distinguishes a run from a changed result.

## Retained native and WASM preparation

The [gallery stage](../petafab-goo/catalog.foil) restores the public token on
a cold start. Subsequent events reuse the typed session when the token matches.
The stage can discard the cache at any time. It keeps one mounted page and
reuses the parent chrome while its layout inputs are unchanged. Goo binds
the theme and direction slots at publication. The stage holds the active
story index and one `goo_catalog/projection` with paint, an optional cache
and the inspection snapshot.
An unchanged session reuses its public token. A story still owns its update,
effects and paint. Actions and effects run even when the
previous paint is reusable. The inspector and saved variants use full projection.

Use [goo_paint/group](../goo-paint/paint.foil) for a prepared child whose position
can change independently of its paint. Give each sibling a stable ID, keep
children in local coordinates and pass the parent's translation separately.
`goo_paint/column` accumulates measured child heights. In
[Input Group](styled_input_group.foil) the auto-growing field changes the height
of its section. Later controls move with the section origins, retaining their
labels and input bindings. Paint overlays after arranging the sections so
they follow the current anchors.

[Data Table](styled_stocks.foil) keeps the parsed quotes for the visible rows.
Foil builds one paint column per key, including the frozen lanes. One
`goo_paint/band` covers the fully visible rows. It selects `count` rows
starting at `row` in that matrix, advancing by `stride` pixels each time.
The native projector keys each group by its logical row (`first` plus the
index in the band) and its `goo_paint/track` ID. Moving horizontally reuses
whole columns. Moving vertically retains the overlap in each column.
The band carries a shared `bindingSuffix` with the current viewport dimensions.
When the table resizes, the host updates each binding from its original child
ID and the new suffix. The cell paint stays local.
Partially visible rows get separate bands with a clip and a rule at the visible edge.
Loading placeholders and clipped rows with a row header use full layout.
The context menu resolves the column position when it opens.

The mounted table retains its typed model and the unscrolled column spans.
For a current scroll binding, Foil applies the same offset transition as
the portable renderer and clips those spans against the new viewport.
The scroll reducer writes only the changed `scrollX` and `scrollY` slots.
Both retained and cold transitions use `goo_stocks/offsets`.
A stale revision, different viewport, pending timer, lazy loading or live
refresh takes the ordinary update and effects path. Persisted session
tokens and shared story stores use the same commit path in either case.

Only the visible columns enter the matrix. The cache also keeps at most one
neighbor on either side. Initial layout primes the edges. When scrolling
exposes a new neighbor, each step prepares a fraction of its cells equal to
the distance moved divided by the column width, rounded up. For example,
moving 48 px past a 100 px column with 26 rows prepares 13 cells. A reversal
can use the departing column. A jump finishes any missing visible cells
immediately. Changing the model invalidates speculative cells too.

This adapts the partial preparation described in Apple's
[SwiftUI Group Lab](https://developer.apple.com/videos/play/wwdc2026/8006/?time=1440)
and the scheduling technique in [Okasaki, chapter 4](https://www.cs.tufts.edu/~nr/cs257/archive/chris-okasaki/dissertation.pdf#page=52).
The amount of work depends on scroll distance. All of it runs inside the
measured Foil request, with no background timer or display deadline required.

[Theme](styled_theme.foil) shares filtered groups between its two panes.
Scrolling one keeps the other intact. [Settings](styled_settings.foil)
can move its bounded content strip locally while menus are closed.
[Charts](styled_jz_charts.foil) keep a bounded window
of cards and attach one viewport clip to each group. A row leaving the window
can be released. Hits, text baselines, pane clips and overlay anchors all use
the current projection.

Keep the ungrouped implementation available as a reference for site builds and
diagnostics. Set `GOO_FULL_PROJECTION=1` to bypass the native companion and
prepared scroll windows. Run the differential test from the Shrine root with
a built native gallery and the adjacent NoGraphicsAPI checkout.

```sh
c++ -std=c++20 -O1 -I../NoGraphicsAPI/include \
    -I../NoGraphicsAPI/examples/goo_atlas/shrine \
    extras/mounts/goo/scripts/check_virtual_list_events.cpp \
    $(pkg-config --cflags --libs sdl3) -o .check/test-virtual-events
.check/test-virtual-events
c++ -std=c++20 -O1 -I../NoGraphicsAPI/include \
    -I../NoGraphicsAPI/examples/goo_atlas/shrine \
    extras/mounts/petafab-goo/test-retained.cpp \
    $(pkg-config --cflags --libs sdl3) -o .check/test-retained
.check/test-retained .check/goo-host
goo=extras/mounts/goo
"$goo/host/export-pin" .check/bench.json goo_app/resize_bench goo_resize_bench/plan --text
for mode in typing table columns history journal; do
    .check/test-retained .check/goo-host "--$mode" .check/bench.json || break
done
```

## Compare native and WASM preparation

Use the native package and test executable built above. The [Foil workload](resize_bench.foil)
defines the desktop height and width changes, the second desktop width
boundary, a phone width change and a run of previously unseen widths.
The [runner](wasm/bench-gallery.mjs) discovers routes from the published
gallery and rejects different P6 files before sampling either host.

```sh
goo=extras/mounts/goo
"$goo/wasm/build-gallery" .check/goobase .check/goo-host
node "$goo/wasm/bench-gallery.mjs" .check/bench.json .check/goobase \
    .check/test-retained .check/goo-host > .check/resize-results.json
node "$goo/wasm/enki-test.mjs" .check/goobase/wasm --all --bench .check/bench.json
```

Each sequence has 16 warmups and 64 measured requests. The output includes
every measured duration in milliseconds, nearest-rank p95, maximum and the
number over 1/240 second. Native measures the in-process window request.
WASM measures the same stage through Node. Neither clock includes GPU work
or presentation. Run `petafab-engine/check gallery interaction` with
`GOO_WASM_SITE=.check/goobase` for browser coverage.

The separate `test-retained` correctness run exercises the native input consumer offscreen. It interleaves edits and undo
in two copies of the same editor, closes one, and opens a fresh copy. It compares visible items,
selection and copy effects, nested panes, overlays and bindings across full and
retained preparation. It leaves the system clipboard alone.

`--typing` reports CPU time for 100 successive Textarea edits followed by 64
MessageScroller edits in the same window. It checks every value, returns to
Textarea and checks Undo. The timer surrounds the native input request and
excludes rendering and presentation. Use the same build and machine for
comparisons.

Append `--charts` to the `bench-gallery.mjs` command before the output
redirection to run the focused Chart and Plot comparison on both targets.
Each alternates widths 1000 ↔ 1001 and
1001 ↔ 1002 at height 720 on both pages, warming up for 16 events before
measuring 256. Times cover native window requests or WASM preparation
through display-list delivery. GPU presentation is outside these tests.

`--table` measures the same native request boundary at 937 × 1172. It
checks the resulting offset after each of 64 one-pixel and 64 wheel-sized
steps per axis. Use `GOO_FULL_PROJECTION=1` to time the full layout path.

`--columns` drives 2,048 horizontal events at 1 px and another 2,048 at
48 px, reversing at the edges. It checks each offset, identifies incoming
columns by the first row's action IDs and counts requests over 1/240 second.
The timing includes the work done ahead of each arrival.

TextView and Text Selection share the same selection rules
on desktop and in the [browser](wasm/prepared-scene.mjs). Foil's [reader geometry](base_reading.foil)
provides UTF-8 caret stops and paint order for links and styled runs. Native
single-span drags keep their renderer preview. Other visible spans reuse
the current geometry until the pointer reaches an autoscroll edge or a
different command changes the frame. Foil handles edge scrolling, copy,
cancellation and release. During an active native edge drag the latest pointer
sample travels with the next scroll tick. Leaving the edge, copying or releasing
still preserves event ordering. Run the browser tests against a
served build with `GOO_WASM_URL` and a local Playwright installation.
`wasm/bench-browser-input.mjs` checks visible result IDs and count as well as field
echo. `GOO_REQUIRE_PREVIEW=1 node extras/mounts/goo/wasm/test-textview-pointer.mjs`
compares dragged highlights with committed geometry. Set `GOO_EARLY_DRAG=1` to
start rich drags before the worker acknowledges the press. Timings end at canvas
submission. Measure the browser's actual refresh cadence separately.

Run the [catalog check](wasm/catalog-inventory.mjs) on a built site with
`--require-complete --inspect` to verify routes and editable inspectors.
