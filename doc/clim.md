# CLIM — Generalised Output Streams

## 0. Purpose

CLIM is Shrine's spatial presentation and interaction system.

A view is a window onto a lazy, persistent, spatially embedded zipper of typed presentations. A generalised typewriter realises portions of that zipper according to demand.

Layout, rendering and interaction are projections of the same computation. The amount of work required to observe a namespace should principally depend on the complexity of the observed neighbourhood, rather than the size of the namespace.

### 0.1. Invalidation domains

The architecture distinguishes five independent domains of change:

| Change | Invalidates |
|---|---|
| Content | Dependent source and fitted records |
| Layout context | Dependent fits |
| Spatial placement | Transforms, except where fit validity fails |
| GPU residency | Resource allocations and bindings |
| Camera | Projection and visibility |

An operation must not invalidate a computation or resource that does not depend on it.

In particular:

- Scrolling does not imply refitting.
- Refitting does not imply reconstructing unchanged drawings.
- Changing placement does not imply uploading geometry.
- Changing GPU residency does not imply evaluating source content.
- Interaction does not imply recomputing layout.

### 0.2. Laziness invariant

No operation may require the complete realisation of a potentially unbounded stream.

Normal-form-forcing operations, including structural equality, hashing, pinning and serialisation, must not be applied indiscriminately to values containing lazy spines.

All identities and cache keys must be finite and independently evaluable.

---

## 1. Architecture

```text
             Goo / Application
                     │
               Content Zipper
                     │
                     ▼
     Region ────► Fitter ◄──── Layout Context
                     │
                     ▼
               Output Zipper
                     │
                Embedding
                     │
             Positioned Records
                ╱         ╲
               ▼           ▼
          GPU Scopes    Interaction
               │
          GPU Residency
               │
          Metal Renderer
```

The content zipper describes what is presented.

The fitter determines intrinsic placement and produces output records.

The embedding determines spatial placement.

The renderer manages physical resources and projection.

The interaction system consumes the same positioned records used for rendering.

Each layer may be independently cached, evaluated and invalidated.

---

## 2. Panes and views

A **pane** arranges and embeds views.

A **view** fits a content stream into a supplied local flow region.

Panes establish:

- Local coordinate frames.
- Flow regions.
- Clipping and layering.
- View placement.
- Spatial and camera transformations.
- Relationships between views.

A view determines its occupied extent through stream evaluation. It does not negotiate arbitrary constraints with neighbouring views.

Ordinary rectangular views have a supplied cross-section, generally a fixed width, and a content-determined longitudinal extent.

A pane may arrange views in two or three dimensions.

A view may contain nested views as stream elements, provided their extent or an admissible extent estimate can be obtained under the supplied layout context.

Sticky headers, drawers, composers and window chrome are independently placed views. They are not special cases in the stream evaluator.

A general-purpose constraint solver is not required for ordinary document layout.

---

## 3. Stream representation

### 3.1. Lazy zipper

The fundamental stream interface is a lazy zipper.

```haskell
Zipper a = {
    before : Lazy (Spine a)
    focus  : a
    after  : Lazy (Spine a)
}

Spine a =
    End
  | Cons a (Lazy (Spine a))
```

The preceding spine is ordered nearest-first.

The representation must support:

- Independent evaluation in either direction.
- Persistent snapshots and structural sharing.
- Finite and unbounded streams.
- Partially realised streams.
- Opening a stream at an arbitrary addressable content anchor.

The zipper need not expose a privileged beginning, a total element count or a total physical extent.

These types describe the semantic interface. Persistent tree cursors, namespace iterators and specialised stream producers may implement it directly.

A namespace-backed zipper should not materialise an intermediate list of namespace children.

### 3.2. Content and output

Two distinct zipper structures exist:

```haskell
Content = Zipper StreamElement
Output  = Zipper OutputRecord
```

The output zipper is lazily derived from the content zipper under a layout context.

Content is independent of viewport geometry.

Output depends on intrinsic layout parameters, but not on ordinary scrolling or camera position.

