# Testing Goo against GPUI Kit

Use the [Base checklist](goo-gpui-base-inventory.md) and the
[styled catalog](../mounts/goo/gallery/component-catalog.json) for the comparison
set. [Compare a native story](../mounts/goo/README.md#compare-a-native-story)
describes how to run the reference beside Petafab. The gallery runs independently
of GPUI.

After a [browser build](../mounts/goo/README.md#run-the-local-browser-gallery),
check the packaged routes and inspectors from the Shrine root.

```sh
node extras/mounts/goo/wasm/catalog-inventory.mjs .check/petafab-gui/goobase-wasm/site --require-complete --inspect
```

The report separates reference entries from additional Goo stories. Opening
a route establishes coverage. Verify behavior separately.

| Workflow | What to compare |
| --- | --- |
| [Hello Grove](../mounts/goo/README.md#open-a-published-workspace-in-petafab) | Select, edit, save, then read the same record from a fresh client |
| Text and overlays | First-frame wrapping, draft preservation, keyboard traversal, dismissal and focus restoration |
| Large tables | Reject invalid edits without losing drafts, scroll the row out of view, then return focus to its identity after reordering |
| [Platform checks](../mounts/goo/PLATFORMS.md) | Composition, keyboard occlusion, orientation, resume and screen reader operation on the target device |
| [Input benchmarks](../mounts/goo/scripts/bench-gpui-input/README.md) | Match the font, window mode, output rate and timing endpoints on both hosts |

Retain the reference revision with each measurement. Keep CPU preparation,
compositor feedback and screen captures separate when comparing latency.
