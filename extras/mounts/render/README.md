# Shared material projection

One Foil actor at `/materials/steel` owns an editable finish. A binary STL,
Goo's material button, its read-only selectable input and a procedural sphere
share the same steel map and resolved parameters. The native proof renders
offscreen, reads back each changed tile and saves the four tiles in a 2×2 grid.
It requires no display server.

The Linux build also includes **FORMA**, a liquid-glass studio. Its
[Foil graph](glass.foil) renders a chocolate rabbit into two independent
views and composites a draggable, refractive material editor over the main
view. The [studio pin](studio.foil) includes the Slang effects.

## One Grove scene, two native windows and Shrine UI

On Linux, use the same binary rabbit STL and packed steel map as the
material proof below. From the repository root, choose a launch mode.

```sh
extras/mounts/render/check --play "$RABBIT_STL"
extras/mounts/render/check --ui "$RABBIT_STL"
extras/mounts/render/check --scene "$RABBIT_STL"
extras/mounts/render/check --test-ui "$RABBIT_STL"
```

`--play` opens two SDL windows on a single device and takes Eden expressions
on stdin. Each window has a native Goo inspector. Scrub any rail or select
Gloss, Satin or Matte. Tab moves between fields. Arrow keys change one
step, Home and End jump to the limits.
Drag the mesh to orbit, scroll to zoom and press R to reset the focused
camera. Try these in the launching terminal.

```foil
(shared/discover eden)
(bunny/inspect eden)
(bunny/surface eden)
(material/effects eden bunny/name)
(bunny/parameters eden)
(bunny/values eden)
(shared/edit eden (bunny/read eden) "azimuth" 3142)
(bunny/patch eden (bunny/read eden) [(* "roughness" 125) (* "exposure" 3000)])
(bunny/coat eden 875)
(bunny/preset eden (bunny/read eden) '/finish/roughness "Gloss")
(bunny/preset eden (bunny/read eden) '/finish/roughness "")
```

Eden and both inspectors select presets by their reflected finish slot.
The woven overlay resolves the choice before Grove admission. An empty
name restores the declared default. Grove stores the resolved value, so
a preset and the same slider edit share one receipt and one GPU update.

`--ui` also prints a private loopback URL. Open it in a browser while
the terminal is running. The [Shrine UI inspector](../../shrine-ui/apps/bunny.foil)
mounts the same scene as a third principal. Both inspectors expose the
entire [finish](glass.foil) in thousandths. Roughness and metallic range
from 0 to 1, azimuth from 0 to 6.283 radians, and exposure from 0 to 4.
Each tab shows the latest author and revision. `bunny/read` keeps the
roughness projection for compatibility. Use `bunny/values` for the full
named state and `bunny/parameters` for Grove slots and physical offsets.

### Generate another pair of inspectors

[parameters.foil](parameters.foil) connects an existing Grove interface to
the shader. The example separates application choices from reusable steps.

1. Publish a descending, serial collection and a stencil with a required
   `expected` revision. Each remaining required argument names a public
   result slot. Supply matching [property names and defaults](glass.foil).
   Pass the registered resource path, a versioned consumer template,
   a local principal and the namespace to `parameters/attach`. It reads
   the template's single `@mount` and the export's read and invoke roles.
   Keep the returned view inside the actor. Use `parameters/read` with
   `parameters/discover` to select a binding from the mounted interface.
2. For each natural number supply a receiver field named `<member>Max`.
   The default editor is an integer slider. A Foil function like
   [bunny/style](bunny.foil) can set a power-of-ten scale, a label and
   presets. The scale controls display units independently of slider travel.
   Grove booleans automatically get Off and On buttons.
3. Use `parameters/discover_with` for a finite set of other typed values.
   Its extra function takes a canonical slot path and returns a row of
   `parameters/option` values, or an empty row for automatic discovery.
   For example, a text slot can offer
   `[(parameters/option "Low" (pails/t "lo")) (parameters/option "High" (pails/t "hi"))]`.
   The actor checks each brand and rejects duplicate values. Both inspectors
   submit an index. The actor supplies the corresponding typed Grove value.
   The order of these choices defines the shader's integer codes.
4. Run [scene-record](../geometry/device/record.cpp) at build time on
   the linked root and its named pointer. The offline compiler and live
   compiler use [the same Slang reflection](../goo/host/slang-layout.hpp).
   At startup `parameters/bind` joins fields by name. Slang determines
   stride and byte offsets. The binding rejects ambiguous names, missing
   or extra members, misalignment, overlapping words and pointer edits.
5. Feed the binding to [instrument/design](instrument.foil) and
   `parameters/controls` for native Goo and Shrine UI. A sparse
   `parameters/patch` goes through `parameters/invoke` with the same
   view and revision used to read `parameters/page`.
   `parameters/pack` maps the committed values to physical words. An edit
   never accepts a byte address from a client.

This inspector supports aligned Slang `uint` words for codes and raw
integers and `float` words for decimal quantities with up to 1,000,000
steps. General Slang layout reflection is broader. An open-ended domain
such as free text or an asset reference needs an explicit editing and GPU
representation. [The second schema](tests.foil) exercises a boolean,
floating-point gain, text choices, reversed order and a padding hole.

### Revision and upload behavior

The two native windows, Shrine UI and Eden each have a read mount and
an editor grant. The scene actor reconstructs a patch through its caller's
mount. Revoking read access also blocks patches. Revoking only the editor
grant leaves inspection available and stops even retries of past edits.
The demo tests these rules at publication. Its shared GPU allocation
requires both native readers to stay authorized while running.

