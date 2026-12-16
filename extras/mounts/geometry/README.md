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
`.check/goo-sculpt`). A window keeps four mesh slots. Replacing a slot waits
for its last submission and never evicts a mesh from the current frame.
The browser uploads a selected pack on first use. Both paths retain the
geometry while pose and material change, and clear depth between models.

## Sculpt an indexed mesh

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

On open, the [native session](../goo/host/sculpt/session.hpp) calls
[`goo_run_snapshot`](../goo/host/plan.c) once. Enki copies the normalized
state and reply together into its non-moving store region, preserving
shared pages. This in-memory snapshot neither hashes nor publishes a root.
The moving collector can then skip the initial mesh. Changed pages, tree
paths and undo data still live in the edit heap, so its live size can
increase as a stroke touches more of the mesh.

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
motion. A single worker takes exclusive ownership of the Enki session for
the Foil commit and decodes the changed pages. Point edits, unchanged
releases and undo stay synchronous.

SDL continues to handle window events while the worker runs. The next
pick, undo and Eden inspection wait for the committed version. Adjacent
pointer motions coalesce between button edges. The editor defers at most
64 events before leaving further input in SDL. On completion the window
thread consumes the reply before calling Enki again, waits for the last GPU
reader and writes the changed positions. This handoff needs no second
presentation. Closing joins the worker before releasing the session.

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
