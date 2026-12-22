# Geometry in Foil

[Source](core.foil) · [Executable examples](tests.foil) · [Petafab adapter](../petafab-engine/geometry.foil)

Use `geometry/core` from a mount that depends on `geometry`. The only import
is Foil's standard library. A single asset can be a value in a Shrine record,
an undo entry or a resource shared by multiple instances.

## Try a mesh in Eden

From the Shrine root run `x/eden-foil --mount geometry --repl`. Paste each
line separately. The first asks the compiler about the edit. The next two
build the same triangle and read its highest Z coordinate before and after
moving vertex 2. Expect `0s3` and `0s5`. Each expression is self-contained.

```foil
(str/from_atom (tyshow/show (^ geometry/move)))
(geometry/make 2 [(geometry/xy '0s-2 '0s0) (geometry/xy '0s2 '0s0) (geometry/point '0s0 '0s2 '0s3)] (geometry/topology/mesh [(geometry/triangle 0 1 2)])).run(\ a=geometry/asset (geometry/inspect a).bounds.high.z).fall('0s0)
(geometry/make 2 [(geometry/xy '0s-2 '0s0) (geometry/xy '0s2 '0s0) (geometry/point '0s0 '0s2 '0s3)] (geometry/topology/mesh [(geometry/triangle 0 1 2)])).then(\ a=geometry/asset (geometry/apply a (geometry/move (PinHash a.root) 2 (geometry/point '0s0 '0s2 '0s5)))).run(\ a=geometry/asset (geometry/inspect a).bounds.high.z).fall('0s0)
```

For a multi-face example, [the tetrahedron test](tests.foil) stores the
asset under `'/model`, reads it back by its brand, edits the apex and checks
the original shape is intact.

## Value and identity

```text
geometry/asset
  root ── pin[geometry/shape]     format, units
             ├── points   ── pin[row[geometry/point]]
             └── topology ── pin[geometry/topology]
                               outline → contours → edges
                               mesh    → triangles
```

- Coordinates use signed Foil iotas, such as `'0s-2`. `units` is the positive
  number of integer ticks per local unit. The caller chooses the physical unit.
- Outlines lie on Z = 0. A contour starts at a point index. Each edge
  continues from the previous endpoint, optionally via one quadratic control.
  The final endpoint must equal the starting index. Contour order and direction
  are preserved. A paint operation chooses the fill rule.
- Triangles contain three distinct, in-range indices in winding order.
  Geometric degeneracy, manifoldness and self-intersection remain the
  responsibility of the consuming algorithm.
- Space, transform, material, selection and device addresses live with the
  instance or consumer. Point ordering and ticks per unit contribute to the
  hash. Geometrically equivalent encodings can have different hashes.

## Read, inspect and edit

| Call | Result |
| --- | --- |
| `geometry/make units points topology` | A checked `maybe[geometry/asset]`. |
| `geometry/read raw` | Checks an incoming root with `fit`, then validates format, points, units and connectivity. Use this boundary for foreign PLAN values. |
| `geometry/inspect asset` | Hash, units, counts, local bounds and compiler descriptors for the shape, active topology and edit. `tyshow/show` prints a descriptor. |
| `geometry/apply asset (geometry/move expected index point)` | A new asset on success. Returns `./none` for stale hashes, invalid indices or incompatible points. A no-op keeps the original root. |

Use checked assets for inspection and drawing. Obtain `expected` from the
version the editor read. Apply against the current version. A content hash
detects changed geometry. If the shape changes and returns to the same
contents, the same hash applies again. A Shrine hand can impose a separate
session revision or permission check.

Inspection scans the point bank, including unused points and curve controls.
The resulting box is conservative. Retain it by root when necessary. A move
copies and pins the point row in linear time and shares the topology pin.
Keep live brush samples outside the persistent asset until committing an edit.
For larger indexed meshes use the paged representation below.

To save the root and its dependencies together, walk `PinParts` and store
each `PinBytes` stream once in dependency order. [Petafab's bundle
encoder](../petafab-engine/bundle.foil) already does this. A root stream on
its own names its children by hash and needs them available on reload.

## Stroke an outline in Petafab

Import `petafab_engine/geometry`. The [stage test](../petafab-engine/tests.foil)
prepares a quadratic arch closed by a straight line and draws it at two sizes.
Run this line in `x/eden-foil --mount petafab-engine --repl` to see the path.

```foil
(geometry/make 8 [(geometry/xy '0s-4 '0s0) (geometry/xy '0s0 '0s-3) (geometry/xy '0s4 '0s0)] (geometry/topology/outline [(geometry/contour 0 [(geometry/edge (./some 1) 2) (geometry/edge ./none 0)])])).then(petafab_geometry/prepare).run(\ p=petafab_geometry/path p.d).fall("")
```

Keep the result of `petafab_geometry/prepare asset` while the root is unchanged.
It returns `./none` for meshes. For a prepared path `p`, the expression
`(petafab_geometry/stroke p 100 70 160 25 "red")` places the local origin at
(100, 70), with 160 logical pixels per unit and a 4-pixel stroke. Preparation
rounds to the nearest millionth of a local unit. The existing driver receives
a path string only at this boundary.