The correspondence between content elements and output records need not be one-to-one. A content element may produce multiple records, and a record may represent multiple content elements.

Streams may contain nested streams. Nesting permits independent fitting, navigation, caching and presentation scopes at different granularities.

### 3.3. Identity

The system distinguishes:

```haskell
ContentId = finite source identity
RecordId  = stable presentation occurrence identity
DrawingId = finite drawing pin identity

FitKey = {
    content : ContentId
    context : LayoutKey
}
```

A content identity may describe a finite computation recipe:

```text
[producer_law_pin, source_version, arguments]
```

The recipe must include all dependencies required to identify the produced content.

It must not require evaluating the produced stream.

Record identity distinguishes presentation occurrences, including occurrences of identical content.

Drawing identity identifies reusable visual geometry. Distinct records and presentations may share a drawing.

No identity comparison may traverse an output zipper or force unrealised descendants.

---

## 4. The generalised typewriter

### 4.1. Cursor

The fitter maintains an intrinsic cursor and the accumulated extent of open layout groups.

The cursor operates over an ordered hierarchy of layout ranks.

```haskell
Cursor = {
    positions : Row Scalar
    envelopes : Row Extent
}
```

The concrete cursor may be specialised for common cases.

### 4.2. Operations

The fundamental operations are:

```text
emit(object)
advance(rank, distance)
break(rank)
```

`emit` places a measured object at the cursor, advances the primary cursor and updates occupied extents.

`advance` moves the cursor at the specified rank.

`break(k)` closes subordinate layout groups, advances the cursor at rank `k` and resets subordinate cursor state according to the flow region.

For ordinary text:

```text
emit(glyph_run)
advance(0, spacing)
break(1)                 // next line
break(2)                 // next column or page
```

The fitter may insert breaks automatically when an object cannot be placed at the current cursor.

### 4.3. Layout rank

Layout rank is independent of spatial dimension.

Examples:

```text
rank 0    inline objects
rank 1    lines
rank 2    columns
rank 3    pages
```

All four ranks may be embedded in a two-dimensional surface.

Conversely, a single-rank stream may be embedded along a three-dimensional curve.

Higher ranks express hierarchical progression through content, not necessarily additional Cartesian axes.

### 4.4. Composition

Streams are constructed using ordinary Foil laws and combinators.

A separate reified document instruction language is not required.

Formatting combinators may introduce local buffering, nested streams, presentation scopes and synchronisation boundaries.

An optimising fitter may introduce its own finite intermediate representation where useful.

---

## 5. Flow regions

### 5.1. Region interface

A flow region describes the admissible positions of objects in intrinsic layout space.

For two-dimensional flow:

```haskell
Span = {
    start : Scalar
    end   : Scalar
}

Observation a = {
    result   : a
    validity : PositionDomain
}

Region = {
    spans : (Position, Extent)
         -> Observation (Row Span)

    next  : (Position, Extent)
         -> Observation (Maybe Position)
}
```

`spans` returns ordered primary-axis intervals available throughout the requested cross-axis extent.

`next` returns the next candidate position at which placement can be attempted.

The fitter does not need to understand the geometry producing these results.

An ordinary rectangular region is the degenerate case:

```text
spans(y, h) = [(0, width)]
```

Regions may describe polygons, exclusions, disconnected intervals, curved boundaries and other non-rectangular spaces.

Independent content streams may occupy different regions of the same surface.

### 5.2. Placement

The fitter attempts placement in the current interval.

When placement is impossible, it may:

1. Advance to another interval in the current layout group.
2. Close the group and advance to a subsequent candidate position.
3. Apply an explicit overflow policy.

Every placement attempt must consume content, advance to a strictly subsequent candidate or terminate.

The fitter must not enter a nonproductive loop when an object cannot fit.

Changes in line height may invalidate previously attempted placement. A fitter may buffer and refit the current line before committing it.

### 5.3. Translation validity

Each region observation supplies a conservative domain within which its result remains valid under translation.

Validity is expressed relative to the placement of the observation. Position-valued results must be interpreted in the corresponding translated frame.

