# Retained outlines

## Available today

The [Goo renderer](../goo/README.md#native-shaped-text) has two ways to
paint shaped lines. Both use the same glyph IDs, positions, grapheme stops and
selection spans. The default Slug path reads quadratic outlines from
FreeType, converts straight edges to
quadratics and builds horizontal and vertical bands. Slang evaluates coverage
inside the existing quad pass. The implementation adapts [Eric Lengyel's
reference shaders](https://github.com/EricLengyel/Slug).

The native window owns a bounded text cache. The curve store is append-only
for that window. The current limits are 1,024 glyph records, 512 curves per
outline and 131,072 curve entries across bands. Each axis has eight bands.
Instances reuse the same outline at different sizes. Unsupported cubic and
even-odd outlines and capacity misses use bitmap glyphs. Pointers stay valid
until the device drains.

The WASM gallery uses the same solver by default. Set `?text=bitmap` in the
browser or `PETAFAB_TEXT_RENDERER=bitmap` on native to compare atlas rendering.
Material glyphs use the same outline coverage as ordinary text. WebGPU and
WebGL 2 fetch band offsets and quadratic points from a 1,024 × 512
RGBA32UI texture. Each band uses one texel and each curve two texels.
The [browser adapter](../goo/wasm/paths.h) appends only the new ranges
before drawing. Changing the size of a cached glyph needs no curve upload.
This option applies to the Goo gallery. The separate stage drivers keep
their own stroke paths.

## Geometry in Shrine and PLAN

The [geometry mount](../geometry/README.md) represents closed contours and
indexed meshes in Foil. A shape references separate pins for points and
connectivity. The [stage adapter](geometry.foil) prepares contours for the
existing browser and SDL stroke command.

## Pinned icon and glyph

With the sibling NoGraphicsAPI `build-goo` configured for native shaped
text, run this from the Shrine root on Wayland.

```sh
PETAFAB_PATH_TRACE=1 extras/mounts/goo/bin/petafab-spark
```

[Foil](../geometry/spark.foil) pins the spark and samples its scale at
240 Hz. The [window driver](../goo/host/spark.cpp) opens the compiled
bundle once, reads both contour pins and closes the store. The renderer
publishes the icon and FreeType glyph to the same append-only band store.
One root points to the bands and two quads under a shared clip. Animation
follows the display refresh and samples elapsed time.

The trace should keep `draws=1 instances=2 published=2` and a constant
`curves` count. Each `band@size` pair shows the first band and current
scale in pixels. Only the icon size changes. `transfers` counts texture
copies. Path writes use mapped memory, so check both store counters too.
This demo retains one unit-square outline per window.

## Indexed meshes

The [native sculpt example](../geometry/README.md#sculpt-an-indexed-mesh)
uses separate pinned point and triangle banks. Its Slang shader consumes
typed positions and a transform. A preview changes the frame root and
leaves the shared mesh untouched until release.

## Generalizing to more shapes

Extend [typecase/prepare and typecase/span](letters.foil) to reference a
shape from a run. A filled icon or chart marker can use the same shape.
The consumer chooses a fill rule. Keep hit testing and text layout independent.

| Value | Owner | Contents |
| --- | --- | --- |
| Geometry | Foil or a font importer | Local units, points and closed contours of lines and quadratic segments |
| Run | Foil or a text shaper | Outline references, local offsets and, for text, source clusters and caret stops |
| Instance | Foil | Run reference, range, transform, clip, ink and opacity |
| Device allocation | Petafab | Compiled bands, device-local handle and last submission using that allocation |

Reuse the geometry root across instances. A normalized font outline can
be shared across sizes. For a variable font, include the font content,
collection index, variation coordinates and glyph ID when looking up the
outline. A shaped line additionally depends on source text, direction, size,
fallback choices and shaping features.

At first use, resolve a pin on the current device. Validate the geometry once,
compile its bands and retain the allocation by pin identity and compiler
version. Subsequent frames send instance changes through the existing paint
list. Device addresses belong only to the renderer. Recreate allocations from
pins after device loss. If eviction is added, retire the allocation only after
the submission timeline passes its last use.

For example, a thousand identical chart markers can share one outline. Scrolling
changes the containing transform. Hover changes one instance's ink. Replacing
the marker changes the outline reference. Editing Arabic text takes a different
path through the same data model. Reshape the affected line to preserve joining
and bidi context, then reuse any outlines that still match.

Reflection can expose the outline identity, bounds, instance count and backend
costs alongside the [existing interaction policy](reflection.foil). Keep
private drafts and transient IME text local. The editor binding retains
authority over selection and edits regardless of which renderer paints it.
