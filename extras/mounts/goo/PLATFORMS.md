# Petafab and Goo platform coverage

Goo supplies prepared geometry, paint order, text positions and control bindings. [Goobase](README.md#run-goobase-from-foil) runs the gallery on native Linux, [iOS](../petafab-engine/README.md#goobase-on-the-same-phone) and in WebAssembly. The [workspace launcher](README.md#open-a-published-workspace-in-petafab) and Explorer consume published panes. The Hello Grove replay checks both hosts' prepared views, control bindings and guarded Save through a fresh read. See the [prepared display contract](PORTABLE.md) and [native renderer](../../design/goo-native-renderer.md).

## Where the editor runs

The Linux gallery and workspace run Foil in process. The optional [live peer](../petafab-live/README.md) uses loopback HTTP.

For a browser smoke test, package [Field Journal](README.md#field-journal)
with the mesh and model shaders. Open Effects, return to the catalog, then
open Field Journal and change the finish. Check that the model changes
visibly. The WebGL2 path passed this check in Linux Firefox and WebKitGTK.
Safari, mobile input and the WebGPU path need their own checks.

| Target | Current path and evidence | Next device check |
| --- | --- | --- |
| Linux Wayland | Petafab's SDL/Vulkan editor ran on Intel Arc at 240 Hz. Wrap, reverse, hit-testing during motion, word selection, resize and idle presentation have local checks. | Fractional scale across two displays, compositor suspension, real IME and AT-SPI screen reader. |
| Linux X11 | Petafab's moving-field and double-click replay passed under XWayland on Intel Arc and NVIDIA RTX 5080 Laptop. The event loop consumes clicks already in SDL's queue before advancing the animation. | Repeat live focus, clipboard, scaling and present timing on a standalone X server. |
| Desktop browsers | In Linux Chromium, Explorer kept the same focused input and Hebrew draft across a touch-viewport rotation during composition. After commit, Save redisplayed the word. Japanese also saved, but the prepared font profile could not render it. The pane links to the record's Values editor, where the exact text can be read and edited. Linux WebKitGTK withheld an action during composition. Its full replay is unverified. | Run the same interaction in released Safari, Firefox and Chromium, with keyboard-only navigation and a screen reader. |
| Android phone and tablet | Explorer is the browser delivery path. The current Petafab Vulkan build targets x86-64 desktop hardware. A native Android release requires an ARM build, compatible graphics backend, surface lifecycle and input connection. | Physical Android device with Gboard and TalkBack. Rotate and background the app during composition, reopen the keyboard, then resume an edit. |
| iPhone and iPad | The UIKit host builds separate simulator and physical iOS 27 binaries. The signed Goobase gallery ran on an iPhone. | Measure sustained presentation, memory pressure, backgrounding, VoiceOver and typing on hardware. Verify iPad split view separately. |
| macOS | The [offscreen Metal probe](../petafab-engine/README.md#apple-offscreen-probe) and gallery benchmark run on Apple silicon. | Validate the interactive window, input and packaging separately. |
| Windows | NoGraphicsAPI includes a Vulkan path. The Linux gallery uses a different window adapter. | Build and package a Windows host and test text input, scaling and presentation. |
| Older or unsupported GPUs | An application that publishes an Explorer surface can offer its HTML view over HTTP. Petafab currently requires the local NoGraphicsAPI device features. | Exercise the HTML route on a low-memory device. For standalone apps, establish a compatible secondary backend and verify feature admission before painting. |

The Linux gallery publishes ordinary buttons, checkboxes, radio buttons and switches to AT-SPI when desktop accessibility is enabled. Controls expose their label or an explicit `accessibleName`, keyboard focus, enabled state and checked or indeterminate state. The native dispatcher rechecks the current control before accepting an accessibility action. Set `NO_AT_BRIDGE=1` to skip bridge startup. The independent client replay exercises these controls on a private Wayland bus. Rich-text navigation, caret ranges and a spoken Orca walkthrough remain open. [Private AT-SPI replay](scripts/check_accessible_controls.py)

## Shared release cases

Use the same saved record and expected edit on every host. Record the host, OS, device, GPU, display scale and refresh rate with the result. Track input receipt, model update, preparation, submission and actual presentation separately.

| Area | Check before claiming coverage |
| --- | --- |
| Text and input methods | Commit and cancel a composition, replace a backward selection, paste multiple lines, undo and redo. Exercise combining accents, an emoji family, mixed RTL and LTR runs, and Japanese. Check both the persisted text and the redisplayed result. The native Petafab field currently accepts printable ASCII and LF. A native text stack also needs shaping, font fallback, line breaking and caret movement across grapheme boundaries. [Unicode segmentation](https://unicode.org/reports/tr29/) |
| Touch, pointer and keyboard | Tap a moving field, drag a selection outside it, cancel a contact, scroll with momentum, zoom, use a stylus and switch to a hardware keyboard. Test focus traversal, shortcuts, clipboard and platform drag-and-drop. Verify usable target sizes at actual device scale. [Pointer Events](https://www.w3.org/TR/pointerevents3/) · [WCAG target sizing](https://www.w3.org/WAI/WCAG22/Understanding/target-size-minimum.html) |
| Accessibility | Chromium's accessibility tree exposes the Hello Grove editor's “Lede” and “Content” textboxes and its “Save and read” button. Content keeps DOM and accessibility focus during viewport rotation. Entering Edit from the read view currently leaves focus on the document body when the Edit button is removed. Verify focus entry and return, selection, enabled state, screen-reader operation, large text, high contrast and reduced motion on each shipping host. Goo's portable semantics provide the input to a native accessibility bridge. [Goo semantics](PORTABLE.md) |
| Widgets and retained layout | Wrap a field with hundreds of siblings, insert above a scrolled list and preserve the visible anchor. Virtualize a long list, then navigate by keyboard and accessibility focus to an unmounted item. Open a menu or modal over a scrolling surface, dismiss it with Escape or platform Back, and restore focus to the opener. |
| Windows, viewports and app lifetime | Change scale, size, orientation and safe-area insets during an edit. Show the keyboard over the last field and keep the caret visible. Cover, background and resume the surface, recreate the drawable, then confirm the same focus, draft and selection. Release resources on memory pressure. |
| Throughput, latency and energy | At 60/90/120/144/240 Hz the refresh intervals are 16.67/11.11/8.33/6.94/4.17 ms. Measure warm and new-glyph edits, wrap and unwrap, scrolling long lists, idle and sustained motion. Record p50/p95/p99, skipped refreshes, texture uploads, peak memory and idle buffer submissions. Measure on a thermally settled phone as well as on a desktop. [Android frame pacing](https://developer.android.com/games/sdk/frame-pacing) |
| Compositing | Keep the current ordered panel, border, glyph and clip fixtures as image oracles. Add intersecting clips, group opacity with overlapping children, transforms with inverse hit-testing, offscreen surfaces, shadows and color-space checks as their rendering paths land. Exercise layer eviction and two in-flight frames while resizing. Compare output at 1×, fractional scale and 2×. |

The first native phone milestone is one editable, scrollable column. Changing orientation with the keyboard open must retain the draft and caret. Submitting an edit must update the record, and returning from the background must redraw it once and settle back to idle. This tests the platform interfaces needed by richer controls and compositing.

When adding a blinking caret or animated layer, schedule the next visible change. An unchanged surface can sleep between those deadlines. Input, exposure, resize and device restoration must still wake the host.

## Repeatable local checks

### Native workspace performance report

Set `PETAFAB_PERF_REPORT` to a separate JSON path per native workspace process. The renderer opens the file at startup and writes the report on shutdown. Close the window normally and check `clean_exit`. With the variable unset, the renderer takes no profiling timestamps and allocates no sample buffers.

```sh
PETAFAB_PERF_REPORT=/tmp/petafab-workspace.json extras/mounts/goo/bin/petafab-workspace http://127.0.0.1:8137/hello-grove
```

| Entry | What the native thread measures |
| --- | --- |
| `text_dispatch` | Elapsed time inside the SDL event handler for a committed text-input event delivered to a focused editable field. Backspace is a separate key-down event. |
| `slider_dispatch` | Pointer or keyboard dispatches that change a retained slider value. Unchanged positions, focus changes and presses on disabled sliders contribute zero samples. |
| `scroll_dispatch` | Wheel and Page Up/Down changes to a virtual pane's offset, from dispatch through preparation and application of its page. Attempts to move past an endpoint contribute zero samples. |
| `frame_encode` | Elapsed time after swapchain acquisition through the end of command encoding. Includes glyph preparation, paint and GPU command recording. |
| `text_to_submit` | Earliest pending text dispatch start through return from submit-and-present. Includes waits for the frame slot and swapchain. A coalesced frame contributes one sample. Measuring actual screen presentation requires compositor or display feedback. |
| `ipc`, `text_ipc` | Scene request attempts and bytes successfully sent and received, including framing. The former covers the process lifetime, the latter the timed text handlers. Published workspaces call the Foil driver in-process and report zero scene IPC. |
| `local_changes`, `quads`, `atlas_upload_bytes` | Local draft value changes, cumulative submitted quad instances and R8 texture upload bytes including page initialization. |

Each timing series holds its most recent 512 samples. The report includes the lifetime count, the number retained and exact nearest-rank p50, p95, p99 and maximum in nanoseconds for the retained window. Empty series report null percentiles. Each measurement run includes startup and cold glyphs unless the workload explicitly warms up and fills the window. The five sample rings occupy 20 KiB together.

### Scrolling an editable virtual pane

The [virtual pane test](scripts/check_virtual_pane.py) edits a row, moves
it outside the retained window and checks that its focus, draft and clipped
pixels survive on return. [Run the checks](README.md#open-an-editable-virtual-pane)
before interpreting timings from [the native probe](scripts/trace_virtual_page.py).

#### Fixing the Linux headless output clock

wlroots 0.20.2 computes its headless timer delay as `1000000 / refresh_mHz` in whole milliseconds and rearms it on output commit. At 240 Hz this gives a 4 ms wait *after* repaint work. Across 4,094 traced single-commit intervals, mean frame-signal-to-commit time was 0.400 ms and mean commit-to-next-signal time was 4.028 ms. Their sum gives 225.86 frame signals/s. The Linux benchmark patch drives both pending frames and new damage from one periodic monotonic timer. The timer stops when the output is idle and resumes on the same refresh grid. Commits leave an active timer alone. An independent continuously ready backend check with about 0.41 ms of modeled work per commit measured 225.13 Hz before and 240.00 Hz after. [Upstream headless scheduler](https://gitlab.freedesktop.org/wlroots/wlroots/-/blob/0.20.2/backend/headless/output.c) · [Clock patch](scripts/wlroots-0.20.2-headless-pacing.patch) · [Reproduction](scripts/wlroots-0.20.2-headless-pacing.patch)

Private Sway runs used the original Petafab renderer with two frame slots, the same Intel GPU, the same 100,000-row ledger, FIFO presentation and screencopy disabled throughout the timed input. Each run offered 8,192 fresh Page Downs at 240 Hz over 34.13 seconds. The harness verified the loaded wlroots library, every scroll offset, every cache miss and distinct surface presentation timestamps. The stock and patched runs below measured 0.028 and 0.024 ms p95 respectively to reuse a GPU frame slot.

| Headless FIFO | Unique pages | Presentation rate | Input-to-present p95 | Earlier keys awaiting SDL dispatch at last input |
| --- | ---: | ---: | ---: | ---: |
| Stock wlroots | 8,192 | 226.64/s | 1,924.64 ms | 454 |
| Patched wlroots | 8,192 | 239.97/s | 8.94 ms | 0 |
| Patched wlroots, repeat | 8,192 | 239.91/s | 16.09 ms | 1 |

Across the first patched run there was at most one prior key waiting for SDL dispatch at input arrival. The median was zero in each of eight consecutive 1,024-key blocks. Up to two earlier pages were still in flight. The input-to-present median was 4.52 ms. The uninstrumented repeat peaked at two earlier keys waiting for dispatch. Each submitted page received a distinct presentation timestamp in both runs.

The full server-side audit matched 8,193 feedback requests including warmup to separate attached buffers and actual presentation events. During that repeat the output delivered 238.62 frame signals/s and 235.29 distinct pages/s. The median output-signal interval was 4.167 ms. The interval between the first and last scored presentations contained 8,307 frame signals and 8,191 output commits. GPU frame-slot waits reached 7.83 ms at p99. The last input arrived with 163 earlier keys still waiting for dispatch. At a fixed 240 inputs/s, a skipped refresh can leave a persistent queue even after ordinary 4.167 ms intervals resume.

An earlier timer prototype retained wlroots' immediate redraw path for idle damage. It delivered 240.01 distinct pages/s and 2.29 ms input-to-present p95 in a scored run. An instrumented repeat showed roughly 480 output frame notifications/s because idle damage could wake the compositor between timer ticks. That observation led to scheduling damage on the same tick source in the final patch. During GPU contention, two additional runs of the earlier prototype delivered 212.60–213.59 pages/s. GPU frame-slot waits reached 12.11–12.92 ms p95. The original renderer uses two slots. The source count, fresh page checks, Intel GPU and fullscreen mode were the same throughout. [Cadence and queue checks](scripts/report_page_cadence.py)

### Existing platform runs

The December 2026 Apple-target check used Linux-prepared glyph metrics and the same test atlas slots on both CPU architectures. At 2× scale the wrapped field moved the next field and all six of its glyphs by 36.3 pixels. The two frames contained 29 and 30 instances, and all 4,720 bytes matched. This checks the CPU paint code and shared instance layout. The Metal stages reach source generation on this machine. Compiling a `.metallib` requires the Apple Metal tools; verifying presentation requires an Apple graphics runtime.

The native idle check opens the gallery's Input page and counts Wayland
buffer attachments over three settled seconds. Run on an unobstructed output.
The [two-field editor tests](../petafab-editor/tests.foil) cover retained
wraps, reversals and custom field IDs. [Workspace tests](workspace_tests.foil)
cover draft ownership, selection, validation and save retries.

```sh
extras/mounts/petafab-engine/check foil
python3 extras/mounts/goo/scripts/check_workspace.py
python3 extras/mounts/goo/scripts/check_idle_frames.py
```

Build the native host first or point `GOO_HOST_BUILD` at a built package.
The workspace test supplies a private loopback fixture and exercises the
production window ABI. It does not need a display.

For Explorer's binding benchmark, pass the Mash checkout that supplies Playwright and optionally the previous adapter. In a touch-emulated Chromium viewport, synchronous DOM mounting and binding fell from 1.7 to 0.8 ms p95 for 32 controls and from 37.4 to 8.8 ms p95 for 384 controls (40 interleaved samples per version after warmup). A 384-control remount still exceeds the 4.17 ms frame interval at 240 Hz before style, paint or presentation. Long lists need to limit the number of controls remounted during scrolling.

```sh
node extras/mounts/explorer/scripts/bench-action-bindings.mjs /path/to/mash
```

The browser interaction check writes and restores a note. Run it against a disposable Eden instance with Hello Grove mounted. It exercises touch, input-method composition, a guarded save and fallback to the Values editor.

```sh
BROWSERS=chromium node extras/mounts/hello-grove/check-browser.mjs "$EDEN_URL" /path/to/mash
```