A fitted block accumulates the validity of every region observation that influenced its construction, including calls to `next`.

For observations made at relative positions `dᵢ` with validity domains `Dᵢ`, the block's permissible origins are:

```text
validity = intersection(Dᵢ - dᵢ)
```

A block may be translated without refitting when its new origin lies within this domain and its other layout dependencies remain unchanged.

Validity certificates must be sound but need not be maximally permissive.

Typical cases:

| Region | Translation validity |
|---|---|
| Unbounded rectangular flow | All longitudinal positions |
| Piecewise rectangular flow | Interval or union of intervals |
| Continuously varying boundary | Possibly only the original position |

A region without a useful invariance analysis may conservatively return a singleton domain.

No prediction of the final fitted extent is required to construct the cache key.

---

## 6. Spatial embedding

Intrinsic layout is independent of spatial embedding.

```haskell
Embedding = {
    locate : Cursor -> Position
    orient : Cursor -> Frame
}
```

The embedding places intrinsic layout coordinates into the surrounding spatial frame.

It may produce:

- Planar placement.
- Rotated local frames.
- Radial or curved arrangements.
- Three-dimensional surfaces.
- Rigid or billboarded presentations.
- Nested spatial frames.

A differentiable chart and its Jacobian constitute one possible implementation, not a required representation.

Intrinsic distances and admissible extents are determined by the layout context. Embedding must not silently change the meaning of those distances.

Projection from world coordinates into screen coordinates is a separate operation.

Changing an embedding or projection does not require refitting unless it changes an intrinsic layout dependency.

Hit-testing operates against actual positioned geometry. Embeddings need not be globally invertible or injective.

Three-dimensional hit-testing must respect clipping, depth and the renderer's visibility semantics.

---

## 7. Bidirectional realisation

### 7.1. Demand

A view maintains a stable content anchor.

The viewport demands sufficient output on either side of that anchor to cover its visible region and any configured prefetch margin.

Unobserved portions of the stream remain unrealised.

Previously fitted output can be traversed in either direction.

### 7.2. Synchronisation boundaries

Fitting is not generally reversible.

In particular, fitting a sequence of words backwards does not necessarily reproduce its forward line breaks.

Streams therefore expose synchronisation boundaries at which sufficient layout state is reset or recoverable to permit independent fitting.

Examples include:

- Paragraphs.
- Messages.
- Explicit layout blocks.
- Independently fitted views.
- Pages with recoverable entry contexts.

To realise a preceding block:

```text
locate preceding synchronisation boundary
recover entry layout context
fit block forwards in local coordinates
position block relative to existing output
extend output zipper backwards
```

A boundary permits independent fitting only when its entry context is available without evaluating an unacceptable amount of preceding content.

Position-dependent regions may require explicit placements, checkpoints or additional layout summaries.

Arbitrary regions are not guaranteed to support efficient backward fitting.

### 7.3. Semantic anchors

```haskell
ScrollAnchor = {
    content : ContentId
    local   : LocalOffset
}
```

Where content can occur more than once, the anchor also identifies its occurrence.

A view preserves its content anchor across edits, resizing and changes in layout context wherever that anchor remains valid.

Views may expose semantic correspondence functions:

```haskell
correspond :
    SourceAnchor -> Maybe TargetAnchor
```

This permits synchronised scrolling between related streams without measuring their total physical extent.

Correspondence may be partial, many-to-one or non-order-preserving.

Talmud commentary drawers, for example, synchronise to passage anchors rather than proportional document heights.

### 7.4. Extent knowledge

The total extent of a stream is represented explicitly:

```haskell
Extent =
    Exact Scalar
  | Estimated Scalar
  | Unknown
  | Unbounded
```

Finite collections may expose estimated extents without fitting their complete contents.

Scrollbars and seeking interfaces must distinguish exact from estimated extent information.

Streams with unknown or unbounded extent need not expose conventional proportional scrollbars.

---

## 8. Output records

### 8.1. Record structure

An output record is the authoritative result of fitting a content element or substream.

