# Operate a live Petafab window from Foil

[Foil API](surface.foil) · [Action ticket](ticket.foil) · [Editor](../petafab-editor/README.md) · [Stage reflection](../petafab-engine/REFLECTION.md) · [Headless test](test.mjs)

## Inspect a component

Try [a card with three Grove views](../petafab-card/README.md) in Eden
before attaching a window. `surface/view` reads a published declaration
and a record. `surface/describe` accepts the two existing myths directly.
Both return the effective role fields, slot, projection reads, whole-record
flag and current control paths. They use Goo's own contract check and
lowering. The result omits field values. Control presence can still depend
on the data, so use the same access boundaries as the record itself.

For an attached gallery use the existing discovery procedure below.

```foil
(surface/origins (surface/open "goo_stage/program"))
(surface/explain (surface/open "goo_stage/program") "/surface/palette")
```

The first query gives [overlay precedence](../goo-paint/README.md#inherit-properties)
for the current surface. Compare a styled component with a Base dialog
that resets the application theme. The second shows observed dependencies.
Older peers without origins return an empty row.

## Select and replace

From the Shrine checkout, run the [preview](../petafab-engine/dev) in one terminal.

```sh
extras/mounts/petafab-engine/dev --live editor
```

Open the complete URL printed by the preview, including `#live=…`. The preview removes the fragment after pairing. Use the original link to pair again after a reload. Keep that link private. Select the **n** in **answer** in the Result field.

In a second terminal at the same checkout, copy the printed `Attach with` command. It has this form, with a different private file for each preview.

```sh
EDEN_PEER_FILE="/absolute/path/from/the/preview/peer" x/eden-foil --repl --mount petafab-live
```

The [launcher](../../../x/eden-foil) uses the locked Enki runtime through Nix or an explicit `WISP` executable. The initial compiler build is cached. At `>`, enter one expression per line.

```foil
(surface/list 0)
(surface/ids (surface/open "editor/program"))
(surface/focused (surface/open "editor/program"))
(surface/selected (surface/focused (surface/open "editor/program")))
(surface/capture eden "editor/program")
(surface/replace eden "OO")
(surface/focused (surface/open "editor/program"))
```

The selection is a Foil record with `id`, `anchor`, `caret` and the field's full `text`. For this edit, `lower` starts at byte gaps 1 and 2. `surface/selected` returns `"n"`. The replacement returns `200` and the editor shows `aOOswer` with both gaps at 3. Gaps count UTF-8 bytes, so selecting a single `界` spans three bytes. A backwards selection preserves its original anchor.

`surface/focused` is read-only. `surface/capture` reads the selection **and** remembers its current replacement ticket. Use that returned selection to decide whether to edit. After a successful capture, run `surface/replace` on a separate line. Each line reads a fresh Eden snapshot. Only capture while the field is focused and composition has ended.

To test a conflict, capture again, move the selection in the editor, then try `(surface/replace eden "STALE")`. Expect `409` and no change. Read and consider the new selection before making a new capture. A failed capture leaves the previous ticket alone. Keep the window open for the next example.

## Attach a native SDL window

The same live preview accepts an SDL stage. Follow the [SDL build instructions](../petafab-engine/README.md#sdl-desktop-shell) and rebuild the driver for wake event support. Build the editor once and serve that site.

```sh
extras/mounts/petafab-editor/build
extras/mounts/petafab-engine/dev --live .check/petafab-editor
```

In a second terminal, substitute the exact private link the preview printed. No browser needs to be open.

```sh
PETAFAB_LIVE='http://127.0.0.1:8775/#live=…' \
  node extras/mounts/petafab-engine/sdl/run.mjs .check/petafab-editor \
  --driver .check/goo-sdl/goo-sdl.node
```

Use the preview's Eden command in another terminal. Select some text in the SDL window and use the same `surface/capture` and `surface/replace` commands as above. With both windows connected, select one by its handle. Keep `PETAFAB_LIVE` scoped to the one process.

The [native adapter](native.mjs) runs the shared connection in a worker. It queues a message and pushes an SDL wake event. The window thread runs the operation and draws its result. Idle input still sleeps in SDL, with no refresh timer or extra listener. An unpaired launcher skips the worker.

## Attach Goobase or a published workspace

Build the [native package](../goo/README.md) once. Start a private peer with
`extras/mounts/petafab-engine/dev --live gallery` or point `--live` at an
existing site directory. Keep the preview running. Pass its complete private
link to just the window you want to control. No browser is required.

```sh
PETAFAB_LIVE='http://127.0.0.1:8775/#live=…' \
  extras/mounts/goo/bin/petafab-gallery --page base/input
```

Run the printed `EDEN_PEER_FILE=… x/eden-foil --repl --mount petafab-live`
command and enter these expressions. After focusing the field, select two
letters with Shift and the arrow keys in Goobase.

```foil
(surface/discover eden)
(surface/ids (surface/open "goo_stage/program"))
(surface/invoke (surface/action (surface/open "goo_stage/program") "base-form/input" "focus") "")
(surface/capture eden "goo_stage/program")
(surface/selected (surface/focused (surface/open "goo_stage/program")))
(surface/replace eden "Ω")
```

The first replacement should return `200`. Repeating the last line, or moving
the caret between capture and replacement, should return `409`. Capture again
to act on the current selection. Use the same private link with
`extras/mounts/goo/bin/petafab-workspace URL` and discover `goo_stage/workspace`
to operate a published panel. Only mounted controls are available. Scrolling
a selected row out of view invalidates a captured edit.

The [native adapter](../goo/host/surface.hpp) uses one optional peer thread.
The window thread re-reads the mounted controls, checks the session and
revision in [Foil](../petafab-engine/reflection.foil) and applies accepted
operations through the window's normal input handlers. With no
`PETAFAB_LIVE`, the native window starts without pairing.

Run `node extras/mounts/petafab-live/test-native.mjs` after building the
package. It uses a private headless Sway seat, `swaymsg`, `wtype` and a
Wayland-compatible Vulkan device. Set `GOO_WORKSPACE_URL` to a published
`/virtual-ledger` endpoint to include the 100,000-row workspace case.

## Inspect a component's parts

Pair a single Goobase window as above with `--page files`. In the Eden REPL, inspect **All files**, ask what it accepts and clear it.

```foil
(surface/parts (surface/control (surface/open "goo_stage/program") "component-choice/checkbox/all-files"))
(surface/input (surface/control (surface/open "goo_stage/program") "component-choice/checkbox/all-files") "input")
(surface/invoke (surface/action (surface/open "goo_stage/program") "component-choice/checkbox/all-files" "input") "false")
```

The mixed control reports `focus`, `indicator`, `mark` and `label`. Its input kind is `bool`. Passing `"mixed"` returns `400` because the group derives that state from its children. Passing `"false"` returns `200`. Repeat the first line and the mark is gone.

Open **Virtual List** in the same window (`base/virtual-list`). Jump to the end and inspect the mounted rows.

```foil
(surface/invoke (surface/action (surface/open "goo_stage/program") "virtual-list/rail" "input") "3199810")
(surface/parts (surface/control (surface/open "goo_stage/program") "virtual-list/rail"))
```

The rail takes a `nat` pixel offset. The projection includes the frame, visible row labels through `customer/99999/label` and the thumb. Each part has an ID and a name. The control owns the action ticket.

## Publish and resume a running session

```
(surface/discover eden)
:ls io/repl/surfaces
(surface/registered eden (surface/saved eden).session)
(surface/focused (surface/resume (surface/registered eden (surface/saved eden).session)))
```

Run these after the selection example. `surface/discover` takes one snapshot of the connected windows. A published Shrine hand reconciles it with `/0x11/io/repl/surfaces` in one commit. Each `$<session>` child contains a [Foil window record](ticket.foil) with the full session ID, entry and pin. The hand leaves unchanged windows alone. Run discovery again to remove disconnected records.

`surface/registered` reads a record directly from the namespace. You can supply the full quoted ID from `:ls` without the leading dollar sign in place of `(surface/saved eden).session`. `surface/resume` contacts that one window and checks all three identity fields before returning the current controls. This skips a second enumeration and prevents a closed editor from silently resolving to a different window. Selection, field contents and credentials stay outside the directory. A published identity is a snapshot, so a fresh request can still fail after a disconnect.

## Discover another control

`surface/list` shows registered windows for this preview. Open the paired link twice and the same entry name becomes ambiguous. Supply the displayed handle including `#` instead, for example `(surface/open "#12345678")`. A handle, entry or full session ID must match exactly one registered window. `(surface/sessions 0)` returns the raw descriptors including the pin hash. Session identity distinguishes two instances of the same code.

```foil
(surface/actions (surface/control (surface/open "editor/program") "lower"))
(surface/input (surface/control (surface/open "editor/program") "lower") "replace")
(surface/invoke (surface/action (surface/open "editor/program") "lower" "activate") "")
```

A control advertises actions for its current state. Pass an empty string for an action without input. Hidden, disabled and duplicate targets cannot be invoked. A field marked sensitive omits its value and selection. A generic invocation checks the same ticket as the [preview inspector](../petafab-perf/README.md).

| Result | Meaning |
| --- | --- |
| `200` | The stage accepted the operation. Read the resulting state to confirm its effect. |
| `400` or `403` | Invalid input or action unavailable. |
| `409` | The session or revision changed. Replay and stale edits fail here. |
| `410` | The target disconnected. A new window cannot inherit its ticket. |
| `429` | The preview has too many outstanding requests. |
| `504` | Response timed out. Check the current state before retrying an edit. |

## Inspect mounted dependencies

Pair a Goobase preview as above and open **Chart** or **Plot**. These
expressions read the latest retained Foil preparation in that window.

```foil
(surface/dependencies (surface/open "goo_stage/program"))
(surface/explain (surface/open "goo_stage/program") "/sys/goo/geometry")
(surface/explain (surface/open "goo_stage/program") "/sys/goo/transform")
(surface/projection (surface/open "goo_stage/program"))
(surface/explain (surface/open "goo_stage/program") "/surface/palette")
```

For a 1001 to 1002 px resize at height 720, the card gets one pixel wider.
The transform lists `/sys/goo/layout/width` in `changed`. The geometry revision
stays fixed. `reads` and `subscribers` come from the mounted graph.
`updated` indicates a new output revision since the preceding derivation.
A revision belongs to one mount. Compare snapshots from the same session
and page, and start again after remounting.

`surface/projection` reports the latest preparation path, continuation
owner when present, area, palette, direction, local reset and any retained
shape constraints. Each constraint records the child, measurement basis,
height and valid width interval. The upper bound is exclusive and zero
means unbounded. An empty constraint list is normal for a producer with
its own layout. The query returns an empty list without a mounted story.

For a styled story, `/surface/palette` observes the missing local override
and the application palette. Switch to a Base story. Its local reset
shadows the application, so only `/local/palette` remains in `reads`.
The same rule applies to `/surface/direction`. The projection path describes
how the frame was prepared. Use the profiler below for execution counts,
including computations whose outputs stayed equal.

On either **TextView** page or **Text Selection**, extend a selection within
the visible text, then inspect the same surface again.

```foil
(surface/explain (surface/open "goo_stage/program") "/sys/goo/caret")
(surface/explain (surface/open "goo_stage/program") "/sys/goo/geometry")
(surface/explain (surface/open "goo_stage/program") "/sys/goo/window")
```

Moving only the caret leaves geometry and the visible window unchanged.
Geometry lists the window as a subscriber. Compare the two pages to see
how the same slot name can have different inputs and subscribers.

The existing `describe` request asks the resident program for these names
and revisions on demand. It exposes no slot contents or write capability.
A driver-only hover preview or scroll translation can happen between Foil
preparations. The report covers the last Foil computation. Uninstrumented
pages and full projections have no mounted dependencies. Use
`surface/dependencies` for discovery before requesting an individual slot.

The [shared paint programs](../goo/README.md#retain-a-component-in-foil)
also expose measured edges, clipped rows and conditional reads. In
`base/dialog`, inspect the editor closed, open it and type a name, then
press Escape. While closed, the editor only reads the open flag. With
recording enabled, history also shows when it subscribed to the draft.

```foil
(surface/explain (surface/open "goo_stage/program") "/gov/goo/modal/editor")
(surface/history (surface/open "goo_stage/program") '/gov/goo/modal/editor)
```

In `base/motion`, select Keyframes and compare
`/gov/goo/motion/tabs` with `/gov/goo/motion/body`. In
`component/scrollable`, compare `/sys/goo/window` with
`/sys/goo/transform` on a small vertical scroll. In `component/textarea`,
edit the auto-growing field and inspect `/gov/goo/textarea/section/grow`
and `/sys/goo/transform` for the child and parent.

The [native sculpt editor](../geometry/README.md#inspect-a-stroke-from-eden)
uses the same calls under `sculpt/program`. For example,
`(surface/explain (surface/open "sculpt/program") "/gov/sculpt/preview")`
shows how the preview subscribes to brush and mesh changes only while a
vertex is selected. The editor exposes inspection only.

## Profile a native window

For a timeline, hotspots and per-sample costs use the [Shrine profiler](../profiler/README.md).
It is included in this mount. Once paired, capture a window by its entry or
handle and inspect the frozen data on subsequent prompt lines.

```foil
(profiler/save eden '/chart (surface/trace "goo_stage/program"))
(profiler/show (profiler/load eden '/chart) 240)
(profiler/zoom (profiler/load eden '/chart) 0)
```

Start `extras/mounts/petafab-engine/dev --live gallery`. Copy the private URL
into one of these commands, then use the preview's printed Eden attach command.

```sh
PETAFAB_PROFILE=1 PETAFAB_LIVE='http://127.0.0.1:8775/#live=…' extras/mounts/goo/bin/petafab-sculpt
PETAFAB_PROFILE=1 PETAFAB_LIVE='http://127.0.0.1:8775/#live=…' extras/mounts/goo/bin/petafab-gallery --page component/chart
```

`surface/discover` marks recording windows with `[profile]`. Use the printed
session handle instead of the entry name when several windows have the same
entry. Move a vertex before asking for a sample.

```foil
(surface/discover eden)
(surface/profile (surface/open "sculpt/program"))
(surface/why (surface/profile (surface/open "sculpt/program")) '/gov/sculpt/preview)
(surface/hotspots (surface/open "sculpt/program"))
(surface/history (surface/open "sculpt/program") '/gov/sculpt/preview).rev.at(0).work
(surface/why (surface/profile (surface/open "goo_stage/program")) '/sys/goo/transform)
```

Each window keeps its last 32 completed Foil transitions and the preceding
slot observations. History is oldest first and includes retained samples.
Inspection doesn't advance the recording. By default the recorder omits
command payloads. It never keeps editor text, a mesh, or a PLAN root.
The existing `surface/explain` accepts a
string and works with recording disabled. `surface/why` and `surface/history`
take a Foil path.

* `status` tells whether the computation ran, a source published a change,
  or the slot was retained. `updated` compares output revisions independently.
  A computation can run and still leave its output unchanged.
* `causes` lists changed inputs from the **previous** subscriptions. A cold
  or explicitly scheduled computation can have no changed inputs. `reads`
  lists the new inputs. On release, look for geometry and brush in
  `edges.removed` even though preview now reads only selection.
* Both `total` and per-slot `cost` use [`profiler/cost`](../profiler/profiler.foil).
  Foil clients that constructed `surface/cost` directly can switch to
  `profiler/cost` with the same four arguments.
  `total` reports derived runs, Enki law entries, new PLAN heap bytes across
  collections, and elapsed nanoseconds for the host call. Per-slot `cost`
  measures the interval from entering `derived/evaluate` to entering
  `derived/commit`. Lazy work forced outside that interval appears only
  in the total. Outputs of one computation share its cost. Hotspots rank
  slots by accumulated interval time over the recording. These per-slot
  figures overlap. Use `profiler/hotspots` on a capture to count each
  producer once across its outputs.
* `geometry_bytes` counts actual writes to the sculpt position bank.
  `pending` means a patch is waiting for a draw. `index_bytes` counts
  temporary stroke indices separately. A drag can update shader parameters
  with zero position writes.

The native [meter](../goo/host/plan.c) installs Enki's process-wide enter
hook only at launch with `PETAFAB_PROFILE=1`. Each measured interval belongs
to one evaluator on the calling thread. The [recorder](../goo/host/profile.hpp)
reads a value-free Foil snapshot after timing. Each publication supplies
the names once. Later observations carry numeric revisions and read ports
per node, including edge changes that leave a revision untouched. A page
switch or a mismatched port layout refreshes the schema. Older frames keep
their own names until the ring rolls over. Only an inspection expands the
numeric records into the existing wire format. Recording still adds work.
Benchmark normal latency with the flag unset. GPU time,
presentation latency and driver-only translations are outside the timer.
The recorder supports up to 64 sequential derived evaluations per transition.

See [budget checks](../profiler/README.md#check-a-performance-budget) for
per-event thresholds and retention assertions. The optional [Goo report](../profiler-view/README.md)
mount includes these same Eden commands and renders a saved recording offline.
An incomplete sample returns an error. WASM and full projections retain
their existing inspection capabilities without the native meter.

Run `FOIL_MOUNT=petafab-live extras/mounts/goo/host/export-pin --test live_surface_tests`
to exercise a branch that switches dependencies without changing its result.

## Catch a slow transition

With `PETAFAB_PROFILE=1`, set `PETAFAB_PROFILE_TRIGGER_NS=4166666` at launch
to freeze the 32-event ring on the first Foil call above one 240 Hz period.
Optionally add `PETAFAB_PROFILE_EVENT=preview` to target just that event.
The native producer stops recording immediately. Interaction continues.
Pending position writes can still finish. Relaunch to arm another capture.

Use the Eden console to follow one window. The example waits up to 30 polls
and saves the available history through the first slow preview.

```foil
(surface/watch eden "sculpt/program" '/spike (profiler/timing 4166666).set_event("preview") 30)
(profiler/show (profiler/load eden '/spike) 240)
```

The live timeline prints on new observations, with a one-second pause between
requests. The number range describes new samples. The bars and p95 describe
the current ring. A gap reports events lost before the read. Use the native
trigger for short bursts. Polling alone can miss an overwritten event.
`watch` checks the first window it resolves and never switches sessions.
It accepts 1–3600 polls and a single local name. It returns 200 after saving,
204 if no completed event failed the rule, 400 for invalid arguments or 409
for a conflicting name. It waits for pending writes before checking an event.
The native trigger covers the entire measured call. Eden can also check
individual producers, allocations and retention using a `profiler/budget`.

The compiler supplies source locations for mounted declarations. The meter
records the first named Foil law outside the derived scheduler in each span.
The inspector omits unresolved or ambiguous names. The location names a
declaration. Its producer cost can include callees and multiple code paths.
See [replay and source inspection](../profiler-view/README.md#replay-a-sculpt-stroke)
for the opt-in numeric command recording.

## Inspect types and pins

Ask the Foil compiler for the selection schema and the replacement signature. `^` inspects the type without evaluating the operand. The second pair reads the deployed Enki graph for this specific window. The first direct child of the root should have the hash shown by the final line.

```foil
(^ surface/selection)
(^ surface/replace)
(surface/inspect (surface/open "editor/program") row[nat]/empty 0).parts.at(0)
(surface/inspect (surface/open "editor/program") [0] 0).hash
```

`surface/inspect` accepts a live description, a path of direct child ordinals and a page offset. Its result provides `hash`, `kind`, `arity`, `count`, `start` and up to 32 hashes in `parts`. It follows pin references without evaluating their bodies. See the [pin inspection contract](../petafab-engine/REFLECTION.md#inspect-the-code-behind-the-controls) for limits.

Ctrl+D ends the prompt and Ctrl+C stops the preview.

## What runs where

The local terminal compiles Foil expressions against the published mounts. The lexical `eden` binding can read records and send inputs to local published hands. `:pwd` and the namespace commands remain available. This disposable prompt runs Helm directly without starting an HTTP listener. Use trusted mounts and expressions. The process can read its staged files and communicate with the local preview.

[`surface/remember`](surface.foil) is a Shrine command hand. It records only session ID, revision, control ID and operation under `/0x11/io/repl/selection`. `(surface/saved eden)` reads the ticket. The hand commits against the prompt's namespace revision and leaves a receipt. The actual edit goes to the live stage, which independently checks the current revision and advertised actions. The text stays in the app and the prompt's read result. Avoid sharing transcripts containing private field values.

[Foil](surface.foil) selects the target and specifies the operation and arguments. The [local peer](peer.mjs) uses the preview's existing loopback HTTP port to enumerate connections and deliver bounded messages. It knows no editor or stage commands. Both hosts use the [shared adapter](window.mjs) to call only functions explicitly exposed by the preview capability. The page grant permits registration and replies. A separate private file outside the served tree grants the terminal enumeration and delivery. A timeout leaves the result uncertain.

No Foil source travels to the browser. The preview uses Node and the existing browser driver. It needs neither Python nor a browser debugging connection. Regular builds and ordinary launches do not register. Keyboard and pointer updates run locally even when the REPL is closed.

Run `extras/mounts/petafab-engine/check --build live` to replay this flow headlessly with Chromium, Playwright and Wisp. Set `GOO_SDL_DRIVER` to the rebuilt addon to include an offscreen native window. The test reads Chromium's input mirror independently of the REPL and verifies session publication, removal, routing, stale edits and isolation between windows.
