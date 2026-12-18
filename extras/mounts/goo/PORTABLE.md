# Portable renderer descriptors, version 1

Ported onto main October 19, 2026. These are additive fields on the existing display
and Explorer render contracts. Existing HTML, display version 1, publication
routes, and action admission remain supported. UIKit adoption is separate from
this server contract; a client does not gain support merely by decoding a field.

## Protobuf response transport, wire version 2

The Explorer mount accepts `wire=protobuf-v2` in queries/forms. It returns
`application/x-protobuf` using the named domain messages in
[protocol/goo.proto](protocol/goo.proto). Omission retains legacy JSON. Duplicate,
unknown, and the rejected generic-v1 selector return HTTP 415 before admission.
Transport versions are independent of display/profile versions.

The response oneof carries presentations, layout bundles, source pages,
snapshots, operation receipts, or failures. Geometry is finite binary64. Text,
paint, semantics, bindings and branded run myths have dedicated fields and
messages. The ordinary preparation encoder reads actual typed preparation
objects and scalar bits, without a JSON display or HTML intermediate. BAT
chunks share storage and flatten once at the HTTP boundary. Some existing
server domain APIs (paint tables, binding descriptors, pane/tree descriptions)
still require typed adapters; their arbitrary JSON shape is not the protocol.

Supported response families are `/goo/render` ordinary/native/pane views and
layout bundles, `/goo/source`, `/goo/status`, `/goo/operation-status`, `/goo/act`
and `/goo/edit-value`. Pipeline captures, patch packets, inspection captures and
catalogs retain JSON pending their own domain schemas. Binary pipeline, patch
and inspection requests fail explicitly. Workspace bootstrap uses JSON because
it may contain patch packets. See [protocol/README.md](protocol/README.md) for
implementation boundaries and regeneration instructions.

Requests remain URL-encoded. Freeze the selector with the original invocation;
retry exactly the same ID/body. A malformed successful action reply remains an
unknown outcome. Persisted receipt representation and action admission are
unchanged. Descriptive metadata and skipped unknown fields grant no authority.

The egui decoder bounds responses to 8 MiB, nesting to 64 levels, and total
messages/fields to 250,000. It rejects duplicate singular fields/oneof cases,
missing required fields, malformed wire types, invalid UTF-8, overflowing
integers and nonfinite geometry. Models still validate profile/font identity,
context, node IDs and binding joins before mounting. Ordinary models deserialize
directly; diagnostic JSON is projected on demand from retained protobuf bytes.

## Ordinary paint and meaning

Every `display.nodes[]` entry now has `paint` and `semantics`. Both have
`version: 1`. Coordinates, fonts, lines, payload, config and image `src` retain
their existing definitions in [HTML.md](HTML.md).

`paint` describes the resolved normal appearance:

| Field | Meaning |
|---|---|
| `units: "css-px"` | Logical units, before platform device-scale conversion |
| `colorSpace: "srgb"` | Six-digit `#rrggbb` colors |
| `foreground` | Text and current-color decorations |
| `background` | `{kind:"none"}`, `{kind:"solid",color}`, or `{kind:"linear-gradient",angleDegrees,stops:[{offset,color},…]}` |
| `border` | `{width,color}`; solid border drawn inside the allocated box |
| `corners` | `{kind:"radius",radius}` or `{kind:"ellipse"}` |
| `clip` | Whether the primitive clips its contents to its shape |
| `states` | Optional `highlight` and `focus` outline recipes, each `{width,color,offset}` |
| `marker` | Status text only: `{kind:"circle",diameter,gap,color:"foreground"}` |
| `image` | Images only: `{fit:"cover",clipToCorners:true}` |

Gradient angles use the CSS convention: 0 degrees points up, 90 points right;
angles apply in physical coordinates even in RTL. Stops are fractions of the
gradient line, with equal offsets representing a hard transition. Radii follow
CSS overlap reduction within the supplied box; an ellipse has half-width and
half-height radii. Borders and radii are already in logical pixels and are not
multiplied by `textScale`. The status marker diameter is already scaled. Paint
its first-line marker using the reserved `prefixAdvance`, supplied baseline,
and direction; do not add another gap to the line box.

The state recipes describe appearance only. Focus/highlight ownership stays
local. Focus means the HTML-equivalent visible keyboard focus; its outline
wins over highlight when both apply. A host may provide platform accessibility
focus separately. Image cover cropping uses the center of the source image;
image corner clipping applies even when the primitive itself has `clip:false`.

Paint is generated at build time from the **verified pinned Mash CSS** plus
profile geometry. Fixed recipes are precomputed constants, so runtime rendering
does not repeatedly format their numeric literals. Runtime consumers do not parse CSS. The bounded importer
rejects unsupported selectors, properties and paint values. An ordinary HTML
button currently uses the browser's light-profile black ButtonText baseline;
the portable recipe makes that color explicit. Primary and destructive flags
follow the CSS cascade, including their combination. The normal bar fallback
is the existing 73% fill. Configured bars preserve HTML's multiply-before-divide
arithmetic and default gradient when the multiplication overflows.

