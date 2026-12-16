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

In [studio.foil](studio.foil), `studio/design` lays out the inset and
toggle along the vertical axis and distributes the slider rail across
the panel. `studio/hit` reads those bounds. `studio/constants` emits the
same layout into Slang at publication. The title's measured glyph stops
use the title center supplied with the caption. Dragging changes the panel
origin and leaves the published layout and mesh intact. The logical
canvas is fixed. A change to the design requires a new pin and shader.

Build with the instructions above. The native toolchain must include
the mailbox and ActorTrim operations. To select the same local Enki
checkout as the native session before running the checks, use

```sh
export WISP="$(nix --extra-experimental-features 'nix-command flakes' build \
  --no-link --print-out-paths --impure --file extras/mounts/goo/host/engine.nix)/bin/wisp"
```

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
(shared/edit eden (shared/read eden "/materials/steel") "frost" 980)
(shared/edit eden (shared/read eden "/materials/steel") "refraction" 200)
```

The first expression lists current effect values, action names and the
pass inputs and outputs. Bloom, frost, refraction, focus and distortion
accept 0–1000. The host reads back the actor state after evaluation.
Eden evaluation is synchronous and can pause the window. Local pointer
movement and animation use the view pin directly.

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
to dense offsets once. Each attachment retains a separate derived scope.
An edit publishes source values. Only invalidated passes emit commands.
Multiple changed inputs wake a pass once.

| Producer | Reads | Writes |
| --- | --- | --- |
| Main camera | Main yaw, shared finish | World color, projected depth, normals |
| Detail camera | Detail yaw, shared finish | Detail color, projected depth, normals |
| Bloom | World color, gain | Glow |
| Lens | World color, depth, glow, focus, distortion | Focused background |
| Glass | Background, world normals, panel position, frost, refraction | Refracted panel and background |
| Composite | Glass, detail color, control values and selection | Display image |

The ten texture names are scoped to a mounted graph. They are neither
durable assets nor remote GPU handles. One device table maps them to
retained sampled images. The native driver supports a three-attachment
mesh draw and fullscreen effects with up to four sampled textures and
sixteen words. Adding a new shader ABI requires driver support. The
capture writes projected depth to an RGBA8 color attachment for sampling
and uses D32 for depth testing. The driver waits for the submission
timeline before recycling roots, and retires textures after their final use.
Presentation is a separate blit.

### Verify retention

Append `--check` to the studio invocation for offscreen Vulkan readbacks.
The mount's `check` script runs this automatically on Linux. It writes
`studio.ppm`, `drag.ppm`, `selection.ppm`, `edited.ppm` and `effects.txt`.
Each of 32 independent panel moves must advance the glass revision and
change the final pixels while leaving both cameras, bloom, lens, mesh
uploads and Slug curve storage unchanged. The same executable checks
idle reuse, hover, selection, independent orbits, the material slider,
all five Eden effect edits and stale and out-of-range requests.