Camera, focus and pointer capture belong to each window.
A drag advances its own expected revision
only on successful edits. If another editor commits, the remainder of that
native drag is ignored until release. A browser sends one edit at a time
and coalesces pending samples per field. The native host opens a loopback socket with a fresh
random URL. [Shrine's HTTP foot](../../../src/foil/stdlib/runtime/http_foot.foil)
serves the packaged files, handles requests and fans out server-sent events
inside the same Enki runtime. The [Foil mount](../shrine-ui/live.foil)
keeps the latest rendered tree for reconnects and forwards versioned edits
to the scene actor. The actor answers each connection directly after Grove
admission. Anyone with the local URL can use the control for this session.
The browser has no access to the grants or Eden prompt.

[Scene](scene.grove) declares the portable interface. [Chocolate](chocolate.grove)
binds its stencil to a provider that checks all four values. Each revision
stores a complete finish. Retries use the original base to reconstruct the
same invocation even if another field has since changed.
The immutable mesh and texture names resolve against the supplied local
assets. Each [viewport](viewport.grove) follows the newest revision.
The provider checks the previous revision against the
next Grove serial. Exact retries reuse the operation receipt. The scene
and history live for the process lifetime. Closing one window leaves the
other camera and the scene intact.

Both `--scene` and `--test-ui` [exercise revocation and receipt isolation](tests.foil)
against the installed Grove export during publication. They launch the
original scene with an empty history. `--scene` compares GPU readbacks
from the same camera roots and pipeline, exercises retry, stale and invalid
edits, forces collection, and verifies pixel-exact restoration. The initial
finish is 16 bytes. The driver compares physical words against the last
submitted snapshot. One changed word costs four bytes across both views.
Adjacent changes merge into one copy. Disjoint changes skip unchanged
words. Repeating a value needs no copy. Multiple revisions may coalesce
before a draw. The scene and overlay declare their dependencies through
`passes/bind`. Eden exposes those edges through `material/effects`.
Petafab draws both into the same color attachment. The native controls
reuse Goo's tracks, slider geometry, keyboard rules and a Foil paint
definition. Slug glyphs and quads are uploaded once. The GPU reads that
corresponding material word to position each thumb, select decimal glyphs, shade
the panel and highlight the preset. The counter covers material copies
only. Both windows still draw and present, and camera motion updates the
moving view's root. The check exercises native drags, presets, keyboard
edits and a conflicting Eden write.

`--test-ui` needs Node and Playwright with Chromium. Set
`PLAYWRIGHT_PACKAGE` and `CHROMIUM` for nonstandard installations.
It checks both edit directions, concurrent writes, retries, stale writes,
input validation, keyboard and pointer scrubbing, reconnect and material
copy counts. Set `SHRINE_UI_SOAK=1` to keep a second tab on one event
stream through another 540 form submissions and an Eden edit. This
exercises the HTTP foot's backlog limit. Node runs the test harness only.

The actor exporter accepts `FOIL_GROVE=1` to compile the mount's declared
Grove roots in order and pass the system publication and records to its
Foil factory. `FOIL_ASSETS=shrine-ui` supplies a third argument, the
declared mount assets as filename and byte-bar pairs. This runs locally
with the embedded Eden evaluator.

## Select an implementation

Declare the alternatives with `provision/need`. The order assigns
one-based indices. Keep names at the editing boundary and let the consumer
decide what each choice does. For example, in a Foil function returning
`maybe[myth]` with a `label` argument of type `str`,

```foil
= paint (provision/need '/paint ["Linear" "Radial" "Conic" "Aurora"] ./true)
  base (myth/sing paint.slot (pails/n 2))
< id=_ (woven_slots/index paint label)
| woven_slots/resolve [paint] base (myth/sing paint.slot (pails/n id))
```

Here `"Aurora"` selects 4 and `""` clears the override, revealing Radial.
An unknown or ambiguous name fails. An omitted base selects the first
choice. Reserve each slot's `/default` child for its inherited value.

[The shared weft](../../../src/foil/stdlib/runtime/woven_slots.foil)
reads overrides first and observes defaults only where needed.
[Goobase](../goo/materials.foil) lends it immutable values for a local
projection. [Orbit](implementation.foil) installs the same weft in a
namespace with talk and hear arms for a long-lived, revision-checked
service. Neither route grants a capability. The owner still validates
provider availability, Grove edits or resource migration before publishing.

Pick an existing implementation this way. Use the following path when
changing the code of an implementation.

## Live shader replacement

[Live bindings](live.foil) use the same Shrine actor and Eden session as
the application. Declare an address, stage, entry point, root type, original
Slang source, package filename and optional paired fragment in Foil. For
example, a graphics binding uses the vertex package as its key.

```foil
+ points
  ^ live/definition
  | live/definition "/sim/spiral/draw" (live/raster 1 ./false ./false) "vertexMain" "Root"
    particles/shader "program.vertex" "fragmentMain" live/storage
```

Use one row of definitions for both `live/route` and the actor module's
`shader_index` (`live/index bindings`). The [exporter](../goo/host/export.rvr)
specializes that declaration into numeric pipeline records in `live-bindings.h`
at publication, including for builds without the Eden compiler.
Use unique addresses and basenames. See [finishes.foil](finishes.foil) for
a second module with its own resources. Only mounted pipelines appear in
`shared/discover`. A recipe specifies compute, vertex, mesh or a fragment
with a fixed vertex stage, target count, optional depth, premultiplied
blending and group width. The surface supplies its actual color format.
The driver creates pipelines, submits commands and tracks last GPU uses.
Depth uses D32 and color attachments share one format.

| Host | Definition | Address |
| --- | --- | --- |
| [Gallery](../goo/README.md#edit-aurora-live) | `live/ink` | `/shaders/aurora` |
| Particle update | `live/spiral` | `/sim/spiral/compute` |
| Particle draw | `live/points` or `live/mesh` | `/sim/spiral/draw` or `/sim/spiral/mesh` |
| Particle overlay | `live/composite` | `/interface/composite` |
| Material viewer | `finishes/steel` | `/materials/steel/surface` |
| Glass studio cameras | `finishes/capture` | `/scene/world/capture` |
| Glass studio effects | `finishes/glass` | `/effects/glass` |

Build the native Linux example and start its two cameras from the checkout root.

```sh
GOO_EDEN=1 extras/mounts/geometry/device/check .check/geometry-device
cd .check/geometry-device
SHRINE_SHADER_CYCLES=32 ./scene-check --reload
./scene-check --reload-mesh
./scene-live --eden --compose
```

The reload check reads GPU positions and update counters, checks stale
edits and incompatible layouts, and verifies retirement. The optional cycle
count repeats stop and reset pairs between two full collections and compares
the bytes Eden attributes exclusively to the shader actor.

Enter these expressions in that terminal. Setting angular speed to zero
leaves the vertical wave, tick counter and both cameras running.

```foil
(shared/discover eden)
(live/motion eden "0.0")
(shared/read eden "/sim/spiral/compute")
(live/motion eden "noSuchValue")
(live/reset eden live/spiral)
```

Try these edits in the corresponding terminal. Launch `scene-live` with
`--mesh` to use `live/mesh` in place of `live/points`. A paired edit builds
both stages from the same source and replaces the pipeline as a unit.

```foil
(live/define eden live/points "LIVE_SCALE" "0.55")
(live/define eden live/composite "LIVE_TINT" "0.2")
(live/reset eden live/points)
(live/reset eden live/composite)
```

In `render-live`, try `(live/define eden finishes/steel "LIVE_TINT" "0.1")`.
In `glass-studio`, try the following.

```foil
(live/define eden finishes/glass "LIVE_BLOOM" "8.0")
(live/define eden finishes/capture "LIVE_SCALE" "0.5")
(live/reset eden finishes/capture)
(live/reset eden finishes/glass)
```

Changing the effects pipeline invalidates just its passes. Replacing capture
reruns both camera passes and their consumers. Neither operation uploads the
model. The [graph tests](tests.foil) exercise overlapping invalidations.

### Change a live storage layout

From a [scene-live Eden session](../geometry/README.md), wait for the
compute and draw bindings to report ready. Run the first two expressions,
wait for installation, then inspect the actual Slang layout and restore it.

```foil
(live/inspect eden live/spiral)
(live/overlay eden (shared/read eden live/spiral.name) "temperature")
(live/inspect eden live/spiral).active.layout.fields
(live/inspect eden live/mesh).active.layout.stride
(live/overlay eden (shared/read eden live/spiral.name) "base")
```

Use `live/points` in place of `live/mesh` without `--mesh`. A 202 response
means accepted. Poll `shared/read` for completion. `live/inspect` exposes
the requested revision, installed revision, pipeline, resource address,
layer names, thread dimensions, root members and pointed storage fields.
Field offsets, strides, sizes and alignments are in bytes.

[Particle declarations](../geometry/particles.foil) generate both the Slang
record and its migration policy. [records/migrate](../geometry/scene.foil)
copies matching fields by name and type, drops removed fields and requires
a Slang initializer for additions. Here the new float at offset 16 uses
`float(i % 101u) * 0.01` and drives a color ramp. Removing a field discards
its values. Re-adding it runs the initializer again.

Slang determines physical layout. The [build helper](../geometry/device/record.cpp)
reflects the first storage pointer in the compute root and publishes its
element stride. The [live compiler](../goo/host/live-shader.cpp) checks
the named field types against Slang and compares the reflected byte layout
across Vulkan variants, compute, draw and both sides of the transfer.
Foil accepts nonempty Slang type spellings. Each type must compile in
the generated structures, support field assignment and have a concrete
reflectable layout on the target. Declared type changes require an explicit
conversion policy and currently fail migration.

The writer owns the transition for one bank and its active draw binding. A layer supplies complete source for
both, replacing temporary source edits. The worker reflects both programs
and the generated transfer kernel before installation. The device queues
one migration, switches generations at the same tick and retires the old
allocation on its timeline. Cameras retain their own state. An ordinary
source edit must preserve the active interface. Use the base overlay to
undo a structural edit. New binding models, unsupported pipeline stages
and resource classes still need backend support.

To verify both raster paths, run in the Eden-enabled device build directory.
Each check freezes one tick, saves raw buffer and camera readbacks, verifies
the entire old prefix of each record, rejects the previous generation,
checks exact buffer and pixel restoration, then runs 32 ticks per layout.
It also compares the appended bytes after simulation and a fresh producer
against the migration result. This last check assumes deterministic,
time-independent initializers. Use a separate directory for each set of
captures if you want to keep both, since the filenames are the same.

```sh
for mode in overlay overlay-mesh; do
  ./scene-check "--$mode" \
    '(live/overlay eden (shared/read eden live/spiral.name) "temperature").status' \
    '(live/overlay eden (shared/read eden live/spiral.name) "base").status' \
    '(live/inspect eden live/spiral).active.layout.fields' || exit 1
done
```

### Nested structs, arrays and typed links

On the native simulation, wait for each layer to install before issuing
the next edit. Both cameras share one bank.

```foil
(live/overlay eden (shared/read eden live/spiral.name) "linked")
(live/inspect eden live/spiral).active.layout.fields.at(4).children
(live/overlay eden (shared/read eden live/spiral.name) "shifted")
(live/inspect eden live/spiral).active.layout.fields.at(5).children.at(0).children.at(0).children
(live/overlay eden (shared/read eden live/spiral.name) "base")
```

The [particle fixture](../geometry/particles.foil) gives every record a
`Trail` containing three `Knot` samples and a tag. Each knot has a float2
tint and a uint key. `link` points into the next record, wrapping the last
record back to the first. Compute reads the key through that pointer.
Both draw paths fetch the tint through it. The shifted variant moves the
link from byte 56 to 16 and the trail from 16 to 24. It adds a separate
`float[3]` for brightness. The stride changes from 72 to 80 bytes.

Declare shared Slang types once in the resource's `types` string and reuse
it when emitting its programs. [records/header](../geometry/scene.foil)
accepts Slang spellings such as `Knot[3]` and `Ptr<Knot>`. Ordinary fields
preserve their values by name and type. Use `records/relocate` for fields
that must be constructed against the new allocation.

```foil
(records/relocate "link" "Ptr<Knot>"
  "&r.dst[(i+1u)%r.count].trail.samples[i%3u]")
```

A relocation expression runs on every migration, including when both
layouts declare the same field. It can read source values and form
destination addresses. Never read another invocation's destination during
transfer. Initialize links separately on fresh producer startup.

The bridge rejects implicit copies of fields that contain pointers,
including pointers nested inside arrays or structs. A containing field
needs an explicit expression that rebuilds its links. Expressions are
trusted Slang. The bridge cannot prove that a custom expression returns
a live address. Use an owned field for separately allocated storage.

Eden exposes `children` and `count` on each reflected field. Offsets are
relative to the parent. A fixed array has one `[]` child with the element
stride. A pointer has a `*` child describing its pointee. Inspection
walks type metadata without reading device addresses. The enclosing bank
uses the stride of the root pointer's element, including any trailing
padding.

Run `extras/mounts/geometry/device/check-links .check/geometry-eden` on
Linux with GNU od and awk. The harness collects retired banks before
drawing. It checks positions and images across a round trip, and the
independent readback test checks array keys, pointer spacing, wraparound,
GPU dereferences and fresh producer startup for both draw paths.

### Recursive GPU graphs

Try these edits one at a time after the previous layer installs.

```foil
(live/overlay eden (shared/read eden live/spiral.name) "graph")
(live/inspect eden live/spiral).owners
(live/inspect eden live/spiral).active.layout.fields
(live/overlay eden (shared/read eden live/spiral.name) "repacked")
(live/overlay eden (shared/read eden live/spiral.name) "base")
```

[The particle example](../geometry/particles.foil) makes one cycle across
two independent arrays. `front[i]` links to `back[i]`, which links to
`front[(i+1) % count]`. Each node has a key, a mutable visit counter and
a typed pointer to another node. Eden ends a recursive branch at a named
pointee with no further children.

```foil
(records/owned "front" "Node" '/sim/spiral/front
  "makeNode(i+1u, &r.owned_back[i])" "carry")
```

* Each owned field names a unique Shrine path within the root. Slang
  supplies the pointer offset and pointee stride. `records/owned` is a
  dense array with one element per root. The transfer packet grows on
  demand after the frame slot completes.
* Foil matches the old allocation by path. The initializer constructs a
  destination element using the new bases. If the path existed, the
  named Slang function gets the old element and that initialized value.
  Preserve payload and rebuild every edge. On a fresh clock, the first
  dispatch gets the owning pointers prefilled and initializes the nodes.
* Shrine's actor holds the active layer and immutable layout report.
  Its messages and Eden snapshots contain no device addresses. GPU
  ownership follows the root generation. The whole set retires after
  the last reader and migration complete on the queue timeline. Internal
  edges borrow within a generation, so cycles never keep storage alive.

Use `extras/mounts/geometry/device/check-graph .check/geometry-eden` on
Linux to verify both draw paths. The test holds an old draw across
collection, checks its pixels and compares each pointer with its target
allocation after relocation. Arbitrary user-written Slang still needs
valid indices and explicit relocation.

### Independent graph nodes

Use `records/network` for a variable number of immutable allocations. One
field holds a shared `Ptr<Branch>`. Include `records/branch` in the Slang
source and migration prelude. Each branch owns a variable-length row of
32-bit words and a variable-length row of typed pointers. Check `size`
and `degree` before indexing them. The first Foil node is the root.

```foil
= a (arena/ref '/model/a 1)
  b (arena/ref '/model/b 1)
  nodes [(arena/node a [10] [b b]) (arena/node b [20 30] [a])]
| records/network "tree" nodes
```

[arena/bind](../geometry/scene.foil) uses Shrine's path index and a
visited set to trace reachable nodes. A duplicate path or a reachable
edge with a missing or obsolete generation rejects publication. To
delete a node, remove its last reachable incoming edge. Detached cycles
drop out together. Increment the generation when reusing a path for a
different object. External edits must also match the actor slot and
requested revision.

[arena/plan](../geometry/scene.foil) compares payloads and ordered target
identities, then walks reverse edges from changed nodes. It rebuilds
exactly those immutable allocations whose data or pointers must change.
Unchanged allocations move to the new generation with the same addresses.
The queue timeline covers existing readers of both sets. The old root
and detached heaps retire together, even if an old Eden inspection is
still held.

From a running Eden session, wait for each installation before editing
the next revision.

```foil
(live/overlay eden (shared/read eden live/spiral.name) "canopy")
(live/inspect eden live/spiral).nodes.at(0).len
(live/network eden (shared/read eden live/spiral.name) (particles/grove ./true))
(live/inspect eden live/spiral).nodes.at(0).len
(live/overlay eden (shared/read eden live/spiral.name) "base")
```

`live/network` replaces the graph at an existing root path. `shared/submit`
carries a typed PLAN value through the existing mailbox. No write to
the read-only bundle is required. The compute actor validates the graph,
snapshots the next state and adopts it only after successful handoff.
Inspect the compute binding for the active topology. The compute and draw
pipelines stay installed during graph replacement. This operation builds a
transfer kernel and copies the root records. For an individual field
use [live/write](#editing-a-shared-field). A single published graph
can contain many entry points via a synthetic root. Sharing is scoped
to that graph. Treat the branches as read-only in Slang.

Run `extras/mounts/geometry/device/check-network .check/geometry-eden`
on Linux with GNU od and gawk with arbitrary-precision arithmetic. Both
draw paths check a shared child, self-references, an unreachable cycle,
path reuse and exact device addresses across edits. Independent nodes
share device pages through NoGraphicsAPI's HeapAllocator. Pages start at
64 KiB, with 16-byte alignment. A retired range becomes reusable after
its last queue submission completes. Collection releases empty pages.
Dense banks still use dedicated allocations. Enki collects PLAN values
and never scans GPU memory.

### Mixed node types

Use `arena/typed` with the name of a Slang struct reachable from the
root pointer. The graph holds `arena/entry` values. The
`arena/node` constructor still builds the variable-length Branch format.
Each typed entry supplies named leaves and named links, in any order.
For example, a `Dye` and a `Coat` can share a graph.

```slang
struct Dye { uint code; };
struct Coat { uint64_t id; double time; Ptr<Dye> tint; };
```

```foil
= a (arena/ref '/model/coat 1)
  b (arena/ref '/model/dye 1)
  dye (arena/typed b "Dye" [(arena/value "code" 7)] row[arena/link]/empty)
  coat (arena/typed a "Coat"
          [(arena/value "time" 4607182418800017409)
           (arena/value "id" 18446744073709551615)]
          [(arena/link "tint" b)])
| records/network "coat" [coat dye]
```

Include both struct definitions in the program and migration sources.
Use paths such as `samples[1].time` for fixed arrays of nested structs.
Leaf values are unsigned PLAN atoms containing exact little-endian bits.
Here the time is the next binary64 value above 1. Short atoms zero-extend.
An explicit zero can supply a null pointer. Use a link for every non-null
pointer. Slang supplies sizes, offsets, strides and target types.
The Slang bridge returns the linked field tree to the actor. In
[live/pack](live.foil), Foil matches names, checks sizes and pointer
targets, and produces bytes, relative links and editable ranges. Missing,
duplicate, unknown or oversized fields and mismatched targets reject the
candidate. Only the native allocator turns links into device addresses. A 202
acknowledgement queues validation. Check the active revision after it
finishes. Keep shared nodes read-only in shader code.

Try the [mixed graph](../geometry/particles.foil) on a device supporting
64-bit integers and doubles. Wait for each installation.

```foil
(live/overlay eden (shared/read eden live/spiral.name) "typed")
(live/inspect eden live/spiral).active.layout.fields
(live/network eden (shared/read eden live/spiral.name) (particles/forest ./true))
(live/overlay eden (shared/read eden live/spiral.name) "base")
```

Run `extras/mounts/geometry/device/check-typed .check/geometry-eden`.
The example uses two named pointers to a cycle and an array of nested
samples in each node. With Slang 2026.23.1, indexing an array of
recursive pointers in the draw stage triggered a compiler assertion.

### Editing a shared field

The material example gives every particle a pointer to a shared surface.
The surface points to a finish at `/sim/materials/bronze`, generation 1.
Build the million-record producer and exercise both draw paths on Linux.

```sh
device=extras/mounts/geometry/device
"$device/check" --doctor
"$device/check" --material .check/million
(cd .check/million && ./scene-live --eden)
```

In the live simulation's Eden session, install the material once. Wait
until the active revision matches the request before issuing the next
edit. Each call to `shared/read` below takes the latest revision. An
editor should retain the snapshot it originally displayed for optimistic
concurrency control.

```foil
(live/overlay eden (shared/read eden live/spiral.name) "material")
(live/inspect eden live/spiral).parameters
(live/set eden (shared/read eden live/spiral.name) '/gov/finish/roughness 875)
(live/inspect eden live/spiral).active.usage
(live/set eden (shared/read eden live/spiral.name) '/gov/finish/roughness 125)
```

The [Grove declarations](../geometry/finish.grove) name three private
slots under `/gov/finish`. Their [Foil parameters](../geometry/particles.foil)
bind each slot to a node generation, scale, maximum and default. The final
path segment names the Slang member. `gain` accepts 0–200 percent,
`roughness` accepts 0–1000 thousandths, and `pigment` accepts 0–255 directly.
A scale of zero passes integer bits through. Positive scales convert small
nonnegative ratios to binary32, rounding ties to even. `.parameters` gives
the declaration and defaults. Read `.nodes` for the current initializer
and `.active.leaves` for its physical layout.

For an editor, use `live/set` with a declared slot. Low-level callers can
still send exact bits with `live/write`. Both paths use the same checked
writer. For example, 875 above encodes 0.875 as 1063256064. During
installation Foil binds each eligible field to an initializer index and a
reflected byte range, then pins the resulting operations.
Here roughness is first in the initializer and second in Slang. Its
offset is 4. A write sends a numeric edit to the render thread, which
checks the installed range, stages the bytes in an existing frame slot
and enqueues a single copy between earlier and later readers. The actor
adopts the new immutable initializer on acceptance so a restarted
producer gets the edited value. Existing draws keep their original
contents. The result reports submission, not GPU completion.

Use non-pointer leaves with a four-byte aligned offset and a size that
is a multiple of four up to 256 bytes. Nested fields and indexed paths
use the same names as the typed initializer. Missing, ambiguous, stale
node, unchanged and oversized writes return 422. A stale binding or
revision, or a conflicting installation, returns 409. A 202 reserves a
revision. Use `live/network` for topology or allocation changes.

`active.usage` reports a snapshot at handoff. `root_bytes` covers the
dense record bank. `nodes` and `node_bytes` count active graph payloads.
`heaps` and `reserved` cover the shared node pool including outstanding
retirements. `writes`, `transferred` and `last_bytes` describe field
copies only. `migrations` counts graph transfers. `compiles` and `builds`
count stage compilation calls and pipeline builds on the inspected
binding. The byte counts exclude command traffic, validation readbacks,
cache lines and normal simulation work.

### Mixed precision

On a Vulkan device with both `shaderInt64` and `shaderFloat64`, try the
following from the base or temperature layer. Wait for each installation
before inspecting or editing the next revision.

```foil
(live/overlay eden (shared/read eden live/spiral.name) "precision")
(live/inspect eden live/spiral).active.layout.fields
(live/inspect eden live/spiral).active.layout.stride
(live/overlay eden (shared/read eden live/spiral.name) "base")
```

The precision layer retains temperature and adds a stable 64-bit ID and a
double for simulation seconds. It derives time from the completed tick at
240 Hz, including when installed halfway through a run. IDs are one-based
particle indices in the low word with `0x12345678` in the high word. They
identify indices within a generation. For this layout Slang places the
temperature at byte 16, padding at 20, ID at 24 and time at 32, for a
40-byte stride. Unsupported Vulkan capabilities reject the candidate and
leave the current bank installed.

Run `extras/mounts/geometry/device/check-precision .check/geometry-eden`
from the checkout root after the Eden build. The Linux test uses GNU od
and awk to independently check both halves of every ID and the time at
migration, after advancing and on the first tick of a replacement producer.
The `--evolving` option hands off the appended field checks to this oracle
because time advances and padding has no defined value. The original record
bytes, both images on reset and all update counters are still checked in
the device harness.

### Edit a compatible program

For an arbitrary edit, pass the snapshot you started from and the complete
source to `live/replace`. A stale slot or revision returns 409. Empty or
oversized input (over 128 KiB) returns 422. A 202 reply reserves a revision
or joins the pending one for identical source on the same binding. Once
settled, even identical source can be submitted again after an include edit.
Read the projection for the installed revision and the latest request's
status. Superseded requests can be skipped. Edits last for this session.

The optional [bridge](../goo/host/live-shader.cpp) uses the offline Slang
compiler and validator in memory. It checks both Vulkan variants against
the original package and compares reflected root, parameter, result and
workgroup layouts before creating a pipeline. The Foil actor publishes
edits to [a serial foot](../actors/README.md#shared-native-runtime) at
`/io/foot/shader/<slot>`. A binding keeps the newest source and one ready
result. Closing discards queued work and waits for active SDK calls before
releasing GPU resources. The [offscreen check](check.cpp) covers cancellation,
concurrent collection and live replacement.
Invalid code keeps the last working pipeline. Diagnostics go to stderr. This is a trusted
developer console. Reflection cannot guarantee safe GPU pointer accesses
or correct shader behavior.

The render loop takes ready pipelines between frames. Old pipelines retire
after their last timeline points complete. A full retirement queue defers
the next swap. `PETAFAB_SHADER_TRACE=1` logs simulation frame serials,
monotonic timestamps in nanoseconds and swap counts after submission.
These timestamps exclude compositor presentation.

The macOS development build of the offscreen checks expects a native
`plan.so`, SDL3, Slang SDK, and Xcode Metal toolchain. Keep the offline
`.metal` source next to each metallib. The worker checks the original
source against that sidecar ignoring line directives, checks the reflected
interface, then invokes Apple’s Metal compiler and metallib linker using
the offline SDK and deployment target. The macOS path still needs hardware
verification. The interactive examples use Linux window integration.

## Run

Use the same Wisp, Enki session, Vulkan headers, Slang compiler and adjacent
NoGraphicsAPI checkout as [geometry device checks](../geometry/README.md).
The native check also needs FreeType, CMake and a C++20 compiler. Prepare
`pbr-steel.rgba` with [petafab-materials](../goo/bin/petafab-materials).
The default map directory is `.check/goo-materials`. Set
`PETAFAB_MATERIAL_DIR` to select another location. Supply the local
5306745.stl rabbit. The shader's transform uses that model's units and axes.

From the checkout root run

```sh
FOIL_MOUNT=render extras/mounts/goo/host/export-pin --test render/tests
extras/mounts/render/check "$RABBIT_STL" .check/render
```

`WISP`, `GOO_RUNTIME` and `PETAFAB_ROOT` can select existing builds.
With `RENDER_BUILD_ONLY=1`, run the executable separately from the build
directory with the STL, packed map and `extras/mounts/goo/static/goo-Sans750.ttf`
as its three arguments. The private mesh and scanned texture stay outside
the source tree.

## Live Linux window

The build also produces `render-live` on Linux with SDL3. From the
checkout root, with an absolute STL path, run

```sh
root=$PWD
(cd .check/render && ./render-live "$RABBIT_STL" \
  "$root/.check/goo-materials/pbr-steel.rgba" \
  "$root/extras/mounts/goo/static/goo-Sans750.ttf")
```

Drag the rabbit to orbit. Right-click it or press O to lock or release
its roughness. Drag the sphere horizontally or scroll to adjust roughness.
Hold Shift to adjust metallic instead. Click Sweep light or press Space
to animate the light. Drag across FORMA to select letters. Press R to
reset or Escape to exit. The window draws directly to the swapchain.

| Key | View operation |
| --- | --- |
| G | Switch the upper-left draw between the resident STL and a procedural sphere |
| V | Hide or show that draw |
| N | Toggle the surface-normal visualization |
| Hold P | Preview normals, then reveal the current N setting on release |

## Slot ownership

The actor owns the shared finish, light azimuth (0–6283 milliradians)
and exposure (0–4000 thousandths). Its four-word block is interned once
per resolved combination. Each attachment has a private Foil scope with
defaults, a view layer and a temporary preview. It resolves five words
for the draw root. The same field declaration generates the Slang layout.

| Local slot | Meaning |
| --- | --- |
| `/camera/yaw` | Microradians relative to the mesh's initial orientation |
| `/light/phase` | Elapsed microseconds modulo Goo's 6.6-second sweep |
| `/geometry/source` | Resident mesh or procedural sphere |
| `/pass/visible` | Include the upper-left draw in the shared color pass |
| `/effects/normals` | Replace steel shading with mapped normals |

The host sends elapsed time and pointer displacement to the compiled view
pin. Orbit and tick skip Goo item construction and actor messaging. The
shader adds local light phase to the shared azimuth. Lighting edits do
not change camera or selection. The geometry switch selects an existing
draw source. It does not import or replace an asset. All four live tiles
still share one GPU render pass.

## How it works

- [Shared properties](../goo-paint/properties.foil) binds each path to an offset once. The
  declaration order controls both the packed words and the Slang structure.
  Members are trusted Slang identifiers. Fields are unsigned 32-bit words.
  Each consumer specifies a priority list of layer indices ending with
  immutable defaults at zero. Missing and explicit zero are distinct.
- [Material](material.foil) specializes all four ports when mounting.
  Roughness and metallic use thousandths in the range 0–1000. The rabbit
  observes preview, instance, shared and default layers. Other consumers
  observe shared and default layers. Each property resolves independently
  via `derived/overlay`. The output scan checks revisions and keeps
  unchanged packets. This scan is linear in consumers × fields.
- [Projection](projection.foil) reads the prepared `lab/light` and
  `lab/word` items from `goo_materials/items`. Goo handles activation
  and caret bounds. The embedded shader reads the STL and packed map,
  shades the surfaces and applies glyph coverage. The fixture uses
  centered, single-line ASCII labels and fixed camera framing. FreeType
  supplies advances and quadratic outlines. Both labels share the gallery's
  Slug coverage shader and reuse device-resident curves across label changes
  and reattachment. The fixture requires the provided Goo Sans font and
  fails explicitly if an outline is unavailable.
- [Blocks](../geometry/device/blocks.hpp) interns immutable word sequences
  within one device and shader ABI. Mark every live packet with `use`
  before `sweep`, including retained packets. Include each storage object
  in the submission's last-use set. Sweeping removes unused entries
  immediately and defers GPU destruction until the queue timeline permits.
- [Check](check.cpp) and [live](live.cpp) share the [renderer](renderer.hpp).
  The check drives real Eden requests, native projections,
  outline reuse, GPU submission and pixel comparisons. Readback is
  synchronous for verification. This executable does not measure frame
  latency or install a gallery page.

## Eden and reflection

The proof embeds the shared runtime prompt. Example expressions inside
that session are

```foil
(shared/read eden "/materials/steel")
(shared/edit eden (shared/read eden "/materials/steel") "roughness" 720)
(shared/edit eden (shared/read eden "/materials/steel") "azimuth" 1400)
(shared/edit eden (shared/read eden "/materials/steel") "exposure" 500)
(material/inspect eden "/materials/steel").slice(0 4096)
(material/inspect eden "/materials/steel").slice(4096 4096)
```

Pass a previously read snapshot to guard against intervening edits.
The actor checks binding slot and revision. Stale requests return 409 and
out-of-range values return 422. Use `metallic` for the shared metal
fraction, `override` and `inherit` for rabbit roughness, and `preview`
and `cancel` for a temporary override. Supply 0 for removal operations.
Eden abbreviates text longer than 4096 bytes. The single-writer check
holds edits while reading slices and reassembles the quoted JSON in
`dependencies.txt` when the rabbit is masked. With concurrent writers,
read the revision before and after inspection and retry if it changed.
Inspect the explicit and inherited dependencies with

```sh
jq 'fromjson | map(select(.slot | endswith("/roughness")))' dependencies.txt
```

The actor is live for the runtime's lifetime. Canonical paths here name
local graph properties. No durable namespace records or write-through
`/o` lenses are installed. The test pulls a current snapshot after an
edit. No changes to the scheduler or Eden transport are needed.

## Evidence

Compare `initial.ppm`, `shared.ppm`, `masked.ppm`, `selected.ppm`, `lighting.ppm` and
`reopened.ppm`. The mask bits from low to high denote rabbit, button,
ink and sphere. An equal-valued override changes subscriptions without a
draw. A later shared edit must leave the rabbit pixels unchanged. Removing
the override must reuse the current shared block. Camera and selection
changes touch only their draw arguments. The fixture detaches the four
views, edits through Eden, and recreates the views while keeping mesh and
texture resident. A separate blocked transfer tests release during flight.

The check also switches between two kernel state slots on the same
renderer, verifies each camera by pixel comparison and tests preview
release after a masked edit. The local orbit and tick measurements cover
the compiled pin call and frame decoding. Each measures 1024 updates
after 32 warmups, with no GPU submission or display timing included.

## Liquid-glass studio

Use [a Goo brush](../goo-paint/README.md#paint-effects) for local color.
Use a pass when a material samples another surface. In [glass.foil](glass.foil)
the bloom, lens and frost declarations supply the slots for both the
material actor and the pass graph. At publication `glass/slots` gives the
Slang source names such as `lens_focus`. Moving a field in its declaration
updates the argument index and the corresponding input path together.

Each entry in `glass/composition` pairs a pass with its Slang return
expression. The same list produces the effect stages and the branches
in the fullscreen shader. [Goo brushes](../goo-paint/shader.foil) share
the branch generator and still draw directly in the atlas shader.

In [studio.foil](studio.foil), `studio/design` lays out the inset and
toggle along the vertical axis and distributes the slider rail across
the panel. `studio/hit` reads those bounds. `studio/constants` emits the
same layout into Slang at publication. The title's measured glyph stops
use the title center supplied with the caption. Dragging changes the panel
origin and leaves the published layout and mesh intact. The logical
canvas is fixed. A change to the design requires a new pin and shader.

The [private view slots](studio.grove) mount under `/gov/render/studio`.
The camera angles, panel position, hover, selection and motion flag
each have a typed reader in `studio/local`. The graph resolves these
names once at publication. The standalone device pin uses mount-relative
keys and needs no running namespace server. The two cameras and panel
belong to the view. The material actor owns the shared finish and effects.

[glass/finish and glass/controls](glass.foil) supply defaults and member
names. The same ordered fields determine slider labels, edit targets and
the composite pass's argument order. `studio/design` computes the slider
count, rail geometry and panel height. The shader receives the position
of the remaining text runs from this layout.

Follow the [build instructions](#run). The default build resolves the
compiler and session from the same Enki pin.

From the Shrine root, with an absolute STL path, launch the window with

```sh
root=$PWD
(cd .check/render && ./glass-studio "$RABBIT_STL" \
  "$root/.check/goo-materials/pbr-steel.rgba" \
  "$root/extras/mounts/goo/static/goo-Sans750.ttf")
```

Click Pause or press Space. Drag the Material header across the stationary
model. Drag the model or circular inset to orbit either camera. Drag across
FORMA to select letters. The seven sliders edit the same values as Eden.
Escape closes the window. The native studio renders at 1024 × 1024 and
fits the result into a square in the window.

The terminal accepts one Eden expression per line. Try

```foil
(material/effects eden "/materials/steel")
(material/origins eden "/materials/steel")
(shared/edit eden (shared/read eden "/materials/steel") "frost" 980)
(shared/edit eden (shared/read eden "/materials/steel") "refraction" 200)
```

The first expression lists current effect values, action names and the
pass inputs and outputs. Bloom, frost, refraction, focus and distortion
accept 0–1000. The interactive host polls the Eden prompt, reads the
material state on a change notification and installs ready shaders between
frames. Local pointer movement and animation use the view pin directly.

### Compose a surface

[passes/bind](passes.foil) accepts named inputs and a producer-first
row of declarations. A declaration specifies a shader operation, output
paths, sampled paths and parameter paths. For example, a second glass
component can sample an existing glass result.

```foil
(glass/frosted '/interface/glass '/scene/world/normals
  ['/inspector/x '/inspector/y] '/interface/inspector)
```

Declare the two new position slots, insert the pass after the first
glass pass and point the composite at the new output. The placement
must have two words in x, y order. The binder rejects duplicate producers,
feedback, forward references and unknown inputs. It resolves all paths
to dense offsets once. Each attachment has a revision in the view's derived scope.
An edit publishes source values. Only invalidated passes emit commands.
Multiple changed inputs wake a pass once.

For static geometry, bind an empty input row and omit parameters on its
capture pass. It draws on mount and again on shader invalidation. To reuse a
rendered attachment in another computation, ask for its scene identity.

```foil
(passes/version graph frame.scope generation '/scene/world/color)
```

The mount supplies the generation. The result is the same
[`scene/version`](../geometry/scene.foil) used by geometry draws, with the
attachment's production revision. Moving the glass leaves the color version
alone. Moving the main camera changes it. Unknown paths, parameter slots
and surfaces awaiting their first draw return none. This identifies prepared
work. The driver still owns the texture and GPU completion timeline.

| Producer | Reads | Writes |
| --- | --- | --- |
| Main camera | Main yaw, shared finish | World color, projected depth, normals |
| Detail camera | Detail yaw, shared finish | Detail color, projected depth, normals |
| Bloom | World color, gain | Glow |
| Lens | World color, depth, glow, focus, distortion | Focused background |
| Glass | Background, world normals, panel position, frost, refraction | Refracted panel and background |
| Composite | Glass, detail color, control values and selection | Display image |

For shaders with several operations, group the published declarations
by live pipeline slot. Pass the desired wiring separately.

```foil
(passes/link studio/fields stages (passes/resolve [glass/captures glass/effects]))
```

The resolver matches the operation and its output, image and parameter
counts to exactly one pipeline at publication. Rewiring an existing effect
can use different paths. A replacement mask of 2 invalidates the effects
in slot 1 and keeps both captures. With `passes/bind` each operation uses
its own shader number as the pipeline slot.

The ten texture names are scoped to a mounted graph. `studio/bind` resolves
the output path to an index. The first reply carries `studio/resources` with the stage
table, surface names, canvas size, captions and display operation. The
driver builds a texture table and one parameter block per effect.
`studio/capacity` sizes the Slang source and argument arrays from the
pass declarations. This graph needs three image slots and thirteen
argument words. `studio/abi` reserves two more words in the Slang array
to align the 96-byte root for Metal. Draws carry only the declared words.

The [Slang build helper](../geometry/device/record.cpp) emits a
`live/field` tree for the whole `FX` root with `@root`. The Grove scene
uses the same helper for the pointee of `Root.finish`. At first mount
[`studio/offsets`](studio.foil) checks the two pointer targets, scalar
types, array shapes and byte ranges. The driver uses the resulting byte
offsets to install addresses and image indices once. It patches the
argument region on subsequent draws. A changed root layout requires
rebuilding the package. Live swaps keep the installed ABI.

`passes/emit` projects each affected stage into a numeric ID and its
ordered parameter values. The stage table stays resident. The existing
`passes/prepare` and `passes/refresh` return full draws for other consumers
and act as the reference for the compact projection.

The native capture pipeline uses three color attachments and D32 for
depth testing. It publishes projected depth as an RGBA8 color attachment
for sampling. Fullscreen effects have one output. Changing those physical
pipelines still requires matching shader and device support. The driver
waits for the submission timeline before recycling roots and retires
textures after their final use. Presentation is a separate blit.

### Verify retention

Append `--check` to the studio invocation for offscreen Vulkan readbacks.
The mount's `check` script runs this automatically on Linux. It writes
`studio.ppm`, `drag.ppm`, `selection.ppm`, `edited.ppm` and `effects.txt`.
Each of 32 independent panel moves must advance the glass revision and
change the final pixels while leaving both cameras, bloom, lens, mesh
uploads and Slug curve storage unchanged. The same executable checks
idle reuse, hover, selection, independent orbits, the material slider,
all five Eden effect edits and stale and out-of-range requests.
