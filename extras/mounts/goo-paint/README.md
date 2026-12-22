# Goo paint

The shared Foil paint records live in [paint.foil](paint.foil). This mount owns the existing logical module `goo_app/petafab_paint`. Both [Goo](../goo/README.md) and [Petafab engine](../petafab-engine/README.md) depend on it. A stage can now load without publishing the full component catalog.

[Surface layers](surface.foil) share Goo bounds across input and rendering.
`surface/program[s]` keeps typed state per mounted view. Its output is a row
of packed layers. For input, an empty row leaves the previous projection
in place and passes the gesture to the parent. [The loupe](loupe.foil)
demonstrates independent controls over one live texture. See the
[device check](../geometry/README.md#composite-a-camera-texture).

## Mesh viewports

Import `goo_app/viewport` to place a [packed mesh](../geometry/README.md#embed-an-stl-in-a-goo-scene)
in a Goo prepared scene. This requires a mesh-capable renderer such as
Goobase's native or browser driver. Use a stable mesh key for all views.
Each view chooses its own bounds, camera, finish and optional drag target.

```foil
= view (goo_paint/bounds 8 4 480 300)
  pose (goo_viewport/camera 852 10 1710 0)
  clay (goo_viewport/material "#87422b" 0)
[(goo_viewport/model "figure" "bunny" view pose clay)
 (goo_viewport/drag "turn" "Turn the rabbit" view ./true)]
```

Yaw uses thousandths of a turn, pitch uses degrees, and 1000 gives unit
scale. Set the last camera argument to milliseconds per revolution for
continuous spin. Film ranges from 0 to 1000. [Field Journal](../goo/journal.foil)
and [Market](../goo/market.foil) use the same keyboard and drag handling.
For an actor-owned mesh, [Terrain Studio](../goo/studio.foil) sends
`goo_viewport/request` from its effects and draws `goo_viewport/live`
with the same binding.

## Paint effects

Choose the input before choosing a shader.

| Input | Reuse | Example |
| --- | --- | --- |
| Bounds, color stops and phase | A local brush on a fill, outline or glyph | [Aurora](aurora.foil) |
| A shared parameter block | [Grove fields and reflected Slang members](../render/parameters.foil) | [Bunny inspectors](../render/README.md#one-grove-scene-two-native-windows-and-shrine-ui) |
| Another pass's output | [Named images and parameter paths](../render/passes.foil) | [Liquid glass](../render/README.md#liquid-glass-studio) |

The last two examples use the native render mount. A local brush needs
no offscreen image. A sampled image needs a producer and a lifetime.

Import `goo_app/effects`. A ramp has three RGB stops. The middle position
uses thousandths, angles are clockwise degrees, and a zero period is static.
Paint coordinates follow the final bounds. Apply the same ramp to an input
with `goo_fx/ink`, to a background with `goo_fx/fill`, or to a ring with
`goo_fx/outline`. The ring width and corner radius use logical pixels.

```foil
= ramp (goo_fx/linear "#67e8f9" "#ae92ff" "#ff9178").set_stop(420).set_degrees(30)
  edge (goo_fx/outline ramp.set_period(6000) 2)
  round (goo_paint/n "radius" 16)
[(goo_fx/shadow "card/drop" b.set_y((add b.y 5)) 16 "#101828" 240 9)
 (goo_paint/box "card/glass" b "#ffffff" (goo_fx/glass "#ffffff" 200 8).snoc(round))
 (goo_paint/box "card/edge" b "#ffffff" edge.snoc(round))]
```

Use `radial` for an elliptical falloff or `conic` for an angular sweep.
Match the first and last colors of a conic ramp for a continuous seam.
For a drop shadow, offset or expand the supplied bounds. For an inner
shadow, attach `goo_fx/inset color opacity sigma` to a separate overlay.
Opacity is in thousandths and sigma is capped at 64 logical pixels.
`goo_fx/clip` restricts a layer to a rectangle.

Glass samples the paint beneath it in display order, including other glass.
The blur approximates a Gaussian with 64 samples. Each visible glass layer
introduces a pass boundary and a window-sized snapshot. Share one layer
across related controls. Regular gradients and shadows require no snapshot.

## Publish a color function

Import `goo_app/shader`. Write a Foil function over symbolic pixel values.
For example, this one cycles two palette colors along the horizontal axis.

```foil
+ silk
  \ p=goo_shader/pixel
  ^ goo_shader/rgb
  = t (goo_shader/add (goo_shader/scale 8 p.x) p.phase)
  | goo_shader/mix p.a p.b (goo_shader/add p.stop (goo_shader/sin t))
```

Pair the function with a palette using `goo_shader/definition palette silk`.
Keep one ordered row of definitions per package. Pass it to
`goo_shader/source` at publication and `goo_shader/brushes` to obtain the
corresponding ramps. Use each ramp with `goo_fx/fill`, `ink` or `outline`.
See [Aurora](aurora.foil), the [controls](../goo/effects_lab.foil) and the
[gallery entry](../petafab-goo/catalog.foil).

The origin is at the upper left of a box. Its center is (0.5, 0.5).
Ink uses one square centered on the field with sides equal to the field
width, so the pattern continues across glyphs. Phase is in radians and
wraps once per period. The stop ranges from 0 to 1. Mix clamps its weight.

Foil runs these functions on symbolic inputs at publication. Slang compiles
the resulting expressions into the atlas fragment shader. Palette, phase
and stop are runtime data. Publish the package and shader together for
release. During development, [Eden can replace a function live](../goo/README.md#edit-aurora-live).
`goo_shader/source` returns the full library. Preserve slot order and palettes
so existing brushes keep their meaning. The quad supports 29 custom functions in addition to
the three gradients. This path computes RGB within existing coverage.
Texture reads, new render passes and arbitrary PLAN code are outside its scope.

## Size a row or column

[Retain](retain.foil) distributes integer pixels along one axis. A
`flex` declares minimum, basis, maximum (zero means uncapped), grow
weight and shrink weight. Shrink is weighted by the clamped basis.
The solver freezes children that exceed a bound before rounding the
remaining shares. For example, three ten-pixel children with equal growth
in 35 pixels and a maximum of 11 on the last child get 12, 12 and 11.
If the minimums cannot fit, choose wrapping or clipping in the parent.

```foil
= specs [(goo_retain/rigid 32) (goo_retain/fluid 96 1) (goo_retain/rigid 80)]
| goo_retain/arrange_line width 8 ./start specs 0
```

The result gives each item an offset, extent and line number. For
wrapping, retain `goo_retain/wrap gap minima width` with `goo_retain/reuse`
while the gap, minimums and order stay fixed. Pass its exclusive end
indices to `goo_retain/layout` at each new width. Line membership stays
valid over the measured interval. Placement may still change each pixel.
Use `goo_retain/tracks` for equal growth with wrapping. If you also need
the interval, `goo_retain/equal_tracks` returns it alongside the tracks in
one pass over the line breaks. An oversized singleton is clipped on this
path. The validity interval certifies line membership only. Integer prefix
rounding conserves pixels but an individual child can lose a pixel as the
parent grows.

## Compose a layout

Import `goo_app/box`. A [node](box.foil) is a Foil value. A component can
return a node, accept one as a child or capture its content in a leaf
measurement function. For example, this column moves the footer down
when the second action wraps.

```foil
= save (goo_box/item "save" (goo_retain/rigid 72) 30)
  cancel (goo_box/item "cancel" (goo_retain/rigid 88) 30)
  actions (goo_box/wrap "actions" 8 [save cancel]).set_align(./center)
  footer (goo_box/item "footer" (goo_retain/fluid 0 1) 20)
  tree (goo_box/pad 12 4 (goo_box/column "form" 10 [actions footer]))
  plan (goo_box/prepare tree width)
| goo_box/draw plan x y
```

* `row` has one line. `wrap` breaks on minimum widths and uses the
  tallest child in each line. `set_line_gap` changes the gap between
  lines. `column` uses the same bounded solver vertically. `overlay`
  shares the parent rectangle in declaration order.
* `pad` adds symmetric horizontal and vertical insets. Use
  `set_justify` for start, center, end or between on the main axis and
  `set_align` for start, center, end or stretch across it. Stretch
  respects bounds. An explicit `set_height((./some spec))` overrides
  natural height. If minimums cannot fit, the caller owns clipping.
* `leaf` accepts a function from inner width to `goo_retain/fit[nat]`.
  Its value is content height and its interval says which widths can
  reuse that height. `prepare` assigns widths downward and collects
  heights upward. Pass the resulting plan to `resize plan next_width`
  on a width change. Prepare a new tree when content, constraints,
  ordering or other captured inputs change.
* Use `painted` when measurement also produces content worth keeping.
  Its reader returns `goo_retain/fit[goo_box/measured]`. The measured
  value contains a height and a function from final bounds to items.
  Its width interval must keep both the height and the content valid.
  For example, a paragraph can change line breaks without changing
  height. Read the placed leaf's `frame.items` when painting its parent.
* For one uniform-height flow, `goo_box/strip` takes intrinsic widths
  and calls the painter with each index and its final bounds. The
  returned child includes the height of all lines and intervening gaps.
  Use `goo_retain/packed` directly to control line alignment or height.
* `draw` places a plan at its natural height. For a fixed viewport use
  `place plan x y height 0`. Each frame contains the key, absolute bounds,
  zero-based line and child frames. Use the same bounds for paint, hit
  testing and popup anchors. Moving the origin needs only placement.
* Use unique sibling keys. `goo_box/explain plan ["actions" "cancel"]`
  returns an optional report at the natural height relative to the root
  origin. The report includes the resolved rectangle, sizing constraints,
  measurement and line-break intervals, and child keys. An empty path
  inspects the root. Inspection builds no persistent lookup table.

### Mount the same tree across frames

A component can supply one builder to the fresh and retained paths.
The builder takes a state token and outer width, then returns a
`goo_retain/fit[goo_box/content]`. Content pairs a tree with a paint
function that receives the current area and placed frame. Read the
origin and height from that area when painting. Capturing them in the
builder would leave a moved component painting at its old origin.

* `goo_box/items make` is the fresh projection.
* With a stable tree, use `goo_box/project tree paint` for full layout
  and `goo_box/bind owner tree paint` for the retained instance. The
  painter receives the current token, area and placed tree. Changes in
  selection can reuse measurements. If a token changes the labels or
  constraints, use a builder instead.
* `goo_box/program owner make` keeps one mounted plan per instance using
  Goo's existing typed continuation. A different token or a width outside
  the declaration interval runs the builder again. Otherwise Goo resizes
  the existing plan. Leading-aligned fixed rows can retain all their
  child slots until a line break changes. Growing slots still resize.

The declaration interval only describes when the builder would produce
the same tree and paint function. Start with `goo_retain/any_width` if
content never depends on width, or `goo_retain/exact width` for continuous
dependence. In [Notification](../goo/styled_jz_notifications.foil), a
clipped button needs an exact width. Once every button fits individually,
the tree survives changes in the number of lines.

## Inherit properties

Use [properties/author](properties.foil) when publishing a component.
The first source supplies immutable defaults. List overrides by name in
descending priority for each consumer. The order of the remaining sources
only determines storage.

```foil
| properties/author fields ['/defaults '/application '/local]
  [(properties/consumer '/surface ['/local '/application])]
```

Unknown, repeated and explicit default layers fail binding. Publication
resolves the paths into numeric ports. A resolver observes absent overrides and
stops at the first present value, including zero. Clearing it reveals the
next layer. [Goo](../goo/skin.foil) uses this for appearance and direction.
[FORMA](../render/README.md) uses the same resolver for material parameters.

Call `(properties/inspect graph frame.scope)` to inspect a mounted graph.
For each output, `waiting` lists absent overrides still observed, `winner`
names the current source and `shadowed` lists sources skipped. An equal
value can change the winner without changing the output revision.
Inspection reads the existing subscriptions on demand.

The original Goo file path is a compatibility symlink. Change the canonical source here and run `extras/mounts/petafab-engine/check unit` from the Shrine root. The two drivers use different sets of paint commands. The [stage API](../petafab-engine/API.md) documents the vector subset.
