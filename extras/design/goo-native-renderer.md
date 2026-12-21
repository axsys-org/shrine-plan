# Native Goo rendering in Petafab

Start with the [Goobase stage](../mounts/petafab-goo/README.md) and
[build the native gallery](../mounts/goo/README.md#run-goobase-from-foil).
The renderer lives in the companion NoGraphicsAPI checkout under
`examples/goo_atlas`. Paths in the table are relative to that directory.

| Boundary | Ownership |
| --- | --- |
| [Goo](../mounts/goo/RETENTION.md#retain-a-component-in-foil) | Grove records, component actions, measured layout, bindings and retained paint |
| [Petafab stage](../mounts/petafab-goo/catalog.foil) | Project the mounted component and its current session into a prepared scene |
| `shrine/scene.hpp` | Keep focus, input routing, clipped hit testing and the display index local to a window |
| `shrine/scene_paint.hpp` | Record ordered runs, resolve fonts and textures, and decide whether a pane can replay |
| `atlas.cpp`, `shrine/scene_images.hpp` and `shrine/scene_model.hpp` | Own GPU allocations, frame slots, submission and retirement |

## Scrolling and meshes

A pane can reuse its drawing while its content and clip remain valid. One
transform moves the retained quads. Input still uses the current scroll offset.
A single immutable model in that pane can be sampled from a retained viewport.
A change to its projection, material or extent can require rasterization.

Count model commands across the prepared pane, including overscan. Live models
and scenes with multiple models use direct indexed passes with a common depth
extent. Record those passes again on scroll so an initially clipped mesh can
become visible. Never replace a depth allocation still referenced by an
unsubmitted command.

## Texture lifetime

- Glyph pages keep their descriptors when recycled. Ordered copies protect
  previous reads. A change in density or a full bitmap atlas invalidates cached
  coordinates and recorded draws through the atlas generation.
- Image and material descriptors grow after the fixed glyph, backdrop and
  viewport slots. Growth copies descriptors and leaves the pixels in place.
  Old descriptor heaps and upload staging retire after submission completes.
  Failed loads consume no image slots. Staging uses pooled buffer ranges per
  window. [Shared meshes](../mounts/geometry/README.md#share-geometry-across-views)
  use a separate device-wide pool.
- A replay borrows the same drawing. Only fresh recordings advance the
  retirement clock. Once the frame ring has retired the last recording that
  used an image, its slot is reusable and empty texture heaps are released.
  The packed Slug material index still has 11 bits. Ordinary images use
  the full descriptor index.

Use the [retained preparation tests](../mounts/goo/RETENTION.md#retained-native-and-wasm-preparation)
to compare frames with full projection. The [Field Journal trace](../mounts/goo/README.md#field-journal)
checks replay, transforms and upload bytes. The [glyph stress check](../mounts/goo/README.md#native-shaped-text)
exercises cold uploads, reuse and recycling. Preparation tests alone cannot
verify GPU retirement or presentation.