The vendored profile and its content hash are unchanged: this is a new lowering
of the existing artifact, not a modified artifact presented under an old hash.
`paint.version` versions that lowering vocabulary. A future profile change
still requires the regular verified import and asset revision update.

`semantics` supplies platform-independent meaning:

| Role | Fields beyond `version`, `role`, `label` |
|---|---|
| `text` | None; includes current static text/code presentations |
| `group` | None; grouping does not require a separate accessibility element |
| `button` | None; activation comes from the control binding |
| `textbox` | `value`, `editable:true`, `multiline:false` |
| `slider` | `value`, `editable:true`, `multiline:false`, `range:{minimum:0,maximum,value}` |
| `checkbox`, `switch` | `checked` (boolean), `value` (`"true"` or `"false"`, also `"mixed"` on checkboxes), `editable:true`, `multiline:false` |
| `colorwell` | `value`, `editable:true`, `multiline:false`; opaque sRGB, no range |
| `image` | None; covers image, avatar, presence and media presentations |
| `progressbar` | `range:null` when no semantic value exists, otherwise `{minimum:0,maximum,value}` |

A bound Grove input can request a native editor, for example
`input(%/width, "slider", {[max]: 12, [label]: "Stroke width (px)"})`
or `input(%/ink, "colorwell", {[label]: "Stroke color"})`. Both remain
ordinary input bindings. A slider uses whole steps and requires an integer
maximum of 1–65535. Its string is the nonnegative decimal value, or `""` for
no override; in that case the numeric range value is zero for positioning
only. A color is `#RRGGBB` (case insensitive) or `""`. Clients must preserve
the distinction between inherited, explicit zero, and explicit black. Plain
and rich text inputs keep their existing contracts.

Foil callers can build the same primitive with
`goo_gui/integer_slider id label maximum override`, where `override` is a
`maybe[nat]`. Preparation retains the original string and publishes the range
alongside it. Explorer offers a range input and a **Default** checkbox. Petafab
draws a track and thumb from the prepared box. A hollow thumb indicates an
inherited value. In Petafab, drag or use the arrow keys for one step,
Home/End for the endpoints, and Page Up/Down for a tenth of the range
(at least one step). Delete, Backspace, or a secondary click restores the
inherited value. A bound action collects the draft. For example, pressing
Home on an inherited slider submits `"0"`, while clearing it submits `""`.

`goo_gui/checkbox id label checked` and `goo_gui/switch id label checked`
construct controlled boolean inputs. In Grove, use
`input(%/enabled, "switch", {[label]: "Live preview"})` with a plain string
slot holding `"true"` or `"false"`. A click or Space toggles the local draft.
The displayed Save binding submits the canonical string alongside other
inputs. The prepared `checked` property is an optional protobuf field (8).
Older nodes omit it and retain their existing encoding. A mixed checkbox has
`checked:false` and `value:"mixed"`. Explorer reflects this value in the
native checkbox’s `indeterminate` property. A switch accepts binary values.

To build a group, import `goo_app/gui` and supply stable control IDs. This
Foil expression constructs a group with one of two tracks checked.

```foil
| goo_mixed/make "tracks/all" "All tracks" .true
  [(goo_mixed/child "tracks/drums" "Drums" .true .true)
   (goo_mixed/child "tracks/bass" "Bass" .false .true)]
```

The constructor returns `.none` for empty or duplicate IDs. Labels can repeat.
For a constructed `state`, `goo_gui/mixed_checkbox_group "track-list" state`
produces a Goo column using those IDs and labels. Give the column its own ID.
`goo_mixed/controls state` supplies the same ordered controls and their enabled
flags. For a view with input bindings, `goo_gui/mixed_checkbox_surface id state slot_for`
returns the visible tree and ordered bindings including disabled controls. The
caller maps each ID to its application input slot through `slot_for`. Bind the enabled IDs to `goo_mixed/activate state id` for a click or
Space, or to `goo_mixed/input state id value` when the host already supplies
an absolute value. Dispatch exactly one action per activation. Absolute
`"true"` and `"false"` requests can be retried. The parent aggregates enabled
children and leaves disabled values intact. A group with no eligible children
has a disabled parent. [Group implementation](mixed_checkbox.foil) ·
[All files and All layers examples](mixed_checkbox_demo.foil) ·
[Foil preparation and state tests](mixed_checkbox_tests.foil)

For a Petafab scene, import `goo_app/checkbox_paint`. Pass the surface, the
parent control ID and the available width to `goo_checkbox_paint/prepare`.
Keep the resulting choices while the group’s structure, bindings, labels and
enabled flags hold. For each value change, call `goo_checkbox_paint/group prepared state place`.
Your `place` function takes a depth and a row index and returns `goo_paint/bounds`.
The group reads values by bound ID and paints the rows in prepared view order.
The row is the click target. The keyboard focus ring belongs to the indicator.
The gallery supplies the card and indentation, so another pane can give the
same choices different bounds. [Prepared bindings](checkbox_paint.foil) · [Checkbox appearance](checkbox_items.foil) ·
[Shared paint items](petafab_paint.foil) · [Gallery layout](mixed_checkbox_renderer.foil)