For [native Slug](../petafab-engine/OUTLINES.md#pinned-icon-and-glyph), run
`extras/mounts/goo/bin/petafab-spark` from the repository root.
[The spark](spark.foil) supplies a pinned unit-square outline with two
contours and a two-second pulse. The native driver reads its points and
edges directly from PLAN.

## View a binary STL

Use the [native editor prerequisites](#sculpt-an-indexed-mesh) and pass a file to the launcher.

```sh
extras/mounts/goo/bin/petafab-sculpt "/path/to/model.stl"
```

Drag to orbit, scroll to zoom, and press Home or Escape to reset the camera.
This mode is read-only. Without a path the same executable opens the editable terrain.

[Foil](stl.foil) reads little-endian binary STL, checks the record count against
the file length, welds identical position triples and pins a `geometry/asset`.
It converts Z-up coordinates to Y-up at 2²⁰ ticks per model unit. ASCII files,
nonfinite coordinates, exponents above 165 and faces with repeated indices
are rejected. The viewer ignores STL attribute bytes and supplied normals.

The [native adapter](../goo/host/sculpt/model.hpp) centers the mesh and computes
area-weighted vertex normals once. The vertex and fragment programs live in
`stl/shader` in the same Foil module. The build exports that string to Slang.
The shader uses the shape and lighting to give the surface a chocolate finish.
After opening, `stl/step` returns only the camera. Each redraw reuses the
uploaded positions, normals and indices in one indexed draw.

### Embed an STL in a Goo scene

[Bunny Market](../goo/README.md#bunny-market) uses the same importer and
embedded Slang. `petafab-sculpt --pack model.stl bunny` creates a local
`.check/goo-sculpt/bunny.mesh` cache. Repack after changing the STL and
reopen the scene. A pack contains the four bytes `PFM1`, little-endian
uint32 vertex and index counts, one float4 per position, one float4 per
normal, and the uint32 triangle indices. It contains no session or GPU
addresses. It is a derived rendering asset, separate from the geometry pin.

Emit an `image` with `style` set to `model` and `value` set to the pack
name without its extension. Its box defines the viewport. Its clip and
position in the paint list determine what covers it. `ink` gives the sRGB
albedo, `rotateTurns` gives yaw in turns, `modelPitch` uses degrees,
`modelScale` controls projected size and `modelFilm` mixes in iridescence
from 0 to 1. The normal image `spin` timer can advance the yaw independently
of Foil evaluation. A same-name RGBA image supplies the poster.

The native example resolves keys under `PETAFAB_MODEL_DIR` (default
`.check/goo-sculpt`). Windows on the same device share
[geometry banks](#share-geometry-across-views) by pack name. A file-backed
bank can retire once every drawing has released it and its GPU reads have
completed.
See [native rendering](../../design/goo-native-renderer.md#scrolling-and-meshes)
for the difference between a cached viewport and direct mesh passes.
The browser uploads a selected pack on first use. Both paths retain the
geometry while pose and material change, and clear depth between models.

## Sculpt an indexed mesh

The [standalone editor](../goo/host/sculpt/editor.hpp) mounts
[`viewport/standalone`](viewport.foil) through the same Shrine actor host
as [Terrain Studio](#how-terrain-studio-draws-a-stroke). Both use
`sculpt/step`. The standalone driver consumes the raw point pages and
brush patches for picking and partial redraw experiments.

Run these from the Shrine root on Linux. The editor needs SDL3, Vulkan
and the local NoGraphicsAPI checkout with `SubmitDesc::present_damage`,
`SwapchainFrame::age` and `RenderingDesc::render_area`. Set `PETAFAB_ROOT`
if it lives somewhere other than `../NoGraphicsAPI`. The launcher reuses the Slang
and Vulkan paths configured in `build-goo`. The CPU benchmark only
needs the native Foil build tools, CMake and a C++20 compiler.

```sh
extras/mounts/goo/bin/petafab-sculpt
extras/mounts/goo/bin/petafab-sculpt --bench 129
extras/mounts/goo/bin/petafab-sculpt --bench 317
extras/mounts/goo/bin/petafab-sculpt --brush 317
```

The visible editor opens a 317 × 317 grid with 100,489 vertices, 199,712
triangles and 64 entries per page. Drag vertically to raise or lower the
terrain around the picked vertex. Use **]** to grow the brush and **[** to
shrink it through radii of 2, 4, 8, 16, 32 and 64 grid cells. **0** restores
the default single vertex. The center and radius stay fixed during a drag.
Release to commit, press Escape to cancel or Ctrl+Z to undo the latest
commit. Right-drag to orbit and scroll to zoom. Press **1** for terrain or
**2** for clay. Picking uses the nearest projected vertex within 28 logical
pixels. Overlapping surfaces can obscure a selected vertex.

[Pages](pages.foil) stores each bank in a `bee` keyed by page number.
Both banks use global indices. `paged/build` checks each point and triangle
as it fills the page. Only opening the mesh requests all ordered pages.
A stroke replaces only changed point pages and their tree paths. The
triangle bank stays shared.

### Choose storage by edit frequency

`(sculpt/prepare 0).run` is the interactive default. It keeps editable
points in row pins and packs the static triangle pages. Use
`(sculpt/prepare 1).run` to pack both banks when sharing many mostly
read-only models. Both kernels emit the same initial rows and brush
patches. A wide brush on compact points must decode and repack each
changed page. Choose the mode when opening the model. Undo keeps the
original version and its page representation. The low-level `sculpt/grid` constructor now
accepts the compact-points flag before the page width and side length.

`paged/build` packs both banks. For an editing workload use
`paged/create ./false` with the same arguments. The layouts are ordinary
Foil values available as `mesh_words/point.fields` and `mesh_words/face.fields`.
Each point stores three signed zigzag payloads, each face three unsigned
indices. All words are little-endian and 32 bits wide. Use
`points.get(mesh_words/point index)` for a point and
`faces.ordered(mesh_words/face)` for a full index export. Low-level
`bank/checked` takes a page constructor first. `bank/get`, `bank/put` and
`bank/ordered` take the bank's codec first. Never exchange
expected pin hashes between storage formats. Reopen the original root or
obtain a fresh version when converting.

[Sculpt](sculpt.foil) pins a height generator, terrace modifier and lift
brush. A preview returns the center, target point and radius while retaining
the current root. On release, `sculpt/stamp` visits the clipped brush area
in page order. It pins each changed page once and returns the new root and
two sets of page references for applying and undoing the stroke. A single
vertex still uses `paged/replace`. The editor keeps one undo version in
memory. For edits from another writer, pass the
hash from the caller's earlier read to `paged/apply` in Eden. Computing the
expected hash from the current root at commit time would accept stale edits.

Enki's embedded program bundle is read-only. In RPLAN, `PinHash` can
materialize a new pin in the store. Keep that operation at the writable
Shrine boundary. The demo has no save operation and closing it discards edits.

### How Terrain Studio draws a stroke

[The viewport pin](viewport.foil) projects [sculpt](sculpt.foil) into
draw parameters, changed pages, inspector text and an optional next command.
With a PFM1 asset it reads normalized float positions directly and validates
the triangle indices. Without one it generates a grid. Each mounted key
has its own `viewport/serve` actor. Its mailbox serializes edits. The
actor keeps the current and undo roots and sends only the projection
back to the window.

* [Host Slang](../goo/host/sculpt/indexed.slang) computes the camera and
  vertical scale. Pointer down queries the nearest projected grid point or
  the frontmost triangle on a welded surface. The hit is one-based so zero
  can mean a miss. Both native viewers use this code. Slang compiles it to
  C++ at build time, so picking needs no GPU readback.
* Foil interprets total pointer displacement and clamps the height. On a
  changed wide release it publishes the final preview and requests
  `settle`. The [window adapter](../goo/host/sculpt/mesh.cpp) sends this
  command to Enki without waiting. The completion callback stages the
  changed positions and posts an SDL event. Only the window thread
  publishes the patch to the renderer.
* [GPU Slang](../goo/host/sculpt/terrain.slang) evaluates the deformation
  and lighting. For a welded surface, each position's fourth component
  points to a chain of incident triangle corners in the same allocation.
  Host Slang builds the links once. The vertex shader sums the oriented
  face normals using the deformed neighbours during both preview and commit.
  Normal changes require no extra host writes.

The first renderer trace counts all `float4` records, including one link
per triangle corner for a welded surface. **Stats** counts actual vertices.
Later patches write only changed positions and preserve their links.

### Share geometry across views

[Terrain Studio](../goo/README.md#terrain-studio) can attach several
views to one model. A binding names a model within one application.
The model owns its actor, CPU positions, topology and latest changed indices.
Each view owns a pick transform and a [Foil lens](lens.foil) with its own
camera and selected vertex. The lens reads published points during a
commit and can orbit without sending the model a message. A captured stroke has
one writer. Detaching cancels a drag in progress, while a released stroke
finishes even if its view closes.

The renderer borrows a `petafab::MeshView` on the UI thread. Consume it
before the next publication. Never retain a pointer into the actor heap.
The native gallery grows device-wide geometry banks on demand. A sleeping
window or replay retains the meshes from its latest drawing. All windows
submit to the same general queue. A bank remembers the timeline point of
its latest reader. CPU writes wait for that point. Reclamation skips busy
banks. A shared application with an attached memory probe controls eviction
of live actor banks through `memory/relieve`. Closing a window releases its
drawing and clears its timeline references before destroying its semaphore.
Camera constants and depth attachments remain local to each window.

| Renderer state | Transfer |
| --- | --- |
| New instance | Positions and indices |
| Same instance and revision | None |
| One revision behind with a patch | Changed positions |
| Missed a revision or missing patch | All positions, reuse indices |

Topology stays fixed for an instance. A change of topology needs a new
instance. [The Foil field list](sculpt.foil) supplies both the ordered
32-bit arguments and the `IndexedArgs` declaration for C++ and host Slang.
The GPU kernel receives the resulting draw constants.

### Start with a live property

Run these from the Shrine root. Each command works on its own.

```sh
device=extras/mounts/geometry/device
"$device/check" --foil
"$device/check" --doctor
"$device/check" --material
```

* `--foil` runs geometry and render tests with Wisp. Supply `WISP` or let
  Nix resolve the locked compiler. This path needs neither a GPU nor SDL.
* `--doctor` checks the native checkout and configures CMake in a temporary
  directory. It compiles the Slang reflection reader. It does not probe
  hardware support or execute a shader. Point `PETAFAB_ROOT` at the matching
  NoGraphicsAPI tree with `examples/goo_atlas/petafab/{live,pipeline}.h`
  and linked Slang reflection. Set `SLANGC` and `Vulkan_INCLUDE_DIR` for
  toolchains outside the search path. Use [Shrine's Enki runtime](../../../nix/enki.nix)
  by default, or supply a matching `GOO_RUNTIME` and `WISP`.
* `--material` builds a million particles and checks the shared four-byte
  edit via Eden on both vertex and mesh paths. Use Linux with Vulkan,
  mesh shader support and the native dependencies above. This check runs
  offscreen. For a build without GPU tests use
  `GOO_EDEN=1 PARTICLE_ENTRY=particles/million "$device/check" --build .check/geometry-material`.
  A cold export with Eden can take several minutes. Set
  `GOO_EXPORT_TIMEOUT=1200` to allow twenty minutes per export.

After building, run `(cd .check/geometry-material && ./scene-live --eden)`
to reopen both cameras without rebuilding. For a first interactive build
use `"$device/check" --play`. Install the material once, then wait for the
installed revision before each [live edit](../render/README.md#editing-a-shared-field).

```foil
(live/overlay eden (shared/read eden live/spiral.name) "material")
(live/inspect eden live/spiral).parameters
(live/set eden (shared/read eden live/spiral.name) '/gov/finish/roughness 875)
```

### Switch a running simulation through Eden

Each camera renders one image of a shared million-particle simulation.
The button, avatar, text, badge and progress bar sample that same image.
The Linux build uses SDL3, FreeType, nlohmann_json and Vulkan. Set
`PETAFAB_ROOT` to the matching local NoGraphicsAPI checkout containing
`examples/goo_atlas/atlas.hpp`. The pinned renderer predates that header.

```sh
export PETAFAB_ROOT=/path/to/NoGraphicsAPI
extras/mounts/geometry/device/check --switch
extras/mounts/geometry/device/check --play-switch
```

The first command verifies the scene offscreen. The second opens two
native Goo windows and an Eden prompt in the launching terminal.

* Hover to preview the other material. Hold to preview the other shape.
  Release inside to set Geometry in both views. Leaving the rounded
  button before release cancels activation.
* Drag horizontally to orbit just that view. Moving more than five
  design pixels cancels the click even if you return to the start.
  R resets that camera. P pauses or resumes the shared clock.
* Choose a preset in Properties or use Tab to focus a row, then the
  arrow keys or Space to change it. Auto removes that override.
  With no row focused, Space or Return activates the button.
* The panel and Eden use the same revision check. An edit from Eden
  between press and release invalidates the pending click.

[The Foil view](../render/universe.foil) uses the button's bounds,
radius and binding for painting, hit testing and activation. Each view
keeps its camera, preview and capture locally. The shared
[inspector](../render/instrument.foil) builds the rows from the same
choices that Eden inspects.

To reuse a mounted image in another Goo control, decorate the prepared
item that owns the fill or ink. For example, given a prepared `item`,
choose one of these expressions.

```foil
(surface/paint '/sim/spiral ./false item)
(surface/paint '/sim/spiral ./true item)
```

The first paints a background. The second paints the glyphs. For a
multi-item control, decorate only the part that should change, such as
the filled portion of the meter. An avatar already accepts an image
name, so pass `(path_show universe/source)` directly.

[`surface/paint`](../goo-paint/surface.foil) preserves the item's binding,
bounds and clip. The [native host](../goo/host/drawing.hpp) binds the
camera target under its draw address and feeds ordinary prepared items
to Goo's atlas. The native demo supplies one live image per camera. A
path alone never starts a simulation. Ticks refresh the texture without
rebuilding the Foil items. The atlas can replay the same recorded quads
until a new display, scale, extent or atlas generation invalidates them.
Adding another consumer costs no extra simulation step or camera render.

Try these expressions individually, allowing at least one tick between edits.

```foil
(implementation/read eden).projection
(implementation/use eden (implementation/read eden) 2)
(ticker/read eden "simulation").completed
(implementation/use eden (implementation/read eden) 1)
(implementation/use eden (implementation/read eden) 0)
```

The IDs select Enki (2), Slang (1), or clear the override (0). For an
optimistic edit, pass the snapshot you inspected. A stale revision returns
409. An unavailable provider returns 422. A 200 accepts the choice. The
producer adopts the latest published choice at the next tick, so a paused
clock can have a pending choice.

Pause with P to compare one frame. Each Eden expression below changes
one property shared by both cameras. Pass the empty string to inherit the
current default again. An explicit choice matching the default keeps a
separate override, even when the pixels stay the same.

```foil
(implementation/inspect eden)
(implementation/set eden (implementation/read eden) '/geometry "knot")
(implementation/set eden (implementation/read eden) '/material "pearl")
(implementation/set eden (implementation/read eden) '/animation "wave")
(implementation/set eden (implementation/read eden) '/geometry "")
```

[Orbit](orbit.foil) declares the choices once. Material selects ember or
pearl, geometry selects a spiral or torus knot, and animation selects orbit
or a traveling wave. These are Foil functions composing Slang expressions
at publication. The wave offsets the rendered height. All three leave the
stored phases alone. The driver latches a single settings word for both
views, including while paused. [The Foil producer](particles.foil) places
it in the previous 32-bit padding slot. The driver never has to locate a
field inside a draw packet. The binary mask and its 32-layer limit belong
to this producer. [Other consumers](../render/README.md#select-an-implementation)
can offer more than two choices per slot.

`--switch` writes `look-0.ppm` through `look-7.ppm` in its build directory.
It holds the camera and tick fixed, compares all eight combinations, then
clears the last override and checks `restored.ppm` against the first frame.
The check compares pixels in all five consumers with a missing address
and a changed preview. It also exercises remounting, press, cancellation,
drag and a shared edit, races a panel release against Eden, then checks
exact pixel restoration and the original particle allocation.

* [The control actor](../render/implementation.foil) owns a private Shrine
  namespace. The talk arm edits configuration. The woven view under `/o`
  reads the active branch and resolves host offers through `provision`.
  The hear arm publishes the result. Eden receives no device pointers.
* [The step](orbit.foil) is a closed Foil function with an explicit 32-bit
  modulus. `derived/word` interprets its additions and multiplications for
  packed PLAN arithmetic and emits the Slang expression at publication.
  Unsupported functions report arity zero. This mount requires both paths
  and rejects unsupported code during the build.
* Each 8-byte lane stores a fractional phase and a turn counter. The rate
  and tick bounds prevent carries between lanes. The portable build derives
  positions when drawing. The original floating-point material demo uses
  a different layout and remains a separate build.
* [The driver](device/providers.hpp) reads back the bank once on entering
  Enki and uploads only for a draw or a return to Slang. Two cameras share
  one upload per revision. The original allocation stays live. The handoff
  requires a flat, fixed layout and excludes live layout changes.

### Run the headless simulation

Run `extras/mounts/geometry/device/check` from the repository root with
the same NoGraphicsAPI build and Slang compiler as Terrain Studio.
An optional first argument selects the output directory. The default is
`.check/geometry-device`. The test opens a GPU device without a window.

[Scene](scene.foil) defines the following values.

* A resource has a Shrine path, generation, revision, count and byte stride.
  Supply a strictly increasing generation when rebinding a path. Revision
  zero is allocated storage. Only the exact next tick can advance it.
* Each camera has a private `scene/control`. Foil owns drag capture,
  origin, zoom, home yaw and one-based selection. The SDL adapter converts
  signed positions to biased thousandths and sends the same events to
  `scene/control_step` as the [camera tests](tests.foil).
* A dispatch advances the shared bank. A draw reads an exact published
  version and supplies its own shader arguments. A late reader asks for
  the current version and skips intervening draws.

[The particle fixture](particles.foil) publishes `/sim/spiral/points`.
Its embedded Slang updates 100,000 records at a fixed 1/240-second step.
The test injects logical ticks independently of paint callbacks. At each
64-tick boundary it reads back every record's update counter. The four
phases have zero, one, four and zero offscreen views. Compare `front.ppm`
and `orbit.ppm` for independent cameras. `caught-up.ppm` must match
`front.ppm` byte for byte.

[Device residency](device/residency.hpp) uses one queue timeline. Last
use covers uploads, compute, draws and readback. View destruction retires
its target independently of the resource owner. A gated transfer tests
closing a view and retiring a generation before the GPU can finish.
The producer uses a storage pointer and 32-bit argument words. The bank
behind that pointer follows the Slang element layout, including alignment
and padding. The offline compiler records its initial byte stride once.
Live replacement uses the reflected stride of the new program.

### Composite a camera texture

On Linux run `(cd .check/geometry-device && ./scene-live --compose)`.
Add `--eden` for an Eden-enabled build. Omit `--compose` for the direct path.
Each camera renders once into a square RGBA texture. The
[Foil loupe](../goo-paint/loupe.foil) places that texture twice in one
instanced draw, with a 4× center detail over the main image. The
[surface shader](../goo-paint/surface.foil) clips and rounds the layers,
applies tint and opacity and emits premultiplied color. This first pass
accepts one opaque source texture per display list.

Click the inset to alternate between a wide view and 4× detail. The
press belongs to that view. Releasing outside or losing focus cancels
it. Dragging outside the inset still orbits the camera. The input path
converts SDL coordinates to surface pixels, then Foil tests the same
clip and rounded corners it supplied to Slang. An unhandled event returns
an empty row and keeps the current layout buffer.

The [device adapter](device/composite.hpp) uploads the twelve words per
layer on first use, extent changes and changes to the button state. It keeps descriptors with their
source texture and layout buffers with their destination. The queue
timeline covers the final sample of each texture, including when a view
is detached. Native swapchain destruction still requires device idle.
The check compares interior pixels in both regions of `composite.ppm`
against bilinear samples of `front.ppm` and checks the rounded corner.
The test checks that one view can toggle and restore its original pixels
without changing the other view. Readback only runs in the test.

The scheduled pass composites each rendered view using a [live Shrine clock](../actors/README.md#schedule-a-simulation-independently-of-its-views).
It holds one offer while a second clock progresses on the same executor.
It then checks 128 ticks per view configuration, rejects obsolete owners
and verifies the replacement generation on the GPU. The producer owns
the update cadence. Cameras only read the latest submitted version.

On Linux, launch the two native views with `(cd .check/geometry-device && ./scene-live)`.
Drag to orbit, scroll to zoom and press R to reset a camera. Space pauses
or resumes the shared clock. Closing the last window exits this demo.
For a trusted local Eden prompt and the longer headless check, run

```sh
GOO_EDEN=1 SHRINE_TICK_STRESS=poll extras/mounts/geometry/device/check .check/geometry-eden
(cd .check/geometry-eden && ./scene-live --eden)
```

This Eden build mounts [live shaders](../render/README.md#live-shader-replacement)
for compute and drawing. Add `--mesh` for the mesh draw path or `--compose`
for the surface compositor. Both flags work together. Run
`./scene-check --reload` and `./scene-check --reload-mesh` to compare GPU
pixels across an edit and reset for each path.
Try `(live/motion eden "0.0")` and `(live/reset eden live/spiral)` to change
angular motion in both cameras while the clock keeps running.
To add a field to the resident particle buffer, see the
[temperature overlay and GPU readback checks](../render/README.md#change-a-live-storage-layout).
The [precision layer](../render/README.md#mixed-precision) adds an integer
ID and elapsed time, both 64-bit, on Vulkan hardware supporting both types.
The [linked and shifted layers](../render/README.md#nested-structs-arrays-and-typed-links)
move typed pointers into a new bank of nested samples.
The [graph and repacked layers](../render/README.md#recursive-gpu-graphs)
relocate recursive pointers across separately allocated node arrays. Run
`extras/mounts/geometry/device/check-graph .check/geometry-eden` to verify
ownership, delayed readers and the 200,000-node cycle.
For variable-size nodes, see [independent graph nodes](../render/README.md#independent-graph-nodes)
and run `extras/mounts/geometry/device/check-network .check/geometry-eden`.
For a cycle with three reflected struct types, nested arrays, 64-bit IDs
and binary64 time, see [mixed node types](../render/README.md#mixed-node-types)
and run `extras/mounts/geometry/device/check-typed .check/geometry-eden`.
For a million particles sharing a live material, see [editing a shared
field](../render/README.md#editing-a-shared-field).

The extra check schedules 2,048 ticks and reads back all 100,000
counters every 128 ticks. It requests GC every 32 ticks. Enki can merge
requests during an active cycle, so the test reports cycles separately.
Use `SHRINE_TICK_STRESS=control` for the same sequence with no explicit
GC requests. Use `SHRINE_TICK_STRESS=force` to synchronously wait for a full trace
and sweep each time. This deliberately blocks the consumer and can be
especially costly with the embedded compiler. Intervals measure delivery
to the host, excluding physical presentation.

To exercise repeated mounts, run from the device build directory.

```sh
SHRINE_TICK_STRESS=poll SHRINE_VIEW_CYCLES=256 ./scene-check --eden
```

Each cycle schedules 128 ticks with zero, one, four and zero views in
successive groups of 32. The output size changes between mounts. At the
end of each cycle the check verifies every particle counter, the original
storage allocation and an empty retirement queue. Omit `--eden` for a
build made without the compiler. Compare with `SHRINE_TICK_STRESS=control`
to isolate the extra collection requests. To exercise an hour of logical
simulation time, set `SHRINE_VIEW_CYCLES=6750` (864,000 ticks). The test
waits for each delivery, so wall time increases when the consumer falls
behind. Compare these three runs to separate the cost of packaging the
compiler from exercising the prompt.

1. Build with the default `GOO_EDEN=0` and run `scene-check`.
2. Build a separate directory with `GOO_EDEN=1` and run `scene-check` there.
3. Use the second directory again and run `scene-check --eden`.

### Inspect simulation residency

In `./scene-live --compose --eden`, run

```foil
(memory/residency (memory/capture eden) "simulation")
(memory/profile (memory/capture eden))
(memory/reclaimable (memory/capture eden))
```

The device thread samples the timeline once per report. The simulation
owns the particle bank (`device`), command arguments (`frames`), camera
textures (`surfaces`) and button buffers (`layers`). Each reported row
groups allocations of one kind. A group is pending while any member is
still in use. Detached heaps belong to the queue, with an empty owner
and the domain `retired`. Ready and waiting heaps are counted separately.
Keeping a report in Eden retains no device handles. Driver memory, shader
objects, descriptors, transient readback and swapchain images are outside
these figures.

### Checkpoint a serial actor

Import `/stdlib/checkpoint` and pass the transition result, including the
reply, to [`checkpoint/retain`](../../../src/foil/stdlib/checkpoint.foil).
`Snapshot` retains a normalized value without sending a message. The
native driver still limits each model to one outstanding request so a
reply always belongs to the pending operation.

```foil
= ;saved=viewport/version (checkpoint/retain[viewport/version] (viewport/changed next.current) next)
; (Send window saved.current.output)
| _ saved.current.state saved.inverse
```

The predicate describes the result. In Terrain Studio the positions
computation produces a vertex bank on open and a patch on a changed
release, height edit or undo. Those transitions move the normalized
result into Enki's nonmoving store. Existing store pages remain shared.
Camera motion, previews, inspection and unchanged edits force the result
locally. Always continue from the returned state so earlier working-heap
values can be collected. This checkpoint lives only for the session.

During a wide commit Foil prepares the exact inverse transition alongside
the new version. Inspection preserves it. Any other intervening input
expires it so a fresh undo preserves the latest camera and material.
Foil marks a restored patch as the inverse of the last publication. The
window can swap the displaced positions out of its existing staging buffer.
The complete restore patch is still available to a reader without that buffer.

### Edit the mounted terrain from Eden

[Terrain Studio](../goo/README.md#terrain-studio) and the standalone editor
use the same sculpt program. For a live session, follow the
[native pairing instructions](../petafab-live/README.md#attach-goobase-or-a-published-workspace)
and launch the paired gallery with `--page studio`. In the Eden REPL, run
each expression on its own line.

```foil
(surface/text "label" (surface/control (surface/open "goo_stage/program") "studio/view"))
(surface/text "value" (surface/control (surface/open "goo_stage/program") "studio/height"))
(surface/invoke (surface/action (surface/open "goo_stage/program") "studio/radius" "input") "64")
(surface/explain (surface/open "goo_stage/program") "/gov/sculpt/positions")
```

Drag a vertex and read the height again. The live height follows the preview.
The positions revision advances on a changed release. After release, edit
the same point and undo the edit through its ordinary controls.

```foil
(surface/invoke (surface/action (surface/open "goo_stage/program") "studio/height" "input") "371")
(surface/invoke (surface/action (surface/open "goo_stage/program") "studio/undo" "activate") "")
```

The last picked point survives release. The active brush subscriptions end
there. While the actor commits a disk, the gallery evaluator continues
serving other controls and the renderer keeps drawing the final preview.
Geometry controls and live dependency reads resume when the window takes
the completed patch. Each model admits one outstanding native request.
With a shared application, the model survives closing its last view.
The [in-process Eden prompt](../goo/README.md#terrain-studio) can read
and edit it directly even without a current view. Application shutdown
joins active callbacks and stops the shared worker pool.

Set `PETAFAB_MESH_TRACE=1` to compare `gui` events with `mesh task=settle`
in monotonic nanoseconds. `start` precedes submission, `settled` marks
mailbox delivery and `ready` includes staging the patch.
The `mesh revision` lines count GPU writes. These times exclude presentation.

### Inspect Terrain memory

Start `extras/mounts/goo/bin/petafab-gallery --eden --page studio --second studio`.
In its attached Eden prompt run

```foil
(memory/residency (memory/capture eden) "terrain")
(memory/profile (memory/capture eden))
(memory/reclaimable (memory/capture eden))
```

Read the generation in the first result. For generation 1, run
`(memory/owners (memory/capture eden) 1)`. This finds the published
owner of the native bank. The generation is the model instance, not a
pin hash. The host row counts the allocated capacity of the position
and index vectors. The device row counts the mesh's range in a shared
buffer heap. Eviction releases that range for reuse. The device returns
the heap when its last range is free. Unused capacity, scratch, window
depth attachments, driver overhead and atlas pages are outside this
inventory. The actor and GC2 have their own counters.

Both windows share the same two banks. Edit one vertex and check that
the revisions advance while the generation and byte counts stay put.
The device can lag a host edit until the next draw. To inspect the last
detach, use `--second catalog` and close the Studio window. A completed
device bank with zero attached views is eligible for eviction. The
application still owns the model and its undo state.

Use these operations individually when the application needs memory.
Byte limits are soft and supplied by the caller.

```foil
(memory/explain eden "terrain")
(shared/edit eden (shared/read eden "terrain") "discard" 0).status
(memory/trim eden "terrain" 1048576)
(memory/relieve eden (memory/capture eden) 0)
```

After a wide stroke, `discard` drops only the prepared inverse.
It returns 204 on release, 304 when the cache is empty and 409 for
a stale snapshot. The geometry actor keeps the undo version, so the
next undo may have to recompute its patch. Trimming the actor's
working heap is a separate turn. A later full GC2 can reclaim the
unreachable shared data.

`memory/relieve` tries to reduce the reported `device` banks to the
given byte limit. It returns the bytes actually released. A single
bank may be larger than the excess. The owner thread checks the
binding, instance, revision, current views and last GPU reader.
It skips busy or stale banks without waiting for the GPU. Reopening
Studio uploads the current host geometry in full. Simulation storage
that holds authoritative GPU state is ineligible. Its retirement
queue still drains through the normal completion path.

The [shared report](../actors/README.md#inspect-memory-from-foil)
contains no GPU handles. A dedicated application wake samples the
existing reader timeline without preparing a frame.

### Inspect a stroke from Eden

The editable terrain uses the [same graph](../../../src/foil/stdlib/derived.foil)
as [Chart and TextView](../goo/README.md). `sculpt/prepare` resolves nine
[Grove slots](sculpt.grove) once. Each session holds a scope and the
typed values. `sculpt/step` sends sparse edits to `derived/run`. Select
with `(4, vertex, radius)` where the radius is 0–64 cells. Preview with
`(1, vertex, height)` and commit with `(2, vertex, height)`. Disk heights
range from 0 to 768 ticks at 1,024 ticks per unit. Each drag sample after
the initial pick publishes only a brush height.

The [scene](sculpt.foil) mounts the position bank as `derived/children`.
Its keys are page ordinals. The ordered view supplies the initial upload,
and a preview looks up the selected page directly. A release or undo
adopts the new bank's existing `bee` while keeping the ordering. It never
copies each page into a second index. [Scene tests](tests.foil) compare
the resulting pins with a full export, including the partial last page.

| Derived slot | Inputs | Result |
| --- | --- | --- |
| `positions` | `geometry` | All pages on open, one position or changed page pins on release or undo |
| `preview` | `selection`, plus `radius`, `geometry` and `brush` while selected | Optional brush parameters |
| `uniforms` | `preview`, `camera`, `material` | Parameters for the per-frame shader root |

With pkg-config, libcurl, uuid and nlohmann_json installed, the native
build supports optional inspection. Start a [private preview](../petafab-live/README.md)
with `extras/mounts/petafab-engine/dev --live gallery`. In a second
terminal give the editor the complete private URL printed by the preview.

```sh
PETAFAB_LIVE='http://127.0.0.1:8775/#live=…' extras/mounts/goo/bin/petafab-sculpt
```

Use the preview's printed Eden attach command in another terminal.

```foil
(surface/discover eden)
(surface/dependencies (surface/open "sculpt/program"))
(surface/explain (surface/open "sculpt/program") "/gov/sculpt/positions")
(surface/explain (surface/open "sculpt/program") "/gov/sculpt/uniforms")
```

After an orbit, expect `camera` in the changed inputs of `uniforms`
and an unchanged `positions` revision. A changed release advances
`geometry` and `positions`. Undo restores the old root with a new
revision. Cancel and an unchanged release clear the override without
writing a position. Inspection describes the last Foil transition and
leaves it intact. It exposes names, edges, revisions and program pins.
The editor accepts no remote edits. The read-only STL viewer is separate.

### Native rendering and measurement

The standalone actor uses [`checkpoint/retain`](../../../src/foil/stdlib/checkpoint.foil)
when opening or publishing changed geometry, including undo. Enki shares
the immutable pages between the state and the reply. Motion and camera
events keep the same committed root.

`--bench` and `--brush` call the [kernel](../goo/host/sculpt/session.hpp)
directly to isolate evaluator costs. The [native profiler](../profiler-view/README.md)
and `PETAFAB_PROFILE=1` also execute synchronously because the evaluator
meter is thread-local. Use an ordinary build with `PETAFAB_MESH_TRACE=1`
to measure the actor, delivery and rendering together.

[Native drawing](../goo/host/sculpt/view.cpp) uses a depth attachment and
one indexed draw. The [Slang vertex shader](../goo/host/sculpt/terrain.slang)
reads the retained position array and a 96-byte per-frame root. Previewing
a disk writes no positions. At squared grid distance `d² < r²`, the
[shader](../goo/host/sculpt/brush.h) and Foil apply the center's signed
height change scaled by `(r² - d²) / r²`. Both round the magnitude to the
nearest tick with ties up, then clamp the result to 0–768.

Releasing a changed disk submits the final lift without the highlight.
The shader applies that lift to the old bank, so the frame can go out as
soon as the button rises, even if the release height differs from the last
motion. The window submits the commit to its actor. The mailbox callback
decodes changed positions while Enki holds the immutable reply. Only the
numeric changes survive the callback. Point edits, unchanged releases and
undo stay synchronous.

SDL continues to handle window events while the actor runs. The next
pick, undo and Eden inspection wait for the committed version. Adjacent
pointer motions coalesce between button edges. The editor defers at most
64 events before leaving further input in SDL. On completion the window
thread consumes the staged changes, waits for the last GPU reader and writes
the changed positions. This handoff needs no second presentation. Closing
detaches the port and drains any active callback before freeing its buffers.

The editor requests mailbox presentation on Wayland. Set
`PETAFAB_PRESENT_MODE=fifo` for the FIFO comparison. With `wayland-client`,
`wayland-scanner` and the viewporter protocol installed, an input-transparent
[Wayland subsurface](../goo/host/sculpt/wayland_layer.hpp) separates Vulkan
damage from SDL's full-window damage. SDL still handles all input.

At the start of a stroke the editor projects eight corners covering the
brush, one extra grid cell for incident triangles and both height limits.
This bounds all changes under the fixed orthographic projection, even if
intermediate presentations are discarded. A swapchain image can be older
than the previous frame. Redraw only this rectangle when the image's
submission age places it within this stroke. Otherwise draw the full mesh.

The first local redraw collects triangles overlapping the rectangle into
a 64 KiB scratch index bank. Keeping other triangles that cross the area
preserves occlusion when the vertex moves down. If the bank fills, draw
from the original index bank with the same restricted render area.
Changes to the view, release, cancel and undo invalidate the stroke.
Without the Wayland protocols the editor uses SDL's surface directly.
Drivers without `VK_KHR_incremental_present` always use full frames.

For a live trace, `PETAFAB_MESH_TRACE=1` logs the pointer position, edit
start and finish, frame-slot availability, swapchain acquisition, submission
and bytes written. After initialization, `positions` counts writes to the
committed bank, `indices` counts temporary stroke indices, and `root`
counts per-frame shader data. `local` indicates a restricted redraw and `count` gives
the number of indices drawn. Timestamps are monotonic nanoseconds on Linux. GPU times
appear on reuse of a completed command pool when the driver and NoGraphicsAPI
support timestamp queries.

For disk releases, match `release`, `edit op=2` and `settled` by `input`.
The first frame after `release` is the visible result. Its `positions`
can be zero because the shader still uses the old bank. `settled` records
the later position writes, the window thread's time from `begin` to
`end`, and the number of deferred events. Use these timestamps to measure
the cost of making the next edit possible independently of visible latency.

To measure presentation, set `PETAFAB_PRESENT_LIBRARY` to the built
[Wayland feedback hook](../goo/scripts/bench-presentation-trace.c) and
`PETAFAB_PRESENT_TRACE` to a fresh JSONL path. Match the last preview before
each submitted `frame` to feedback with the same `seq`. Count earlier
previews in a batch separately from buffers marked `discarded`. Use
`presentNs` after checking the clock and count distinct output sequences.
The editor's `input` timestamp starts at event handling. Measuring delivery
delay also requires a timestamp at the input source.

The benchmark argument is the grid side. `--bench` runs 128, 64, 64 and 128
entries per page with fresh sessions. Each timed call includes the compiled
Foil transition and normalized reply. Open includes bundle verification,
generation, validation, ordered export, the snapshot and heap resizing.
GPU work, presentation and durable storage are outside these timings.
Set `PL_CODE_STATS=1` to check the packaged P6 entry.

Each session measures 1,024 preview and commit pairs after 64 warmups.
The p50 and p95 exclude warmups. The maxima and `over_240Hz` include
all 1,088 pairs. A pair sums the two calls for the same edit, excluding
the benchmark's checks. A sum over 4.167 ms exceeds one 240 Hz refresh.
Each session then measures 2,048 samples on one selected vertex, cancels
the stroke and measures 2,048 orbit steps. Both loops reject any position
upload or page export. These timings cover CPU preparation. Use the
presentation trace above to measure visible frames.

`--brush` uses 64-entry pages and sweeps the interactive radii plus 20,
24 and 28 cells. Each size runs 2,048 preview samples, eight warmups and
64 measured center strokes with a 384-tick lift and undo. Warmups include
the four corners, lowering and the upper height limit. Each release checks
every height against the shared Slang/C++ formula and each undo checks
the initial mesh. Release and undo timings include reading the changed
pages. They exclude the full-mesh checks, GPU upload and presentation.

If opening a large mesh slows down, time `pl_gc_reserve_slow` and compare
live cells with heap capacity after each collection. Repeatedly copying a
nearly full heap can dominate generation. The [native Linux build](../goo/host/session.nix)
grows the heap when the pending allocation would leave less than half the
live set free. Forcing each finished page in Foil bounds the lifetime of
temporary values from the generator.

## Verify

```sh
FOIL_MOUNT=geometry extras/mounts/goo/wasm/compile-pin --test geometry/tests
extras/mounts/petafab-engine/check unit foil
```