```haskell
OutputRecord = {
    identity      : RecordId
    source        : ContentReference

    extent        : Extent
    self_bounds   : Maybe Bounds
    self_drawing  : Maybe (Pinned Drawing)

    presentations : PresentationIndex
    children      : Lazy OutputZipper
}
```

Records use local coordinates.

Their placement relative to adjacent records is maintained externally.

An internal record's drawing contains only its own geometry, such as backgrounds, borders and rules. Descendant geometry resides in descendant records.

A structural or semantic record need not own any drawing.

Constructing a parent record must not require traversing or merging its descendant drawings.

### 8.2. Bounds

Self-bounds describe a record's own geometry.

Aggregate bounds may be maintained for finite realised subtrees or derived from independently available summaries.

Computing aggregate bounds must not force unrealised descendants.

The complete bounds of an unbounded stream need not exist.

Bounds and occupied extents are accumulated during fitting rather than recovered through recursive walks of the drawing tree.

### 8.3. Presentations

Presentations associate rendered geometry with typed Shrine objects.

Presentation scopes may nest and may span multiple output records.

A presentation describes the semantic object being observed independently of how its geometry is stored or shared.

Distinct presentations may reference identical drawing pins.

The existing CLIM presentation and translation protocols should operate over these records.

### 8.4. Interaction

Rendering, hit-testing, selection and semantic interaction consume the same fitted and positioned records.

Interaction must not rerun layout.

Hit-testing must respect the actual geometry, transforms, clipping and ordering used for rendering.

Where multiple presentations overlap, their precedence must be explicitly determined.

---

## 9. Incremental fitting

### 9.1. Fit cache

Fitted output may be cached by finite content and context identities.

```haskell
FitCache :
    FitKey -> FittedBlock

FittedBlock = {
    output   : OutputRecord
    validity : PositionDomain
}
```

A cache may retain multiple fitted variants for different validity domains or entry contexts.

The layout key includes every finite dependency affecting intrinsic fitting, including where relevant:

- Region identity and version.
- Available intrinsic dimensions.
- Font and shaping parameters.
- Formatting policy.
- Entry cursor state.
- Layout-affecting content dependencies.

Absolute position is excluded where translation validity establishes that it is irrelevant.

Camera position and ordinary scrolling are excluded.

Cache lookup first identifies candidate fits by their finite dependencies and then validates their applicability at the requested placement.

Raw lazy spines and arbitrary unevaluated closures must never be used as structural cache keys.

### 9.2. Cursor effects

Substreams may expose independently evaluable cursor effects:

```haskell
Effect = Cursor -> Cursor
```

Composition satisfies:

```text
effect(A ++ B) = effect(B) ∘ effect(A)
```

For independently fitted vertical blocks, this reduces to additive extents:

```text
effect(block) = advance_y(block.height)
```

Compact cursor effects permit seeking, positioning and skipping substreams without forcing their drawings.

Arbitrary cursor effects are not assumed to possess compact or cheaply computable representations.

### 9.3. Extent index

An optional measured tree may accelerate navigation through a zipper.

It may maintain:

```text
element counts
measured extents
estimated extents
aggregate cursor effects
```

The index should support efficient prefix queries, locating positions and updating measurements.

It must support estimated or compressed representations of unrealised finite collections.

The existing `clim_extents/tree` is an appropriate implementation for additive one-dimensional extents.

The extent index is an acceleration structure, not the fundamental stream abstraction.

### 9.4. Edit propagation

An edit invalidates the affected content and fitting computations.

Changes propagate until the remaining content and relevant layout dependencies agree with a reusable fitted continuation.

Independently fitted records whose placement changes but whose intrinsic layout remains valid must not be refitted.

Unchanged records retain their drawing pins and presentation identities.

For example:

```text
Before:  A ─ B ─ C ─ D
After:   A ─ B′ ───── C ─ D
```

If `B′` is taller than `B`, the placement of `C` and `D` changes. Their drawings do not.

---

## 10. GPU residency and rendering

### 10.1. Independent lifetimes

The renderer distinguishes:

```text
Source content
    Fitted output
        GPU-resident geometry
            Visible geometry
```