`goo_gui/progress id label completed total` constructs a read-only bar with
a named semantic range. Use whole counts, for example
`goo_gui/progress "index-progress" "Files indexed" 25 100`. It returns
`.none` for a zero total, a count above the total, or a total above
9,007,199,254,740,991. Both endpoints are supported. Petafab draws the fill
and track in one rounded rectangle with a color stop at the prepared fraction.

Run the native event replay and Chromium binding replay from the Shrine root.
Add `--wayland` to the first command for screenshots and a pixel check on a
private Sway seat. The capture uses the built Petafab renderer, wtype, grim
and ImageMagick.

```sh
python3 extras/mounts/goo/scripts/check_gui_slider.py --out .check/petafab-gui/slider
node extras/mounts/goo/scripts/check_slider_browser.mjs .check/petafab-gui/slider/fixture.json ../mash
```

To compare keyboard activation with the [GPUI Kit fixture](scripts/bench-gpui-input/README.md),
build both renderers and the Wayland input probe. The harness measures Space
down to the first compositor capture showing the checked or restored indicator.
It verifies the focused unchecked image before sampling, uses the same 12×12
pixel crop for both hosts, and alternates host order across trials.

```sh
python3 extras/mounts/goo/scripts/check_gui_slider.py \
  --prepared-fixture .check/petafab-gui/slider/fixture.json \
  --toggle-probe /tmp/petafab-input-probe --kit-reference "$KIT_REFERENCE" \
  --hz 240 --pairs 100 --warmups 12 --trials 4 --out .check/petafab-gui/kit-checkbox
```

Names match the existing HTML intent: inputs and progress bars use the explicit
nonempty config label or slot; image-like primitives use the explicit label,
payload, or kind fallback. Buttons/static text use their payload. Original
strings are retained; HTML parsing normalizes CR/CRLF, and native editing applies
its own single-line/composition behavior. A fallback painted bar does not invent
a semantic progress value. Neither `editable:true` nor a button role grants
action authority. Busy, selection, disabled state, focus and accessibility
notifications derive from the admitted local session state.

## World theme rules

For live preparations served by Explorer, the immutable Mash profile supplies
the baseline. A world may also publish design rules in direct children of
`/<world>/app/goo_theme`. A rule's `/sys/goo/theme_design_slot` is a path to
a typed, validated `goo/design` on that same record. Only this registry is
consulted; a design on an ordinary application record is not a global default.

After resolving semantic kinds and roles, before measurement, Reaver applies
each optional design property in order: shared kind (button, text, code or
input), then `text_<role>` for text, then an explicit node design. An absent
property inherits; zero and black are explicit. This changes prepared
geometry, wrapping and paint, not the pinned base profile or font identity.
There is no client palette to merge. An ordinary preparation uses one
namespace snapshot for theme rules and data.

The zoo presents two other declarations inside its theme editor; a draft
replaces only the selected rule in memory for that preparation. Publish is
an ordinary action targeting the rule record, with the normal expected
version and invocation receipt. A fresh preparation in any app sees the new
defaults. Publishing does not push a replacement into a mounted editor.

## Fixed-pitch pane publication

A Foil publisher can serve a version-1 `fixed-pitch-pane` as its entry or
include that descriptor as a child in a published Petafab pane description.
Supply a stable `id`, immutable `revision`, integer `count`, `pitch`,
`height`, `overscan`, and a same-origin `page` path. Optional `params` are
string query arguments and `initialOffset` is a scroll offset in CSS pixels.
The host adds `width`, `height` and `offset` to each page request. Call
`goo_virtual/viewport` and `goo_virtual/page win width revision row_at inputs_at`.
The latter runs ordinary Goo preparation and returns the window bounds plus
each mounted row's key, index, content-space origin, display and editable
node IDs. Give the publisher a new revision when the key ordering, data or
bindings change. Give sibling occurrences distinct keys when mounting the
same source twice. Petafab includes the parent publication and occurrence
path in each nested pane's editor identity. [Ledger publisher](../virtual-ledger/mount.foil) · [Host and nested pane checks](scripts/check_workspace.py)

A pane whose rows can be derived from a local recipe may include a
`localRecipe` field. `goo_virtual/published_recipe` takes a mount, module,
namespace, entry name and a typed Foil pin. Its version-1 ABI,
`goo-fixed-pitch-page-v1`, accepts `count width height offset` as naturals
and returns a string containing the same page JSON as the HTTP endpoint.
The descriptor carries the lowercase, wire-order SHA-256 from
`PinHash` of the compiled recipe. A local installation can resolve that
identity to previously admitted code. Changing a dependency of the
compiled recipe changes its identity. The ordinary page route remains
available to clients without that installation. A provider that reads a
live record must also supply the record data and matching revision before
its rows can be prepared locally. [Ledger recipe](../virtual-ledger/recipe.foil)

