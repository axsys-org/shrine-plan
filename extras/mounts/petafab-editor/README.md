# Petafab editor

[Foil stage](surface.foil) · [Session](session.foil) · [Pin factory](program.foil) · [Layout](layout.foil) · [Paint](paint.foil) · [Stage API](../petafab-engine/API.md)

Run from the Shrine root. The build uses the static Petafab toolchain and the [Unicode profile](../petafab-type/README.md). Font packages are resolved from the profile's lockfile.

```sh
extras/mounts/petafab-editor/build
extras/mounts/petafab-engine/dev .check/petafab-editor
```

Open [the preview](http://127.0.0.1:8775/). Click after the last character of **Source** and type one printable character. With the default column width, the twenty-first character wraps. Click **Result** while it moves or immediately press Backspace to reverse the transition. Drag to select, press Tab or Shift+Tab to switch fields, or use Ctrl/Cmd+A and Ctrl/Cmd+Z. Redo uses Ctrl/Cmd+Shift+Z or Ctrl/Cmd+Y.

## Data flow

- The pin factory prepares the [real Goo demo column](../goo/gui_demo.foil) through Goo's semantic compiler, layout planner and positioned nodes. It captures the measured font advance, insets, line height, baseline and sibling gap. It uses the same [field model and edit operations](../goo/gui_model.foil) as other Goo applications. Each stage owns its token. There is no connection to another editor window or an Eden world.
- Printable ASCII and LF use the mono400 advance and Goo's space, slash and hyphen breaks. Run `extras/mounts/petafab-engine/check foil` for [six named comparisons](tests.foil) between the general planner and this specialized path. They run outside the application pin. For other text the application requests shaped UTF-8 grapheme stops and shares the result between hit tests, movement, selections and paint. The viewport and measured keyboard space come from the device driver.
- Picking and paint share the decoded line and grapheme table for an unchanged field within an update. ASCII caret lookup uses a binary search over line starts. A soft wrap goes to the next row. An explicit line feed has distinct gaps before and after it.
- Each field owns a retained glyph plate. Selection highlights, preedit underlines and the caret are separate. A change in the first field can move the second by translating its plate. Picking uses the position from the latest frame. The [shared Foil curve](../goo/motion.foil) eases the offset over 100 ms. Reduced motion lands immediately.
- The session stores committed UTF-8 separately from composition text. The device sends preedit updates, then one committed insertion. A keyboard resize preserves the preedit and its selection. Selection echoes and replacement requests cannot edit that range during preedit. Carets and anchors are byte gaps. Request a fresh replacement ticket after composition ends or the selection changes.
- The demo keeps at most 24 undo records and accepts up to 4,096 UTF-8 bytes per field. CRLF and tabs normalize to LF and spaces. Other ASCII control codes are excluded. Word shortcuts use Goo's code-field rules. Rich-document persistence, platform spell checking and native phone packaging are separate concerns.

For a live [Foil session](../petafab-live/README.md), start `extras/mounts/petafab-engine/dev --live editor`. The preview prints a private link and the corresponding Eden command. The REPL can read a selection, replace it and detect a conflicting local edit.

## Verify

```sh
node extras/mounts/petafab-editor/test.mjs .check/petafab-editor
node extras/mounts/goo/wasm/serve.mjs .check/petafab-editor 8776
```

With the standalone site running, use a second terminal to exercise Chromium input, real IME events via the Chromium DevTools Protocol, mobile emulation and rotation.

```sh
EDITOR_URL=http://127.0.0.1:8776/ node extras/mounts/petafab-editor/test-browser.mjs
```

Set `PLAYWRIGHT_PACKAGE` and `CHROMIUM` for shared installations. When `GOO_SDL_DRIVER` is set, the headless test also opens the real pin offscreen, checks a stale replacement, writes Japanese text with a current ticket and reads back the field pixels. To open the same site in a desktop window, use the [SDL launch instructions](../petafab-engine/README.md#sdl-desktop-shell) with `.check/petafab-editor` as the site.

## Measure keyboard events

The editor exposes its [Foil key lists](session.foil) through [the manifest](surface.foil). The browser and SDL drop standalone modifier presses and unused key releases. The input method still produces committed text. To include an actual browser keyboard sequence in the test, run the following after building.

```sh
EDITOR_BENCH=1 extras/mounts/petafab-engine/check editor
```

This test alternates Shift+Right and Shift+Left in mixed-direction text, waiting one browser animation frame between chords. It checks that each chord enters Foil once, discards the first eight submissions and reports p95 of the next 40. The browser chooses its own cadence. The measured stage interval excludes browser event delivery. The renderer interval excludes asynchronous work and display.

## Measure updates

```sh
node extras/mounts/petafab-editor/bench.mjs .check/petafab-editor
```

The benchmark opens the exported PLAN in the shared Enki WASM evaluator and measures wall time around each `stage.dispatch` call. A simulated 240 Hz clock drives Foil motion. The calls run back to back. Each sample includes decoding and applying the operation, preparing changed plates, emitting the next Foil token and processing the reply. It excludes device dispatch, vector drawing, GPU submission and display latency. The `overBudget` count compares CPU time with 4.167 ms. It cannot establish a sustained display rate.

The reflection samples use the same compiled policy on synthetic panels of 2, 50 and 120 fields. `reflect changed` toggles one field’s read-only flag each iteration. `reflect retained` changes its value while keeping the policy. `check ticket` includes lookup and Foil validation with a no-op dispatch, excluding the transport, layout and drawing. The test verifies identity and conflict behavior separately.

The script fills the undo stack with 64 warmup edits. It then measures 256 alternating wrap/backspace edits, 64 consecutive insertions, 256 selection changes on the 84-byte result and 128 selection changes on a short bidirectional string. The `shapes` counter records stage requests for grapheme positions. Both selection phases assert zero new requests. A separate stress case alternates 16 complete 4,096-byte ASCII replacements. Select All runs before each measured call. Every paste emits 205 rows. On the development machine the median fell from 83.8 ms to 17.5 ms after replacing per-byte validation and repeated hard-wrap scans with Foil's native `scan8_end`. The maximum fell from 144.6 to 18.3 ms. All 16 pastes remained over one refresh. This is a smoke benchmark for the demo's size limit. Large bidirectional inputs and text requiring tab or CRLF normalization have additional costs.

The session token uses a length-prefixed metadata header, followed by opaque field, layout, input and history bytes. Each history stack indexes up to 24 snapshots by size. A caret change skips the undo text entirely during decoding. The stage still passes the complete token across the WASM boundary. Keep this distinction in mind when comparing workloads with larger fields.