Each layer has an independent lifetime and eviction policy.

Realising an output record does not necessarily upload it.

Making a record invisible does not necessarily evict it.

Evicting GPU geometry does not necessarily discard its fitted output.

### 10.2. Residency interface

The renderer provides the semantic equivalents of:

```haskell
admit   : DrawingId -> DrawingHandle
release : DrawingHandle -> ()

place   : ScopeId -> DrawingHandle -> Placement
hide    : ScopeId -> ()

compact : ()
```

These operations may be batched.

Admitting or evicting one drawing must not ordinarily relocate or re-upload unrelated resident drawings.

Draw order is independent of allocation order and scope-slot order.

GPU scope identity must not depend on the index of a scope in the currently visible scope array.

### 10.3. Drawing allocations and scope slots

```haskell
DrawingAllocation = {
    drawing    : DrawingId
    primitives : ArenaRange
    references : Nat
}

ScopeSlot = {
    drawing   : DrawingHandle
    transform : Transform
    clip      : Clip
    visible   : Bool
}
```

Drawing allocations own primitive data.

Scope slots describe occurrences of resident drawings in the scene.

Multiple scope slots may reference the same drawing allocation.

Changing a presentation's identity or semantic payload does not require duplicating its visual geometry.

GPU identity checks compare finite drawing identities, stable scope identities and relevant finite resource parameters. They must never structurally compare output records.

### 10.4. Single-heap arena

The initial Metal implementation uses one persistent GPU heap with suballocated regions:

```text
GpuHeap
│
├── Scope slot pool
│     Stable slot allocation
│
├── Shift table
│     float4(sx, sy, tx, ty)
│
├── Mutable instance table
│     Draw order and baseInstance ranges
│
├── Shared glyph outline atlas
│     Deduplicated glyph blobs
│
└── Primitive block pool
      Variable-sized free-list allocations
```

The implementation retains compatibility with the existing root-relative shader offset representation.

Primitive allocations and glyph offsets remain stable during ordinary admission and eviction.

Scope slots are allocated independently of drawing allocations.

The instance table refers to resident primitive blocks and scope slots in the required drawing order.

Existing hardware scope scaling and translation are exposed rather than baked into pinned geometry.

The single-heap design avoids allocating a `GpuHeap` per drawing or scope.

### 10.5. Synchronisation

GPU resource lifetimes must account for in-flight submissions.

Allocations transition through:

```text
live → retired → reusable
```

A retired allocation becomes reusable only when no incomplete GPU submission can reference it.

This applies to primitive blocks, glyph data, scope slots and any mutable tables consumed by shaders.

Mutable per-frame state must use appropriate synchronisation, frame-local buffering or an equivalent mechanism.

Resource reuse must not require a synchronous GPU stall during ordinary scrolling.

### 10.6. Residency policy

GPU residency is bounded independently of total stream length.

The renderer may maintain a buffered resident neighbourhood larger than the visible viewport.

Prefetching and eviction may use hysteresis to avoid unnecessary resource churn.

These are policy optimisations over incremental residency, not substitutes for it.

Admission work should be distributed or amortised where necessary to preserve frame latency.

### 10.7. Arena maintenance

Ordinary drawing admission does not relocate existing allocations.

The glyph atlas may initially be append-only, with admission uploading only previously unseen glyph blobs.

Compaction, atlas reclamation and heap replacement are explicit maintenance operations.

Maintenance must preserve live references and respect incomplete GPU submissions.

The renderer must define behaviour when its residency budget, scope-slot pool or addressable arena is exhausted.

The existing `uint32` root-relative offset representation limits an individual arena's addressable range to 4 GiB.

No permanent assumption of unreclaimable storage is part of the rendering ABI.

### 10.8. Lowering

Realised records lower into existing `medium/pinned` drawings and `clim_render/gpu_scope` structures.

GPU band boundaries are a lowering policy. They need not coincide with content elements, presentation boundaries or layout ranks.

Aggregation occurs only over bounded realised neighbourhoods. It must not force an entire parent stream.

The renderer preserves:

