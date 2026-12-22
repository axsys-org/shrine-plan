# Goo implementation

Backend, IR, and runtime implementation notes for Goo. For constructors,
source syntax, and author-visible behavior, see the [Goo reference](GOO.md).

## Declaration boundary

Grove parses distinct `@view` and `@pane` tags. The shared `goo/view` IR retains
an `is_pane` discriminator through publication. Both currently share the published
presentation slot and catalog storage; this is not permission to interchange them.
Compiler view selection and runtime slot matching exclude panes. Workspace
endpoints require the pane discriminator. Explorer previews carry declaration-kind
metadata, and browser view selection also excludes panes.

Lowering checks every node against its own declaration kind before expansion.
Views reject keyed/session constructors and selection capture operands
nested in argument expressions. A pane presenting a view does not grant pane
capabilities to that view. Object-local actions, creation, and `become` remain
valid in views.

## Declared pane composition

`goo/view.ports` records required selection ports. A `#port` directive is legal
only on panes. `lower_view` gives every pane an owner keyed by its declaration
path. `pane(declaration, key=..., ports=...)` resolves a pane by declaration path,
checks the current-receiver role and complete port bindings, and expands its
body. Cycles, inline bodies, and duplicate instances without distinct keys are
rejected. Port-bearing declarations publish reusable definitions but are excluded
from standalone previews and workspace entry points.

Composition resolves local selections and port aliases before ordinary lowering.
Selection identifiers include the instance ancestry; child ancestry uses a
length-prefixed path so instance boundaries are unambiguous. `list`, `follow`,
and `.capture` operands receive the resolved identifier. A child's environment
contains only its declared ports and local selections. The existing session,
source binding, and action validation consume the resulting ordinary pane tree.
Source-node routes continue to identify action controls within the expanded tree.

## Pipeline and IR

The pipeline is Grove parsing and reference resolution → typed Goo view IR →
runtime binding to native source IR → normalization → visibility → adjacency →
measurement/layout → prepared HTML. Pane ownership and local interactions use
the shared session/controller around native fragments.

`show` resolves a field's declared type, including inherited and optional role
fields, and replaces itself with a registered native constructor. The default
registry maps text to `text`, path to `link`, time to `time`, and duration to
`duration`. Text literals lower to `text`; absolute path literals lower to `link`.
Renderers are registered by canonical type identity, not by the final segment
of a type name.

`present` resolves the unique declared view for the receiver role and view slot,
substitutes its receiver binding, and attaches the expanded children in the IR.
Missing views, competing matches, and cycles produce diagnostics. Nested receiver
evaluation is not implemented by the bridge even where the frontend can describe
the expression's type. The explorer's synthetic reflection view is a separate
runtime facility, not a compile-time `present` fallback.

## Native adaptation and rendering

The Grove bridge maps bound values and constructors into native source IR.
It wraps multiple top-level native nodes in a column. `group` leaves arrangement
to semantic normalization; explicit flow constructors retain their direction.
Visibility prunes optional content before adjacency and layout.

The native default visibility budget is required-only for `/sys/slots/scar` and
`/sys/slots/label`, compact for `/sys/slots/summary`, and full otherwise. The bridge
adapts the corresponding singular scar/label/summary view paths to those contexts.
Presentation-slot aliases are listed in the language reference because they
affect authored layouts; they do not rename data slots.

The native measurement path is ASCII-oriented. An accepted type or expression
does not guarantee that its text can be measured. `icon` and `divider` are
recognized by the Grove frontend but lack native bridge implementations.

Native configuration is decoded separately from control binding. The latter
expects an interactive `action` or bound `input` to have its ordinary first
argument, so a leading native config record is not supported for those controls.
The Grove bridge does not apply `[slot]` and `[optional]` config attributes;
standalone reading does. Unknown keys are rejected by the standalone reader but
are not consistently diagnosed through the Grove path.

## Invocation and creation

Declared actions transform the current object through the Grove action adapter.
`.poke` merges supplied slots and validates the result against the view's role
contract. Inputs supply text; providers and captures are resolved through the
runtime rather than a general expression evaluator.

Domain invocations validate publication/receiver freshness and authority.
Retries with the same invocation identity and payload reuse their receipt.
A new invocation targeting an occupied creation destination fails.

Creation validates the destination and role contract, then performs an atomic
create-only mutation. It produces a normal record with supplied slots and its
role contract, not a Grove installation. The presenting object remains the
invocation anchor. Creation input rendering uses literal `.input(...)` defaults
rather than reading the presenting object's slots.

Capture validates source membership and subject lifetime evidence on the server.
Multiple captures from one owner share its snapshot; there is no atomic
cross-owner capture facility. Ordinary data edits preserve member identity;
removal/recreation changes its lifetime.

