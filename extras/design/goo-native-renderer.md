# Goo native renderer and Foil 1.0 migration

**Draft for review · 4 December 2026**

The first deliverable is a native NoGraphicsAPI backend that paints the prepared Goo multiline code panel. A warm frame draws its background, border and two lines in one instanced draw with zero glyph uploads. The existing prepared display gives the GPU work a stable input and gives a Foil 1.0 port a concrete output to reproduce.

## Ownership

| Layer | Responsibility |
| --- | --- |
| Grove and Goo on PLAN | Resolve the presentation, measure and wrap text, determine paint order, resolve styles and fonts, and publish prepared display coordinates, line origins and baselines. |
| Native client | Admit the presentation using the existing profile and validation rules. Walk the prepared nodes, carry their inherited clips, resolve glyphs, and build ordered paint instances. Host input, editing and action dispatch continue to use the presentation and session contracts. |
| NoGraphicsAPI and Slang | Allocate frame storage, upload coverage textures, blend the instances into the drawable, present and retire resources. GPU addresses, descriptor indices, atlas UVs and timelines belong to this process. |

The consumer entry point takes an admitted display, surface origin, drawable scale and viewport clip. The existing native reference is the node traversal in goo-egui’s `src/painter.rs::surface_inner` and its `static_text` function. The first backend supports static text with a single resolved style, solid rounded fills, inward borders and rectangular clips. A client can select the existing painter for a presentation containing unsupported features before emitting GPU work. Rich runs, curved ancestor clips, gradients, images, controls and native editing need their own parity cases before broadening that selection.

## Frame and paint contract

1. Acquire a drawable and a retired frame slot. Keep two slots with independent command pools and mapped instance/root storage. Handle an empty drawable by skipping presentation work.
2. Traverse nodes in prepared order. Apply the surface origin and CSS-to-drawable scale once. Prepared boxes, text X and baselines use display coordinates. Intersect clips in that space, then convert to drawable scissors with consistent pixel-edge rounding. Preserve instance order across batch boundaries.
3. Emit one panel quad for fill and border. Evaluate signed distance to the outer rounded box and inward border. Compute fill and stroke from complementary coverages and retain an antialiasing fringe at the outer edge.
4. For each prepared line, start the pen at its supplied X and baseline. Use the pinned font’s advance and the prepared letter spacing in CSS pixels. Spaces advance the pen. Each glyph with ink emits a quad using the cached bitmap bearings and size in drawable pixels. Keep raster scale, bitmap bearings and logical advance distinct.
5. Group adjacent records sharing the pipeline, scissor and descriptor heaps. Each instance contains pixel bounds, UV bounds, shape parameters, primitive kind, packed fill and stroke, and an atlas slot. The proposed ABI fits 64 bytes per instance. A 16-byte-aligned root holds the GPU instance address, pixel-to-clip scale and shared sampler index, with padding to a 16-byte multiple. Check field offsets and array stride on both shader targets.
6. Issue six vertices per instance. Use instance ID to select the record and vertex ID to select a quad corner. The glyph shader selects the instance’s page with a nonuniform descriptor index. Decode sRGB ink to linear, multiply by coverage and alpha, and blend premultiplied color into the sRGB target with source one and destination one-minus-source-alpha. Submit and associate all resource uses with the completion point.

## Glyph cache and page lifetime

A cache key includes font digest, face, glyph ID, raster size and raster policy. The reference experiment uses unhinted grayscale coverage at a fixed subpixel phase. Store each bitmap in an R8 linear, single-mip texture, with a zero gutter for linear filtering. Cache the page generation, UV bounds, bitmap bearings and size. Keep font advances at layout precision.

Try disjoint free space first. Order texture updates against earlier sampling and subsequent reads. On a miss, stage the padded patch and flush pending uploads before the first draw that reads it. A separate upload queue would also require timeline waits for cross-queue dependencies in both directions when reusing pages. Use the graphics queue for the first backend.

If packing fails, prefer a cold retired page, then allocate a new page within the configured budget. Keep its descriptor slot stable. Pin referenced pages during CPU recording. On submission, record the page’s latest GPU use and release the build pin. Include outstanding uploads in retirement, even when a frame is abandoned after uploading. Abandoning an unsubmitted draw releases its build pins. Recycle a page only after all relevant completion points pass and its build pins reach zero. Increment its generation and invalidate dependent cached records. Previously submitted draws retain their original UVs, descriptor mappings and texture contents through completion.