- Stable drawing allocation identity.
- External transforms, clipping and visibility.
- Draw-call coalescing.
- Shared glyph data.
- Culling before expensive geometry encoding.
- Independent camera and animation updates.

---

## 11. Typography

Typography is an authoritative part of fitting.

The text engine provides the following conceptual stages:

```text
Text analysis
      ↓
Shaped runs and cluster advances
      ↓
Legal break opportunities
      ↓
Line fitting
      ↓
Boundary-sensitive reshaping
      ↓
Measured output records
```

Drawing placement, line extents, caret positions, selection and hit-testing derive from the same measured text.

The text engine supports actual font metrics, bidirectional text, font fallback, grapheme boundaries and ligature carets.

Logical content order remains distinct from visual glyph order.

Changing the flow direction or coordinate basis is not a substitute for bidirectional text analysis.

Text shaping and paragraph fitting may be cached independently.

Candidate line breaks should be located using reusable shaping results and accumulated advances rather than repeatedly reshaping complete prefixes.

Boundary-sensitive shaping must be validated where line breaks change contextual shaping.

Binary search over independently shaped prefix widths is permitted only where its required monotonicity property holds.

Greedy fitting is the default.

More sophisticated paragraph optimisation may be introduced locally without changing the stream abstraction.

---

## 12. Implementation sequence

### M1 — Unified measured output

Introduce the authoritative output record and migrate rendering and interaction onto it.

- Separate self-drawing from descendant geometry.
- Remove layout recomputation from hit-testing.
- Introduce finite record and drawing identities.
- Expose existing hardware scope scaling.
- Provide a fast rectangular quad primitive.
- Use measured text extents rather than character-count estimates.

**Completion criterion:** rendering and interaction agree because they consume the same fitted records.

### M2 — Rectangular typewriter

Implement the ordinary two-rank typewriter and rectangular flow region.

- Replace bespoke cursor accumulation in live Goo views.
- Consolidate the existing HarfBuzz and ICU text facilities.
- Introduce presentation and formatting combinators.
- Establish independently fitted block boundaries.
- Establish finite layout keys.

**Completion criterion:** ordinary documents, chat feeds and nested presentations require no bespoke layout loops.

### M3 — Lazy bidirectional streams

Introduce the content and output zipper interfaces.

- Back namespace streams with persistent tree cursors.
- Implement viewport-driven realisation in both directions.
- Preserve stable content anchors.
- Introduce independent GPU drawing residency and scope-slot allocation.
- Implement safe GPU resource retirement.
- Introduce buffered realisation and residency hysteresis.

**Completion criterion:** arbitrarily large streams can be opened at addressable anchors and traversed without full realisation or unbounded GPU memory growth.

### M4 — Incremental fitting

Introduce reusable fitted blocks and extent summaries.

- Wire in the existing extent tree.
- Implement region validity certificates for rectangular flow.
- Reuse unaffected fitted continuations.
- Preserve drawing identities across placement changes.
- Expose semantic scroll correspondence.

**Completion criterion:** local edits do not invalidate unrelated fits or drawing allocations.

### M5 — Non-rectangular regions

Generalise the region interface.

- Variable-width regions.
- Multiple available spans.
- Explicit exclusions.
- Piecewise translation validity.
- Independent streams sharing a surface.

**Completion criterion:** a Vilna Talmud folio can be described through independent commentary streams and flow regions, without bespoke application-level line placement.

### M6 — Spatial embeddings

Introduce general spatial placement and nested frames.

- Curved and radial streams.
- Perspective and three-dimensional views.
- Independent camera transformations.
- Geometry-consistent spatial interaction.

**Completion criterion:** changing camera position or spatial placement does not reconstruct unchanged intrinsic layout or drawing data.

### M7 — Higher-rank formatting

Introduce higher-rank formatting combinators and specialised fitters.

- Columns.
- Pagination.
- Hierarchical layout groups.
- Depth-oriented streams.
- Optional optimising paragraph fitters.

**Completion criterion:** higher-rank formatting composes with the existing zipper, region and presentation interfaces without introducing a separate layout architecture.

---