`goo_virtual/published_template_recipe` publishes an installed pin with ABI
`goo-fixed-pitch-template-v1` and the same four natural arguments. Before the
first page, the host calls the pin with `0 0 0 0` to read its prepared row
template. The response has `slots` and an ordered `fragments` array. Strings
hold literal JSON and positive integers select one-based whole-value slots.
For ordinary positive viewport widths the pin returns the usual page envelope.
Each entry in `rows` is a fixed-length array of JSON bindings. Substituting
these values produces the row's full display, stable key and input bindings.
The ledger derives its template from one Goo-prepared textbox. The host
retains the template for the installed pin's lifetime. [Template compiler](application_json.foil)

A regular source may also include an `indexed` plan in the discovery reply.
It declares the source `revision`, `pitch`, `overscan`, and one binding term
per slot. The terms `["index"]`, `["top"]`, and `["width"]` supply the
zero-based row index, its absolute content origin in CSS pixels, and the
viewport's CSS width. `["formatIndex", base, prefix, suffix]` formats the
nonnegative integer `index + base` in decimal between two strings. A host
that admits the plan can bind a freshly requested window immediately.
The same Foil pin evaluates the terms and serves compact pages to hosts that
use per-window calls. The ordinary HTTP route still runs full Goo layout.
[Foil binding terms](virtual_list.foil) · [Published ledger plan](../virtual-ledger/recipe.foil)

Petafab resolves installed recipes from a trusted directory by ABI and
pin. An indexed template takes one discovery call over an anonymous pipe.
The driver closes that evaluator before painting and binds later windows in
memory. A dynamic recipe can continue using a private GPR1 pipe. Without
a matching installation the driver uses the published HTTP page route.
Each pane retains four prepared windows, its own focused editor and changed
drafts. The renderer clips painting and hit testing to the row and pane.
A changed recipe pin creates a new pane identity.
[Foil host](workspace_host.foil) · [Native driver](host/workspace.cpp)

Each native `Window` owns one [PLAN evaluator](host/plan.hpp). Its store,
heap, thread, roots, staged operation, error and reflection output live until
that window closes. Panes borrow the evaluator and keep separate rooted slots.
Closing the live channel and panes precedes releasing the evaluator. A second
window loads its own copy of the verified bundle. Raw PLAN values must stay
with their originating evaluator. The browser keeps the same reactor ABI
with one evaluator per WebAssembly instance.

On Linux the launcher defaults to `PL_HEAP_HUGE=0` for Enki. An explicit
setting in the launching environment takes precedence. The Linux workspace
starts with two 256 KiB semispaces. The [native gallery](host/plan.c) starts
with two 4 MiB spaces on Linux so the retained table fits alongside temporary
scroll allocations. Enki copies live values from one space to the other
during collection. The [native Linux build](host/session.nix) keeps the first
4 MiB of each space available for reuse and discards pages beyond that
boundary in the evacuated space. This avoids faulting the same pages back
in on each scroll. The heap can still grow as needed. Smaller heaps allocate
no extra pages. Closing the session frees both spaces.

Set `PL_CODE_STATS=1 PL_JIT_STATS=1` when launching a native workspace to
check the installed viewport code and native execution counts. The packaged
P6 laws load before the first viewport call, so Enki can report zero laws
compiled at runtime even with a bytecode entry. For differential checks
use `PL_JIT=0` for bytecode only or `PL_NO_BYTECODE=1` for the interpreter.
Unset these variables for normal timing runs.

`--page-report FILE` or `PETAFAB_PAGE_REPORT=FILE` enables per-event JSONL
measurements. `transport` is `in-process` and `replyBytes` is zero.
`pageSource` selects the provider, `recipePin` identifies the publication and
`cacheHit` records whether the pane reused a prepared window. On a miss,
`localRecipeNs` or `pageFetchNs` includes obtaining, validating and preparing
the rows. Both are zero on a hit. `prepareNs` covers the workspace viewport
call and projection of the positioned items. The monotonic timestamps
`providerStartNs - prepareStartNs` measures placement including the native
argument and result checks. `foilCalls` counts calls to a local row recipe
only. An indexed view still evaluates the Foil viewport when that count is
zero. The renderer records entry and return in its own page trace.
The [trace joiner](scripts/summarize_virtual_page_trace.py) also accepts
older captures that include socket timing fields.

## Explorer control bindings

Ordinary surfaces and patch body controls retain their existing flat fields.
`captures` is always present, including `[]`. Each control also has:

```json
{
  "binding": {
    "version": 1,
    "kind": "invoke-and-become",
    "nodeId": "/example/view:3",
    "route": "0.1.2",
    "slot": "/example/next",
    "captures": [{"slot": "/example/about", "selection": "/example/current"}],
    "presented": true
  }
}
```