At the page limit, wait only when an outstanding submission can actually release a candidate. If the current frame pins the entire budget and needs another page, return an explicit capacity result before drawing and use the host fallback for that frame. Make page extent and budget configurable for stress testing. Choose shipping defaults from measured workloads.

## Foil 1.0 port

The repository’s selected 1.0 contract targets PLAN and uses new source syntax. Its evidence distinguishes reference-Rex parsing from successful typechecking and execution. The source migration can proceed alongside the GPU prototype. The prototype can consume the recorded portable fixture immediately. [Language specification](../../FOIL_1_0_SPEC.md) · [Decisions D01, D05, D08, D13 and D15](../../FOIL_1_0_DECISIONS.md) · [Specimen check report](../../note/foil-1.0-specimens/CHECKS.md)

Begin with the fixture constructor and the smallest preparation path that produces its display. The existing path constructs a visible tree, calls semantic preparation, measures it, and encodes the result. Inventory its imported declarations and codecs before changing publication paths or nominal types. Keep the current prepared-display protocol as the compatibility target across separately built producers. Compare decoded values, including ordered nodes, optional fields, numbers, profile and font identities. [Fixture source](../mounts/goo/prepared_tests.foil) · [Preparation](../mounts/goo/prepared.foil) · [Wire preparation](../mounts/goo/wire_prepared.foil)

Use ordinary library calls for UI construction, as in the selected 1.0 examples. Port declarations and imports against the pinned Rex/literal rules, preserve record and sum identity where required, and examine each failure path for changes in demand or validation behavior. Builder activation lies outside 1.0. Run the target source through parsing, compiler typechecking and execution as distinct checks. Record the compiler/runtime revisions and the highest check actually passed. Expand the port module by module after fixture parity. A source-language migration alone does not establish compatibility of saved PLAN state across the system breach described in D13. [Ordinary UI specimen](../../note/foil-1.0-new-style-specimens.md#3-an-ordinary-ui-form) · [Rex and literal contract](../../note/foil-1.0-rex-literal-profile.md)

## Acceptance cases

| Case | Observable result |
| --- | --- |
| Recorded multiline panel, 1× | Box edges (0, 150.8) to (160, 213.1), radius 5, border 1. Both lines start at X 13 with baselines 177.147705 and 195.297705 CSS px. The code node alone emits one panel and 18 ink glyphs. |
| First and warm draws | Compare the ordered instances and a rendered capture with the prepared geometry and native reference. With the measured FreeType policy, the first lowercase l is glyph 39, bitmap 5 × 9, left/top bearings 1/9. Repeated letters reuse atlas entries. The second identical frame uploads zero glyph bytes. |
| Scale and movement | At 2× the glyph raster changes size while prepared CSS advances stay stable. Translating the surface moves panel and text together exactly once. Scissor suppresses pixels outside the inherited clip. |
| Under atlas pressure | Force two frames to share page A, then fill it. Completion of the older frame alone cannot recycle A. On retirement, stale generations cause a rebuild before reuse. Exercise an abandoned build, a pending upload and an over-budget current frame. |
| Foil producer parity | Run the ported fixture and compare its decoded display with the baseline and its admission by the existing client. Report parsing, execution and parity separately. |
| Backend evidence | Exercise headless Vulkan readback for geometry and pixels, and windowed presentation on a supported platform. Record cold/warm draw count, uploaded bytes, instance bytes, atlas memory, build time and GPU time with hardware and fixture dimensions. |

For the first implementation, the open choices are where to host the native backend alongside the Rust client and how much atlas memory to budget. These choices can be made with a fixture harness before replacing the application painter. [NoGraphicsAPI public interface](https://github.com/sebbbi/NoGraphicsAPI/blob/ffd9f2a/include/NoGraphicsAPI/NoGraphicsAPI.hpp) · [Shader ABI](https://github.com/sebbbi/NoGraphicsAPI/blob/ffd9f2a/docs/slang.md)