## Workspace integration

The shared pane session maintains ownership, accepted selections, encounters,
and departure guards around native presentations. State is private to the page,
not stored in a UI namespace. Source reads are bounded to 64 direct physical
child keys of an existing namespace record.

Workspace navigation uses the current endpoint and its `path` query parameter.
Host operation keys resolve through configured bindings; the current operation
adapter implements mount rescan/publication. Its controller requests a scan,
waits for that exact scan's publication, detects supersession, and exposes
diagnostics. Successful publication reloads the page; failure retains it.
This does not replace or reset an installed Grove instance.

## Standalone reader and wire codecs

The standalone literal reader and Grove-embedded Goo share native layout
machinery but have different source languages. Their supported syntax is listed
in the language reference.

Native JSON IR codecs are a separate programmatic interface, not another Goo
source spelling. The source numeric reader accepts Haskell-style numeric
spellings, including hexadecimal, octal, and leading zeros; JSON wire numbers
use the separate strict JSON grammar.

## Publication, diagnostics, and inspection

The frontend retains source spans on views/nodes. Unknown fields, missing or
competing type renderers, missing/competing presentations, cycles, and malformed
local controls produce diagnostics. Published views retain compiled artifacts or
located diagnostics. Some failures only appear during binding or rendering;
compiling a view does not imply that every native payload will render.

The explorer's catalog and matches use cached/indexed overlays. The object page
shows matching declared views and the synthetic reflection view. Debugger
inspection can expose published role contracts, view IR, and declaration provenance.

## Source map

| Responsibility | Source |
| --- | --- |
| Embedded parser and Goo IR | [goo/model.foil](../foil/stdlib/runtime/goo/model.foil) |
| Type resolution, constructor validation, lowering | [grove/views.foil](../foil/stdlib/runtime/grove/views.foil) |
| Invocation, creation, providers, source evidence | [goo/runtime.foil](../foil/stdlib/runtime/goo/runtime.foil) |
| Runtime values and native constructor mapping | [goo_bridge.foil](../../extras/mounts/explorer/goo_bridge.foil) |
| Pane serialization and initial HTML | [goo_panes.foil](../../extras/mounts/explorer/goo_panes.foil) |
| Local identity, selection, encounters, captures | [goo-session.js](../../extras/mounts/explorer/goo-session.js) |
| Browser gestures and actions | [goo-panes.js](../../extras/mounts/explorer/goo-panes.js), [goo-actions.js](../../extras/mounts/explorer/goo-actions.js) |
| Workspace host integration | [goo_workspace.foil](../../extras/mounts/explorer/goo_workspace.foil) |
| Standalone literal syntax | [read.foil](../../extras/mounts/goo-core/read.foil) |
| Native config and JSON codecs | [codecs.foil](../../extras/mounts/goo-core/codecs.foil) |
| Native adjacency and layout | [rules.foil](../../extras/mounts/goo-core/rules.foil), [layout.foil](../../extras/mounts/goo-core/layout.foil) |
| Native HTML primitives | [html.foil](../../extras/mounts/goo-core/html.foil) |

For lifecycle design details see [Panes](../../extras/mounts/explorer/PANES.md).

## Topoi

`list`, `diagram_tree`, and `list_tree` lower to a retained `topos` description
with a `renderer` field. Session identity is `(owner, topos, key)`, independent
of the renderer. `goo-topoi.js` owns the member wrappers and translates gestures;
`goo-panes.js` supplies slot-selected member HTML and object-local actions.
`goo-tree` and `goo-tidy-tree` come from the Mash revision pinned in Extras, via
the explorer's generated component bundle. No debugger mount is required.

`selection(..., topology = "tree")` requests `/goo/source?topology=tree`.
`goo_runtime/tree_paths` walks the physical child index with a 65-node cutoff,
without flattening the subtree. Responses include a root and parent references,
source/member lifetime evidence, and whether the complete source fits the bound.
Capture admission checks the declared topology and current finite membership.
The tree components receive the same keyed memberships: WA gets one nested DOM
hierarchy; the diagram gets direct nodes with parent references. Neither component
owns the accepted selection or action admission.

Topos sources carry a selection-owned `axis` (`x`, `y`, or `z`, default `z`).
`/goo/source` applies namespace care before walking its tree, so physical,
historical, and overlay paths share membership semantics. The walk preserves
parent paths and stops at 65 nodes to detect the 64-node bound. It does not
flatten and rebuild the tree. Member records are read from that projection.
Axis participates in browser membership identity and server capture admission.
Status separates the displayed `subject` from the writable `target`; read-only
virtual subjects can therefore be followed without inventing write authority.