`kind` is `input`, `invoke`, `become`, `invoke-and-become`, or `none`. `nodeId`
joins the **local display**, while `route` addresses the original declaration
for admission. `slot` keeps its existing meaning: input argument slot or become
destination. An absent slot remains the legacy empty string. Capture references
identify the lexically resolved selection; they are not captured live values.
The client freezes input and selection evidence when it creates an invocation.

Bindings are produced after pane route and patch occurrence ID rewriting.
`presented:false` means source metadata survived but its node is absent from this
prepared display; do not manufacture a widget for it. Width-dependent visibility
can change that flag. Legacy flat fields and the nested binding describe the same
control. Existing `/goo` action checks still decide whether a request is valid.

## Portable patch occurrence content

A patch description adds `contentVersion:1`. Its existing `scene`, `contents`,
`controlsHTML`, and `offerBindings` remain. Each `contents[]` occurrence adds an
ordered `content[]` sequence:

| `kind` | Fields and interpretation |
|---|---|
| `body` | `key` (declaration route), `profile`, `context`, `display`, `controls`; an ordinary prepared body |
| `port` | Scene-local `key`, accessible `label`, `moves:[]` |
| `handle` | Scene-local `key`, accessible `label`, `moves:[{direction,dx,dy,label},…]` |
| `select` | Scene-local `key`, accessible `label`, `moves:[]`; selection only |
| `presentation` | `key`, `label`, absolute `target` and `slot`, `units:"css-px"`, `rect:{x,y,width,height}`; an embedded ordinary presentation reference |
| `label` | Scene-local `key`, recursive `children[]` content |

Static declarations and typed dynamic populations both carry `content[]`. Dynamic
populations remain passive: portable content does not grant domain action authority.
An embedded `presentation` supplies the same validated subject, slot and rectangle
as the browser frame. A supporting client requests and validates that ordinary
presentation separately, in its own owner; it must not parse the HTML or treat the
reference as action authority. Selection affordances never acquire movement deltas.
Unknown content kinds must be diagnosed rather than silently omitted.

Bodies are encoded from the **same checked preparation** used for their HTML.
A patch-node body uses its scene rectangle width when available, matching the
existing HTML path. Body display coordinates are local to that body. Scene
occurrence geometry supplies placement; renderers must not interpret the body
coordinates as scene coordinates. Sibling bodies keep declaration order. Port
and label keys refer to the enclosing occurrence, not globally unique objects.
A handle is a logical move affordance; the host can choose native controls or
accessible actions instead of copying the HTML corner placement.

The four movement descriptors currently carry +/-10 scene-unit X/Y deltas.
HTML movement buttons are generated from those same descriptors. Top-level
`connectionControls` contains `{key,controls:[…]}` groups. Controls are
`{kind:"disconnect",connection,label}` or
`{kind:"reconnect",connection,endpoint,label}`. These also generate the legacy
connection-control HTML.

These affordances do **not** introduce new operations. The scene's offered
operations, occurrence lifetimes, endpoints, candidate constraints and existing
`offerBindings` determine availability and admission. An offer binding's
`control` is the same finalized control emitted for its ordinary operation body;
its `argumentSlot` identifies the ordinary input used for the operation payload.
The client still owns gestures, candidate choice, camera state, previews,
acknowledgement coverage, and reconciliation. Hosted workspace session receivers are
forbidden from exposing domain invocation through patch occurrences just as
through ordinary surfaces.

## Trusted host capabilities

Explorer `/goo/render` results add `host`. It is `null` for ordinary rendering or
a legacy installed receiver without a descriptor. A registered workspace exposes:

```json
{
  "version": 1,
  "kind": "workspace",
  "declaration": "/example/workspace",
  "navigation": {"kind": "workspace-session", "sourceSlot": "/example/source_path"},
  "operations": [
    {"key": "/example/reload", "kind": "mount-rescan", "source": "/example/source"}
  ]
}
```

The endpoint configuration is stored beside its installed receiver and read
from the render's immutable namespace state. Its declaration must match the
registered receiver. Query parameters cannot create or replace it. The existing
HTML `data-operations` and the portable operations array share one generator.

`workspace-session` identifies main's stored-context contract. The receiver is
the allocated `/{self}/goo/ses/{numeric-id}` record, not the requested source.
`sourceSlot` names the path slot in that record. Refresh sends the session address
as `target` with the installed workspace declaration. Browser navigation enters
the configured workspace endpoint with its `path` query; that endpoint validates
the source and allocates a new context before returning the page. Changing the
source is not a `/goo/render` request against an arbitrary subject.