## 13. Acceptance criteria

The following properties must be exercised by executable tests and, where relevant, GPU instrumentation.

| Test | Required behaviour |
|---|---|
| Large-stream opening | Open a million-message collection at an indexed anchor without traversing its preceding contents. |
| Lazy identity | Compare finite identities associated with an infinite stream without forcing either spine. |
| GPU boundary crossing | Admit newly visible bands without re-uploading unrelated resident drawings. |
| Edit locality | Insert content above the viewport while preserving the current anchor and unaffected drawing pins. |
| Rectangular translation | Move an independently fitted block longitudinally without refitting. |
| Region invalidation | Move a block across a region boundary that changes its fitting observations and invalidate the cached fit. |
| Semantic scrolling | Synchronise corresponding passages without measuring either complete stream. |
| Authoritative interaction | Hit-test a mixed-direction paragraph without recomputing layout. |
| GPU structural sharing | Present identical drawings through distinct scopes using a shared primitive allocation. |
| GPU resource retirement | Rapidly admit and evict scopes without overwriting resources referenced by incomplete submissions. |
| Bounded residency | Traverse an unbounded stream without unbounded growth in GPU residency. |

Additional correctness tests must cover backward fitting, oversized elements, empty flow regions, variable line heights, nested presentations, unknown extents and overlapping spatial geometry.

Performance tests must distinguish:

```text
source elements forced
records fitted
drawings constructed
geometry bytes uploaded
GPU allocations relocated
glyph blobs admitted
draw calls issued
CPU frame time
GPU frame time
```

A steady-state frame benchmark alone is insufficient. Tests must include cold opening, rapid scrolling, admission and eviction boundaries, edits and resizing.

The existing 60–120fps rendering path must be preserved under comparable workloads. At 120Hz, the complete frame budget is approximately 8.33ms.

---

## 14. Non-goals

The initial architecture does not require:

- A general-purpose constraint layout solver.
- A mandatory reified document IR.
- Complete stream realisation.
- Globally invertible spatial embeddings.
- Reversible paragraph fitting.
- Optimal region validity analysis.
- Compact summaries for arbitrary cursor effects.
- Global Knuth–Plass optimisation.
- General manifold calculus.
- A GPU heap per drawing.
- Automatic compaction on ordinary scope changes.

These facilities may be introduced where concrete applications require them, provided they preserve the preceding invariants.

---

## 15. Codebase migration notes

The current implementation should be migrated rather than replaced wholesale.

Retain and adapt:

| Existing component | Role |
|---|---|
| `medium.foil` | Pure drawing representation and pinned geometry |
| `records.foil` | Output records, extent indexing |
| `protocol.foil` | Typed presentations and translators |
| `text.foil` | Text analysis, shaping and typography |
| `render.foil` | GPU lowering and residency |
| `medium.metal` | Existing shader representation |
| `desktop/render.foil` | Pane composition and scene management |
| `desktop/actions.foil` | Interaction over authoritative positioned records |

Retire redundant live layout paths once their replacements are established.

During M1–M2:

- Replace heuristic line-height estimation and truncation.
- Remove the `window_layout(..., ./none)` interaction path.
- Replace vector-path encoding of ordinary filled rectangles with the fast quad primitive.
- Reconcile linear and sRGB colour handling.
- Correct presentation hit precedence in mobile Talmud.
- Avoid unbounded rational denominator growth in animation.
- Consolidate duplicated glyph-atlas packing.
- Cull invisible geometry before expensive path encoding.

During M3, replace the renderer's positional scope-array identity assumptions with stable scope slots and independent drawing allocations.

The current Metal bridge reportedly limits live GPU heaps to 64 per device. The single-heap arena is designed around that constraint and the existing root-relative shader offsets.

Before implementing the allocator, verify the bridge's actual buffer-update, GPU completion and synchronisation semantics. The specification does not assume that unsynchronised writes into resident buffers are safe.

---

**Core invariant:** observing, navigating, editing or moving one neighbourhood of a namespace must not unnecessarily evaluate, refit, reconstruct or re-upload another neighbourhood.
