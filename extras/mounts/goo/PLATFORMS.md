# Petafab and Goo platform coverage

Goo supplies prepared geometry, paint order, text positions and control bindings. Petafab's native editor consumes a column of prepared code fields. Its workspace launcher and Explorer also consume published list and follow panes. The Hello Grove replay checks both hosts' prepared views, control bindings and guarded Save through a fresh read. [Workspace launcher](README.md#open-a-published-workspace-in-petafab) · [Prepared display contract](PORTABLE.md) · [Native paint and atlas contract](../../design/goo-native-renderer.md)

## Where the editor runs

The Linux gallery and workspace run Foil in process. The optional [live peer](../petafab-live/README.md) uses loopback HTTP. The separate GUI and motion demos use Unix worker sockets.

| Target | Current path and evidence | Next device check |
| --- | --- | --- |
| Linux Wayland | Petafab's SDL/Vulkan editor ran on Intel Arc at 240 Hz. Wrap, reverse, hit-testing during motion, word selection, resize and idle presentation have local checks. | Fractional scale across two displays, compositor suspension, real IME and AT-SPI screen reader. |
| Linux X11 | Petafab's moving-field and double-click replay passed under XWayland on Intel Arc and NVIDIA RTX 5080 Laptop. The event loop consumes clicks already in SDL's queue before advancing the animation. | Repeat live focus, clipboard, scaling and present timing on a standalone X server. |
| Desktop browsers | In Linux Chromium, Explorer kept the same focused input and Hebrew draft across a touch-viewport rotation during composition. After commit, Save redisplayed the word. Japanese also saved, but the prepared font profile could not render it. The pane links to the record's Values editor, where the exact text can be read and edited. Linux WebKitGTK withheld an action during composition. Its full replay is unverified. | Run the same interaction in released Safari, Firefox and Chromium, with keyboard-only navigation and a screen reader. |
| Android phone and tablet | Explorer is the browser delivery path. The current Petafab Vulkan build targets x86-64 desktop hardware. A native Android release requires an ARM build, compatible graphics backend, surface lifecycle and input connection. | Physical Android device with Gboard and TalkBack. Rotate and background the app during composition, reopen the keyboard, then resume an edit. |
| iPhone and iPad | Explorer is the browser delivery path. With `omarchy-apple-dev`'s Mach-O loader, an iOS 26 ARM64 test executed Petafab's CPU paint functions on two saved Foil layouts under QEMU. Both instance buffers matched Linux byte for byte. Slang generated Metal source for both atlas shader stages. | Build the Metal libraries with Apple's toolchain, package the editor and exercise touch, keyboards, VoiceOver, safe areas and split view on hardware. NoGraphicsAPI's Metal 4 backend requires OS 26+ and Apple GPU family 7 or newer. Include an older device on the browser path. |
| macOS and Windows native | The graphics library contains Metal and Windows Vulkan paths. The Petafab example uses the Linux SDL surface adapter. Goo also has a separate Rust/egui client with historical macOS evidence. | Build and package the editor, load fonts and shaders from the bundle, then run the moving-field replay against each window and text-input host. |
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

### GPUI Kit and Petafab on the same Wayland output

On December 11, 2026, we exercised the published Hello Grove text field and a Foil-prepared checkbox against the actual GPUI Kit Input and Checkbox at revision `d43226f5`. Both native windows used the same Goo Inter font, Intel GPU (`renderD129`) and 640×760 fullscreen headless Sway output at 240 Hz and scale 1. The external probe timed a virtual keystroke through the first compositor capture showing the glyph or checkbox change. The interval includes scheduling and readback. Native timing instrumentation was disabled for both comparisons. [Text replay](README.md#measure-a-local-edit) · [Checkbox replay](PORTABLE.md#ordinary-paint-and-meaning) · [Kit fixture](scripts/bench-gpui-input/README.md)

| Action | Petafab pooled p95 | GPUI Kit pooled p95 |
| --- | ---: | ---: |
| Insert a warmed W | 22.66 ms | 39.61 ms |
| Backspace the W | 22.72 ms | 40.65 ms |
| Check with Space | 31.31 ms | 39.12 ms |
| Uncheck with Space | 32.07 ms | 39.36 ms |

Each figure covers 400 observations across four trials with balanced host order. Each host discarded 12 warmup pairs per trial and used the same crop as its counterpart. Petafab recorded a lower p95 in every matched trial. Kit's per-trial insertion p95 ranged from 37.27 to 59.52 ms and Petafab's from 22.14 to 23.30 ms. We repeated the text sweep after a background shader compilation overlapped an earlier run. In the final sweep the Linux 10-second CPU pressure readings at the boundaries of each host's sample ranged from 1.64% to 2.25%.

In a separate instrumented Hello Grove replay, 20 committed characters produced zero worker requests and zero IPC bytes during typing. Dispatch inside the native handler took 8.65 µs p95. The p95 from handler entry through return from submit-and-present was 0.85 ms. Save sent the changed Content field once. A fresh Petafab process recovered the same note as Explorer. This measures the published single-line workspace editor. Cold glyphs, physical display latency and sustained mobile frame pacing need their own workloads.

### Scrolling an editable virtual pane

The published Foil ledger and Kit's `v_virtual_list` ran on the same Intel GPU, 640×760 fullscreen headless Wayland output at 240 Hz, and Goo Inter font. Each 616×240 pane shows five 48 px rows. Both hosts edit the first visible row before timing. The Kit fixture supplies a size for every source row at startup. The Foil fixture computes each requested row from its rank and stable key. Startup and physical display latency have separate measurement endpoints. [Foil source](../virtual-ledger/mount.foil) · [Reference fixture](scripts/bench-gpui-input/main.rs) · [Reproduction commands](README.md#open-an-editable-virtual-pane)

#### Locally retained Foil recipe

Petafab resolves the published recipe pin once and uses the installed Enki bundle to prepare unseen windows. The comparison recorded one entry GET for each of 32 Petafab sessions and zero requests during scrolling. Fresh pages pooled 64 samples per host and size. Revisits pooled 640. Four trials alternated host order and exercised both the front and the middle of each source. Petafab had the lower p95 in all four trials at every size for both workloads. Times below measure Page Down or Page Up submission through the first compositor capture showing the changed rows. [Scored harness](scripts/check_virtual_pane.py) · [Pooling method](scripts/pool_virtual_trials.py)

| Rows | Fresh Petafab p95 | Fresh Kit p95 | Revisit Petafab p95 | Revisit Kit p95 |
| ---: | ---: | ---: | ---: | ---: |
| 100 | 22.23 ms | 34.76 ms | 20.58 ms | 36.50 ms |
| 1,000 | 23.52 ms | 35.26 ms | 20.18 ms | 36.40 ms |
| 10,000 | 22.31 ms | 39.78 ms | 20.34 ms | 35.98 ms |
| 100,000 | 22.42 ms | 35.72 ms | 20.63 ms | 36.70 ms |

The independent worker timing used 48 random fresh nine-row windows and 96 revisits per size. Fresh preparation p95 was 2.28, 2.36, 2.24 and 3.90 ms respectively. Revisit p95 ranged from 0.064 to 0.077 ms. At 100,000 rows fresh preparation p99 was 9.50 ms. Opening a new workspace through its first prepared scene took 647–692 ms across the four launches. Preparation includes local evaluation, JSON decoding, validation and scene projection. The 240 Hz output has a 4.17 ms refresh interval. [Preparation profiler](scripts/bench_virtual_prepare.py)

All 56 complete local pages matched both the live full-preparation route and the recorded pre-optimization page digests. The native replay evicted the edited row, restored its selection and replaced the selected word without another click. It also checked pixels at both clip edges. These results cover a rank-derived, fixed-pitch single-line ledger. [Foil specialization and full preparation](../virtual-ledger/recipe.foil) · [Oracle replay](scripts/check_virtual_pin.py)

#### Input to presentation at 100,000 rows

The same 240 Hz headless Wayland fixture recorded the key, worker request, Foil call, scene reply, native frame and `wp_presentation` feedback on one monotonic clock. On the pre-fix key at capture p95 in a 64-page diagnostic walk, SDL dispatched at 0.24 ms, the native client received the scene at 18.22 ms, Vulkan submit-and-present returned at 19.25 ms, the compositor presented at 21.84 ms, and the first matching capture arrived at 31.73 ms. The local recipe accounted for 17.28 ms on that key. The previously reported 3.90 ms was the p95 of a separate worker-only sample. [Per-frame trace](scripts/trace_virtual_page.py) · [Sample alignment and phase durations](scripts/summarize_virtual_page_trace.py)

The Linux local evaluator now defaults to skipping Enki's huge-page hint. The resident source and published Foil pin stay the same. In four counterbalanced pairs of 128 fresh pages per process, all 12 pre-fix evaluator header waits over 5 ms coincided with a minor fault and a 2 MiB gain in resident memory. The longest call took 50.35 ms. With the new default the longest was 3.45 ms, and every returned page matched byte for byte. Evaluator median went from 1.93 to 2.01 ms and p99 from 13.28 to 3.01 ms. Set `PL_HEAP_HUGE=1` explicitly to repeat the earlier policy. [Local evaluator](host/local_recipe.py) · [Heap-policy comparison](scripts/trace_recipe_heap.py)

| 100,000-row p95 | Petafab before | Petafab after | GPUI Kit in after run |
| --- | ---: | ---: | ---: |
| Fresh Page Down to surface presentation, capture disabled | 9.42 ms | 5.84 ms | — |
| Fresh Page Down to first matching capture | 27.23 ms | 24.04 ms | 37.38 ms |
| Revisit to first matching capture | 22.32 ms | 22.28 ms | 35.96 ms |

The presentation-only runs pooled 128 fresh keys per policy in counterbalanced order. Each key waited for feedback on the actual Petafab surface. Fresh preparation p95 went from 7.49 to 3.23 ms in these runs. The scored comparison used the original uninstrumented pixel probe in both applications, with 64 fresh and 640 revisited samples per host. One pre-fix trace illustrates what that probe includes. Page Down moved the first visible row to 50,321. The key reached SDL at 0.89 ms, Petafab received the prepared scene at 3.44 ms, submission returned at 4.35 ms, the compositor presented at 6.87 ms, and the probe received the matching pixels at 22.96 ms. The direct presentation timing applies to this headless compositor. Measuring physical display latency requires a different endpoint. [Probe and reproduction](scripts/bench-gpui-input/README.md#trace-a-fresh-page-down)

#### Indexed Foil rows and matched surface presentation

On the same 100,000-row editable ledger, both hosts timed the virtual Page Down through the compositor's presentation of the changed window buffer. Four trials counterbalanced host and depth order. Each host took 64 fresh steps from each of two starting rows, 0 and 50,000, after one warmup per window. Both used Goo Inter, fullscreen 640×760 headless Sway at 240 Hz and the same Intel render device. Both probes left screencopy unbound throughout the key sequence. A separate protocol and pixel replay verified that Kit's feedback request followed the paint of the expected row and covered the buffer commit that displayed it. [Paired benchmark and commands](scripts/bench-gpui-input/README.md#trace-a-fresh-page-down) · [Commit verifier](scripts/bench-gpui-input/check-present-commits.py)

| Fresh Page Down to surface presentation | Median | p95 | p99 | Under 4.167 ms |
| --- | ---: | ---: | ---: | ---: |
| Petafab | 1.81 ms | 3.24 ms | 3.95 ms | 511/512 |
| GPUI Kit | 7.28 ms | 9.57 ms | 10.35 ms | 32/512 |

Petafab's four trial p95s ranged from 3.12 to 3.37 ms and Kit's from 8.86 to 9.91 ms. At the front and middle of the list, Petafab p95 was 3.14 and 3.34 ms, respectively. Kit measured 9.32 and 9.69 ms. These timestamps stop at headless compositor presentation. Physical panel scanout has a separate endpoint.

The old 5.84 ms key spent 2.67 ms calling the local Foil evaluator and decoding a full prepared page. The ledger's pin now publishes one prepared Goo textbox and the terms that bind its index, position, key, label and width. The host expands only the requested window and shares the immutable parts of the prepared row. The scene reply also carries shorter stable identities. A nine-row deep reply shrank from 8,274 to 4,752 bytes. All 512 measured pages were fresh cache misses with zero evaluator calls and zero origin requests. Complete worker preparation across those pages took 0.42 ms p95. Publishers with dynamic row data can still serve Foil-evaluated pages. [Foil row plan](../virtual-ledger/recipe.foil) · [Host bindings](host/local_recipe.py)

On Petafab's p95-ranked key, first visible row index 50,065, input reached SDL in 0.092 ms. The worker reached the provider 0.071 ms later, bound the page in 0.041 ms, and projected and returned it in 0.215 ms. Native scene application through submit took 0.254 ms. The remaining 2.567 ms elapsed between submit returning and compositor presentation. The only key over budget took 4.392 ms, including 3.461 ms after submit. On Kit's p95-ranked key, 1.101 ms elapsed before dispatch, 0.760 ms from dispatch to the target row's paint marker, and 7.705 ms from that marker to presentation. The last Kit interval includes the rest of rendering, submission and compositor scheduling. [Timing and validation](scripts/compare_virtual_presentation.py)

All 56 full-page comparisons matched live Goo layout and the saved pre-optimization layout digests. The native replay evicted the edited row, restored its selected word, replaced it without another click, and verified clipping after a half-row scroll. [Full-page oracle](scripts/check_virtual_pin.py) · [Native replay](scripts/check_virtual_pane.py)

#### Long runs and the 240 Hz input deadline

With screencopy disabled, 4,054 of 4,096 fresh Page Downs in the 100,000-row ledger arrived within one refresh in the original jittered workload. Input-to-presentation p95 was 3.524 ms, p99 was 4.173 ms and the maximum was 14.159 ms. Each key waited for the previous presentation before the jittered delay. [Replay commands](scripts/bench-gpui-input/README.md#trace-compositor-timing-and-drive-sustained-input)

The earlier 4.392 ms miss left 3.461 ms between submit return and presentation. A diagnostic replay of the same key and row (sequence 61 from the front, first visible index 305) took 3.753 ms total. In its 3.326 ms post-submit interval, the compositor received and applied the surface commit in 0.030 ms, then spent 3.022 ms awaiting its output frame signal. It reached scene build 0.012 ms later, reached output commit after a further 0.216 ms, and presented 0.045 ms later. In this 4,096-key diagnostic, 50 keys missed budget. On 47, waiting for the output frame was the largest post-submit stage and more than half of total latency elapsed after submit. The original trace only recorded the two ends of that interval. [Compositor instrumentation](scripts/bench-compositor-trace.c)

A separate open-loop run offered 8,192 fresh keys at 240.00 Hz over 34.13 s. The default FIFO mode eventually presented all 8,192 pages at an average of 230.38 per second including drain. Input-to-present p95 reached 1,380.05 ms. The last key waited 1,419.94 ms before SDL dispatch. With a Mesa mailbox override, the same workload produced 7,892 distinct presentations at 231.19 per second, with 300 discarded and a 5.33 ms p95 among presented keys. A separate instrumented FIFO run measured 225.86 output frame signals per second inside the headless compositor. These figures describe this Intel/headless Sway setup. [Cadence analysis](scripts/report_page_cadence.py)

#### Fixing the Linux headless output clock

wlroots 0.20.2 computes its headless timer delay as `1000000 / refresh_mHz` in whole milliseconds and rearms it on output commit. At 240 Hz this gives a 4 ms wait *after* repaint work. Across 4,094 traced single-commit intervals, mean frame-signal-to-commit time was 0.400 ms and mean commit-to-next-signal time was 4.028 ms. Their sum gives 225.86 frame signals/s. The Linux benchmark patch drives both pending frames and new damage from one periodic monotonic timer. The timer stops when the output is idle and resumes on the same refresh grid. Commits leave an active timer alone. An independent continuously ready backend check with about 0.41 ms of modeled work per commit measured 225.13 Hz before and 240.00 Hz after. [Upstream headless scheduler](https://gitlab.freedesktop.org/wlroots/wlroots/-/blob/0.20.2/backend/headless/output.c) · [Clock patch](scripts/wlroots-0.20.2-headless-pacing.patch) · [Reproduction](scripts/bench-gpui-input/README.md#test-headless-fifo-pacing-on-linux)

Private Sway runs used the original Petafab renderer with two frame slots, the same Intel GPU, the same 100,000-row ledger, FIFO presentation and screencopy disabled throughout the timed input. Each run offered 8,192 fresh Page Downs at 240 Hz over 34.13 seconds. The harness verified the loaded wlroots library, every scroll offset, every cache miss and distinct surface presentation timestamps. The stock and patched runs below measured 0.028 and 0.024 ms p95 respectively to reuse a GPU frame slot.

| Headless FIFO | Unique pages | Presentation rate | Input-to-present p95 | Earlier keys awaiting SDL dispatch at last input |
| --- | ---: | ---: | ---: | ---: |
| Stock wlroots | 8,192 | 226.64/s | 1,924.64 ms | 454 |
| Patched wlroots | 8,192 | 239.97/s | 8.94 ms | 0 |
| Patched wlroots, repeat | 8,192 | 239.91/s | 16.09 ms | 1 |

Across the first patched run there was at most one prior key waiting for SDL dispatch at input arrival. The median was zero in each of eight consecutive 1,024-key blocks. Up to two earlier pages were still in flight. The input-to-present median was 4.52 ms. The uninstrumented repeat peaked at two earlier keys waiting for dispatch. Each submitted page received a distinct presentation timestamp in both runs.

The full server-side audit matched 8,193 feedback requests including warmup to separate attached buffers and actual presentation events. During that repeat the output delivered 238.62 frame signals/s and 235.29 distinct pages/s. The median output-signal interval was 4.167 ms. The interval between the first and last scored presentations contained 8,307 frame signals and 8,191 output commits. GPU frame-slot waits reached 7.83 ms at p99. The last input arrived with 163 earlier keys still waiting for dispatch. At a fixed 240 inputs/s, a skipped refresh can leave a persistent queue even after ordinary 4.167 ms intervals resume.

An earlier timer prototype retained wlroots' immediate redraw path for idle damage. It delivered 240.01 distinct pages/s and 2.29 ms input-to-present p95 in a scored run. An instrumented repeat showed roughly 480 output frame notifications/s because idle damage could wake the compositor between timer ticks. That observation led to scheduling damage on the same tick source in the final patch. During GPU contention, two additional runs of the earlier prototype delivered 212.60–213.59 pages/s. GPU frame-slot waits reached 12.11–12.92 ms p95. The original renderer uses two slots. The source count, fresh page checks, Intel GPU and fullscreen mode were the same throughout. [Cadence and queue checks](scripts/report_page_cadence.py)

#### HTTP page baseline

| Rows | Revisit, Petafab p95 | Revisit, Kit p95 | First visit, Petafab p95 | First visit, Kit p95 |
| ---: | ---: | ---: | ---: | ---: |
| 100 | 25.6 ms | 46.7 ms | 371.0 ms | 50.6 ms |
| 1,000 | 24.0 ms | 43.1 ms | 449.6 ms | 47.2 ms |
| 10,000 | 25.3 ms | 38.2 ms | 486.4 ms | 37.0 ms |
| 100,000 | 27.0 ms | 40.7 ms | 561.1 ms | 32.4 ms |

Each p95 measures virtual key submission through the first compositor capture that shows the page change. Four trials alternate host order and test at the front and halfway through the list. Revisited pages pool 640 Page Down/Up samples per host and size. First visits pool the same eight unseen forward pages per location and trial, for 64 samples. The comparison rechecks both hosts' crop geometry, GPU, output mode and raw samples. Window initialization, editing and warmups precede scoring. Timing varied across trials. At 100,000 rows Petafab won two of four matched trials on cached pages and Kit won all four on fresh ones. [Headless replay](scripts/check_virtual_pane.py) · [Aggregation](scripts/pool_virtual_trials.py)

The correctness replay edits row 50,001, selects the word “draft” and pages away five times to evict its window. On return the host fetches a fresh Foil page, restores the draft and keeps the selection. Typing “note” replaces the selected word without a click. A half-row wheel movement mounts ten rows and clips the partial rows at the top and bottom. The replay checks pixels on both sides of the clip edges and row origins against the full fixed-pitch layout. Attributes that identify the source generation and row also isolate independent panes. Edits in this fixture last for the window session. [Editable virtual pane contract](PORTABLE.md#fixed-pitch-pane-publication)

A separate worker-only run at the same 616 px width measured 96 cached preparations and 48 random, previously unvisited window preparations per size. Every sampled window mounted nine rows. Cached p95 ranged from 0.080 to 0.122 ms. First-visit p95 ranged from 293 to 348 ms across the four sizes, with similar times at 100 and 100,000 rows. The visible first-visit sweep slowed as modeled count increased. These measurements do not isolate a cost proportional to total rows.

For another 48 deep windows in the 100,000-row source, a request to Eden on localhost took 343.44 ms p95 to return headers. Reading the roughly 16 KiB body took 0.21 ms p95 and decoding its JSON took 0.70 ms p95. Each stage's p95 uses the same 48 requests. The pane synchronously waits for Eden to produce the new page. A cached page avoids that request. Run `bench_virtual_prepare.py` with `--widths 616 --http-detail` after the compositor comparison to reproduce the breakdown. [Preparation and HTTP profiler](scripts/bench_virtual_prepare.py)

### Existing platform runs

The December 2026 Apple-target check used Linux-prepared glyph metrics and the same test atlas slots on both CPU architectures. At 2× scale the wrapped field moved the next field and all six of its glyphs by 36.3 pixels. The two frames contained 29 and 30 instances, and all 4,720 bytes matched. This checks the CPU paint code and shared instance layout. The Metal stages reach source generation on this machine. Compiling a `.metallib` requires the Apple Metal tools; verifying presentation requires an Apple graphics runtime.

On the December 2026 Linux run, an idle 1280×800 editor on a private 240 Hz Wayland output went from 229–232 buffer submissions per second to zero. Initial, wrapped, restored and resized captures matched the original pixel for pixel. In three interleaved 500-edit trials on two fields, the median trial p50 for the worker round trip fell from 215 to 108 µs and the median trial p95 from 721 to 605 µs. These timings stop when the native client receives the updated caret. On a 256-field transport fixture, changing one selection took 24 bytes versus 22,938 for the full packet.

Content edits still ask Foil to lay out the column. Petafab now requests only the code boxes, paint, font size and line data it consumes from that preparation. In the two-field, 160 px case, the edit that wraps the upper field and moves the lower one fell from 35.44 to 15.42 ms p95. Backspace restoring the original layout fell from 39.80 to 15.14 ms p95. Each measurement used 64 pairs after eight warmups. The native packets matched the full Shrine oracle byte for byte. This covers model dispatch, layout, JSON transfer and native packet encoding. For 240 Hz, the next experiment is to retain each unchanged field's prepared lines by ID, apply the edited field's height delta to the siblings below it, and use the full layout to check their positions after each edit.

Set `WISP` to the Shrine runtime and build `example_goo_atlas` in the adjacent NoGraphicsAPI checkout. The selection check only needs Wisp. The idle check measures the live editor's Wayland surface.

```sh
python3 extras/mounts/goo/scripts/check_gui_selection.py
extras/mounts/goo/bin/petafab-gui --test
python3 extras/mounts/goo/scripts/check_idle_frames.py
```

The GUI transport accepts the original full-snapshot greeting and a versioned greeting for retained selections. A new connection receives the complete initial snapshot. A focus-only reply is 12 bytes. Each changed field adds 12 bytes for its index, caret and anchor. The Foil model still walks the field list to detect changes. Content, field order or a new display preparation produces a full snapshot. The native client validates the complete selection update before replacing any caret. Host hit-testing continues to use the geometry of the displayed frame.

For Explorer's binding benchmark, pass the Mash checkout that supplies Playwright and optionally the previous adapter. In a touch-emulated Chromium viewport, synchronous DOM mounting and binding fell from 1.7 to 0.8 ms p95 for 32 controls and from 37.4 to 8.8 ms p95 for 384 controls (40 interleaved samples per version after warmup). A 384-control remount still exceeds the 4.17 ms frame interval at 240 Hz before style, paint or presentation. Long lists need to limit the number of controls remounted during scrolling.

```sh
node extras/mounts/explorer/scripts/bench-action-bindings.mjs /path/to/mash
```

The browser interaction check writes and restores a note. Run it against a disposable Eden instance with Hello Grove mounted. It exercises touch, input-method composition, a guarded save and fallback to the Values editor.

```sh
BROWSERS=chromium node extras/mounts/hello-grove/check-browser.mjs "$EDEN_URL" /path/to/mash
```