The existing configured workspace endpoint now accepts `GET ?path=...&format=json`.
It uses the same validation and stored-session allocator as HTML entry and returns
`{version:1,target,source,view,host}` as JSON. `target` is the allocated session,
`source` is the admitted requested path, and `view` is the installed declaration.
Only `path` and `format=json` are accepted for JSON entry, with no duplicate keys;
query fields cannot select a different declaration or manufacture capabilities.
The endpoint URL remains explicit host configuration; the descriptor does not
discover endpoints. After entry, send `target`, `view`, and `workspace=view` to
`/goo/render`. Validate the resulting host/declaration and context before mounting.
Navigation stages another entry and preparation before retiring local owners.

### Pane routes

A Grove pane can publish a route alongside its receiver role. For example:

```grove
comparison =
  @pane
  #on ; %/pair
  #for ; /sys/slot/chunk_compare
  #route ;
    name: compare
    left: %/left
    right: %/right
  ...
```

Each argument binds a required query value to a path-typed receiver slot. All required
receiver fields must be bound. The first binding supplies the workspace entry's
`source`. An optional `reveal: /sys/slot/...` enables citation evidence for that
source. The workspace automatically exposes its entry pane's route. Its mount
manifest may also export additional declarations with `"panes": [[...], ...]`.
The host checks the published declarations and rejects duplicate route names.

Use `/<workspace>/<name>?left=…&right=…` for a shareable location. The native
session entry request adds `format=json`. Encode values once as query arguments.
The older `/<workspace>?route=<name>&...` form also resolves. Reaver checks the
argument names, paths, workspace root and each subject's admission before
allocating the pane receiver. Entry JSON echoes `destination` and `arguments`,
alongside the ordinary workspace fields. A reveal-enabled route also returns
`readSlot` and optionally `at`, the tuple
`[documentPath,startByte,endByte,exactQuote]` with exclusive UTF-8 offsets.

A routed text run carries a `/sys/link` path, matching `/sys/navigate` path,
`/sys/route` text naming the route, and one path pail per argument under
`/sys/route/<key>`. The link target must occur among the arguments. A citation
can also carry `/sys/navigate_at` text containing the evidence tuple. The reader
checks the revision, boundaries and quotation against its prepared text and
displays a stale quotation as unresolved. Route entry grants no action binding.

Native Back and Forward keep a local cursor and a scroll viewport per visit.
Opening, revisiting, and pasting stage an admitted session and a freshly
prepared workspace. The cursor moves after editor guards and installation
succeed. Copied locations can be opened in another egui session configured
with the same server and workspace endpoint.

The earlier `workspace-subject` descriptor described
the pre-main synthetic receiver and must not be emitted for stored sessions. Operations identify the supported host workflow, not an
arbitrary executable command or URL. `mount-rescan` retains the existing guarded
status/scan/publication workflow. Unknown kinds must remain unavailable. This is
host configuration transport, not renderer capability negotiation or an
authorization token.

## Verification and consumer work

The profile gate compares actual Chromium CSS colors, backgrounds, borders,
corners, clipping, accessibility labels and roles against emitted descriptors,
alongside existing geometry and text checks. Fixtures include combined button
flags, progress values/overflow, images, scaled controls, RTL, role typography,
and whitespace. The SVG witness uses the emitted foreground. Native tests cover
patch body/offer identity joins, movement/connection content, captures, invisible
controls, installed host metadata, and hosted-session admission.

Run the profile and Explorer checks from the Shrine root.

```sh
python3 extras/mounts/goo/scripts/test-sync-mash-profile.py
WISP=/path/to/locked/wisp python3 extras/mounts/goo/scripts/check-profile.py --mash-root ../mash
WISP=/path/to/locked/wisp python3 extras/x/check --mount explorer --mount patch-demo
node --test extras/mounts/explorer/tests/*.test.cjs
```

For Petafab, run the [Foil and gallery checks](README.md#verify-goobase).
Clients can use these descriptors for paint, patch bodies and configured host
operations. Each host still owns accessibility, IME, focus, gestures and session
lifetime. Reject unsupported descriptor versions before painting or dispatching.

Use `snapshot.recipePublication` to track the lifetime of a declaration.
Freeze the global `snapshot.publication` token when invoking an action.
Clients that only have the global token may guard a refresh after an unrelated
declaration changes. Workspace navigation uses `workspace-session`, and
receivers are registered under `/sys/content`.

When comparing render times, record the compiler cache state separately from
the namespace and process lifetime. P6 code and signature caches can survive
process restarts. Use the same Wisp build and fixture, finish startup before
timing requests and verify response content. For a cache-disabled run set
`PL_CODECACHE=0` and report first and repeated requests separately.

## Read-only portable Values

Writable records' synthetic Values responses retain `display:null` and the existing
browser HTML slot editor. They additionally expose `readOnlyDisplay`, containing
the ordinary version-1 display already prepared by `goo_reflection` from the same
namespace snapshot. Native clients may consume it for `/sys/slot/synthetic` with
an empty controls array. Its geometry, paint, font and semantics require the same
validation as any display. This field grants no edit/action authority. The native
Explorer opens declared ordinary views for edits; it does not parse or reproduce
the HTML slot editor. Read-only records continue to supply ordinary `display`.


## Live preparation inspection (optional)

The Explorer `/goo/render` request accepts `pipeline=1`. Omission keeps the normal response unchanged; unknown nonempty values are rejected. Prepared tree-page requests (`/goo/source`, `presentations=pane-v1`) also propagate this opt-in to their render variants. It never changes action evidence or enables controls.

Each ordinary prepared fragment may include `pipeline: {version: 1, origin: "live-preparation", note, stages}`. Stage records use the existing compiler inspector shape `{name, status, output, diagnostics}`. They are observations of the values used in this same snapshot/preparation, not a later replay. The stage order is parse, read, source, core, normalized, visible, semantic, metrics, layout, trace, prepared, display, bindings, html. Parse/read are `skipped` with null output because publication artifacts are not retained at this boundary (synthetic typed views bypass them). Source is evaluated typed Goo, not the original Grove file. Other successful stages use `ok` and an empty diagnostics array.

Source/core lack component IDs. Normalized/visible/semantic expose `attrs.id`; layout and display use `id`; metrics uses `sizes[id]`; adjacency trace uses `leftId`, `rightId`, and `parent`; bindings use `binding.nodeId`. Consumers must not infer pre-ID joins from text or ordinal. Prepared inspection provides measurement and wrapped-line records; final boxes, baselines, paint, fonts and accessibility semantics live in display. The display and bindings stage outputs are exactly the corresponding fragment fields. For synthetic Values, display corresponds to `readOnlyDisplay`; HTML is the Goo projection of that display, not the optional browser raw-value editor wrapper.

The enclosing response/fragment supplies profile, context and snapshot evidence. Pane native fragments and patch bodies have independent captures; structural host components retain their existing structured contracts. These diagnostics grant no invocation authority. Unknown pipeline versions can be retained as raw data without preventing admission of an otherwise supported ordinary response. No partial failure capture is added by this extension: a failed preparation follows the existing render error path.

### English text runs

Prepared display version 1 has additive text-run fields. `node.textRuns` is the
lossless source payload, encoded as an ordered array:

```json
[{"myth": {}, "lang": {"en": {"txt": "Hello"}}}]
```

`payload` remains its exact concatenated string projection. IR inspection and
normalized/semantic codecs use the same `textRuns` beside `text`; decoding rejects
conflicting projections, duplicate descriptor keys and unsupported languages.
Legacy string-only input is lifted into one English run with an empty descriptor.

Each static `line.runs` contains prepared fragments with `myth`, `lang: "en"`,
`text`, absolute CSS-pixel `box`, `textX`, and `baseline`. Concatenation equals the
line's `text`. Fragments share its text style/paint in the initial profile; their
origins are supplied by Reaver. `prepared.lines[].runLines` retains the wrapped
run sequences. Editable inputs expose source runs but no stale static lines.

The run's RunDescriptor is a Foil `myth` (path-keyed branded pails). The supported
slots and font registry are documented in `TYPES.md`. Metadata is decoded and
resolved on the server before layout. The client consumes prepared styling.

A display containing styled runs has **display version 2**. Unstyled displays
retain version 1 and identical output. Each styled fragment requires `resolved`:

- `version: 1` and `textStyle`: exact font ID/hash, family, weight, style, size,
  line height and tracking. Extra pinned faces are in `run-fonts/fonts.json`.
- `foreground`: resolved sRGB ink.
- Optional `highlight`: `fill`, `stroke`, inside-border `width`, and `radius`,
  applied to that fragment's supplied box. Wrapped links have one box per line.
- Optional `underline`: `color`, stroke `width`, and absolute CSS-pixel `y`.
- `semantics`: `role` (`text` or `link`) and optional structured `target`
  (`{kind:"path",path:...}` or `{kind:"weblink",href:...}`).

Clients validate supported versions, source/fragment metadata joins, typography,
font hashes, paint bounds, and link-target consistency before mounting. Link
semantics are descriptive and supply no action route. The egui implementation
paints the highlight and exposes its target on hover; click navigation is not
implemented. HTML uses non-navigating spans with the same resolved styling.
Display v2 editing remains plain text; styled input requires the v3 contract
below. Unicode shaping and arbitrary downloaded/namespace font resolution remain
unsupported.

## Rich-text editing (display v3)

A prepared input may supply `editing` with `version:1`, `encoding:"goo-text-v1"`,
`maxBytes:65536`, `styles:[{myth,resolved}]`, and `linkStyle`. Its `textRuns` is the
initial structured value, `semantics.value` is its plain projection, and
`semantics.multiline` is true. `lines` remains empty: editing, selection, caret,
scrolling and IME use the platform editor. The supplied input box is fixed by
Reaver. Styling options contain resolved pinned font/paint recipes; consumers
must not invent font choices or a parallel palette. Match a run's metadata to
an option after removing `/sys/link` and canonicalizing modifier order (an empty
modifier list is equivalent to no modifier slot). Use `linkStyle`'s foreground
and highlight for linked editing text; its placeholder target is descriptive
and grants no action authority.

Display v3 is required even for an empty rich value. Older native clients must
reject it rather than flatten it into a plain input. Browser output explicitly
diagnoses the unavailable editor; it does not expose a plain input pretending to
edit structured runs. Ordinary plain inputs and v1/v2 displays are unchanged.

The action input is a serialized Goo run array in the existing `input:<slot>`
form field. The declaration must use a typed action argument decoder; the mount's
`goo_edit/decode` accepts that JSON string or an existing `goo/text/pail`, checks
its shape, metadata, pinned fonts and ASCII repertoire, and returns a typed pail.
It never resolves code or dispatches from metadata. JSON strings are not
automatically promoted by `.poke`: use a declared typed action. Freeze the wire
string alongside the usual receiver, declaration, versions and invocation ID.
A retry must reuse the exact original body. Preserve edits made after activation.

Rich/plain encoding changes and removed formatting support are incompatible
re-preparations: retain dirty owners and stage the change behind the existing
loss-of-work guard. Compatible refresh/resize must retain run metadata, caret,
composition, selection, typing style, undo history and pending invocations.
Current scope includes ASCII and the unpointed Hebrew run-font extension, bundled fonts, inline modifiers and links;
clipboard interchange is plain text. No browser/HTML rich editor or UIKit rich
editor is included.

### Unpointed Hebrew run font

The optional `hebrew` run face covers ASCII and U+05D0–U+05EA. Its identity
and font hash are in `run-fonts/hebrew.json`. Plain source runs containing
Hebrew acquire the resolved `/sys/font/hebrew` fallback during preparation;
an incompatible explicit face is diagnosed. Logical UTF-8 text and run offsets
are preserved. Reaver measures a Hebrew scalar once and breaks lines only at
scalar boundaries, including for widths smaller than one glyph. Consumers
must validate the font identity before painting. The native folio uses one
logical run per mixed-direction paragraph and applies Unicode bidi ordering
after line breaking. This does not introduce support for niqqud, cantillation,
general complex-script shaping or arbitrary rich-text bidi across styled runs.

### Word-selection overlays

A static text node can declare a versioned passage by attaching a
`/sys/selection` path pail to its source run(s). In this edition the whole node
names one document; its payload is canonical LF-normalized logical text with
no tabs. Its ordinary prepared fragments supply hit geometry. Highlights track
half-open UTF-8 byte offsets in that payload, never screen coordinates, a
word number, or the first substring matching the quote. A selection retains the
receiver identity, incarnation, publication, source path and source text; it may
be projected again at another width, but never rebound to changed content.

A source may supply a separate local composer slot in a
`/sys/selection_composer` path pail. All source runs must agree on the
document and composer. When omitted, the document path is the composer slot.
The capture always retains the original document identity.

The range overlay can surface an independently declared, presented local
`become` button whose destination slot matches the composer slot. In the new
recipe, only an exact document/receiver match and a presented plain input whose
slot matches the annotated node's slot can receive the capture. The input wire
value is the JSON tuple `[documentPath,startByte,endByte,exactQuote]`. A save
is an ordinary, separately bound Goo invocation. A descriptor alone grants no
navigation or write capability. The Torah action validates the tuple against
the actual manuscript before storing it.

In the egui workspace, a prepared namespace link can request read-only
navigation with a `/sys/navigate` path matching the same run's `/sys/link`
path. Following it uses the workspace's declared address input and normal
editor transition guards. A descriptive link by itself remains hoverable.

Saved details are ordinary text runs carrying a `/sys/evidence` text pail with
the same tuple. A renderer can underline a saved span and list its details only
when the document, both offsets, and exact logical slice match. A historical
quote alone is never sufficient to move an annotation to a new occurrence.


A selectable source may additionally carry `/sys/selection_preview`, a path to
an ordinary published view. The receiver must contain a `goo_selection/provider`
pail at that same path. Its pure `project` function receives the validated range
wire and receiver myth and returns an ephemeral myth for that view. This is a
read-only projection, never a notebook mutation. Application calculations and
popup content belong in that provider and Goo view.

POST `/goo/render` with `selection`, `sourceNode`, source `view`, `target`,
`life`, `expected`, `displayed`, `publication`, `sourceWidth`, preview render context and
`wire=protobuf-v2` requests the projection. Reaver rereads the source, verifies
its identity and the exact whole-word range, resolves the source-declared
provider, and prepares its declared view. The result uses the ordinary typed
protobuf presentation contract. Only local `become` controls are supported in
this preview edition. Inputs and domain invocations are rejected.

Clients own placement, highlighting and request lifetimes. A preview completion
is usable only for its originating owner, exact range, source text, recipe and
snapshot. Compatible reflow can retain it. Suspended/stale owners cannot enable
its controls. Changing selection drops the old completion, including errors.
The provider metadata grants no write authority.
