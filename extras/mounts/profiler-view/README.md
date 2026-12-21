# Shrine Profiler in Goo

Follow a live recorder or open a saved capture as a Petafab stage. The [Foil component](view.foil) takes ordinary [Shrine profiler values](../profiler/README.md), uses Goo paint and vector typography, and publishes controls through stage reflection.

## Watch a live editor

From the checkout root, run `extras/mounts/profiler-view/watch --sculpt`. This opens a [sculpt editor](../geometry/README.md) and an inspector in one Linux process. The build uses the sculpt toolchain, FreeType and the [NoGraphicsAPI](https://github.com/RosiCrucial/NoGraphicsAPI/tree/petafab) multi-window API. Set `PETAFAB_ROOT` if that checkout is outside the usual sibling directory. A first run publishes the compiled pins. Subsequent runs reuse them.

- [The sculpt kernel](producer.foil) exposes numbered revisions and subscriptions. After each transition the SDL thread reads the rooted checkpoint and reconstructs its small rows of natural numbers directly on the inspector's Enki stack. Neither heap holds pointers into the other. This diagnostic mode runs the kernel synchronously to preserve the thread-local evaluator meter. The ordinary editor uses an Enki actor for brush commits.
- [The inspector](native.foil) retains 32 samples and their predecessor. A paused view retains one additional bounded history. The selected event and predecessor go through the same [comparison](../petafab-live/surface.foil) as Eden. Source sites come from an embedded table. The session carries no mesh, command log or remote grant.
- [The native window](monitor.hpp) takes typed paint and text positions from Foil. Both windows use one GPU device with independent swapchains and frame fences. The inspector refreshes on change up to 60 times per second during a drag. Closing the inspector ends capture. Closing the editor exits the pair. The live pair requires no JavaScript, WASM, JSON messages or network peer.
- Run `extras/mounts/profiler-view/watch --sculpt --bench` on a dedicated display for the 100,489-vertex benchmark. It interleaves metered and unmetered evaluations of the same instrumentable kernel. It then submits 2,048 editor updates at a target of 240 Hz and draws the inspector every fourth update. Each series excludes 64 warmup updates. The timings end at host submission. Set `PETAFAB_MESH_TRACE=1` for per-frame CPU stages and GPU timestamps.

## Attach to another process

The optional browser viewer reads a profiled [live session](../petafab-live/README.md#profile-a-native-window). It uses the Foil build toolchain and Node's built-in HTTP server.

```sh
EDEN_PEER_FILE=/path/to/peer extras/mounts/profiler-view/watch sculpt/program
EDEN_PEER_FILE=/path/to/peer extras/mounts/profiler-view/watch goo_stage/program
```

Open the private loopback link printed by the command. If several windows publish the same entry, pass an exact session ID or a quoted `'#handle'`. Keep the link private. It grants read access to that recording until you stop the command with Ctrl+C. Reopen the original link to reload.

- Drag a vertex vertically. **Live** follows the newest completed event. Select a computation to see its causes or open **Source**. The graph and p95 cover the last 32 recorded Foil transitions. Orange bars exceed 4,166,666 ns for the whole call.
- Press **Space**, click **Pause**, select a bar or use **Peak** to hold a local copy while the editor continues. Step with Left and Right, then click **Resume** or press **Space** again. Only the current window of history is available on resume. Remote trigger captures remain frozen.
- The [viewer](viewer.mjs) runs the pin in the standard Petafab browser host. It requests one update at a time, skips unchanged recordings and stops polling while paused or hidden. The [transport](feed.mjs) indexes each reply by UTF-8 byte offset. [Foil](live.foil) computes the timeline and decodes the selected event and predecessor with Eden's comparison.

The [local server](watch.mjs) keeps the Eden grant and accepts only profile reads on the selected session. It never switches sessions after a disconnect. The recording excludes replay commands, viewer rendering and GPU presentation.

## Try a Foil capture

From the Shrine checkout, run this in Bash. Each line of the heredoc is an Eden expression. The terminal and the viewer use the same capture and budget.

```sh
set -o pipefail
x/eden-foil --mount profiler-view --repl <<'FOIL' | extras/mounts/profiler-view/build .check/my-report
(profiler/save eden '/cold (profiler/bench[row[nat]] "range" 0 32 (\ i=nat (row/range i (add i 1024)))))
(profiler/save eden '/warm (profiler/bench[row[nat]] "range" 8 32 (\ i=nat (row/range i (add i 1024)))))
(profiler/audit eden '/warm '/latency (profiler/timing 1000000))
(profiler_view/emit (profiler_view/open (profiler/load eden '/warm) (maybe/some[profiler/capture] (profiler/load eden '/cold)) (profiler/result eden '/warm '/latency).rule row[profiler_view/source]/empty))
FOIL
node extras/mounts/goo/wasm/serve.mjs .check/my-report 8781
```

Open [the local stage](http://127.0.0.1:8781/). The supplied loopback server serves static files. Any static host supporting modules and WASM works. The build helper uses Bash, sed and jq to select one explicitly emitted pin and install the existing browser host. No Eden process is needed after export.

## Inspect a recording from a running editor

Start the [profiling peer](../petafab-live/README.md#profile-a-native-window), drag a vertex, and provide its printed `EDEN_PEER_FILE` to the same launcher with `--mount profiler-view`. Supply these lines instead of the example workload.

```foil
(profiler/save eden '/stroke (surface/trace "sculpt/program"))
(profiler/audit eden '/stroke '/drag (profiler/budget '/gov/sculpt/preview (profiler/limits 100000 32768 0)).set_event("preview").set_keep(["/gov/sculpt/geometry" "/gov/sculpt/positions"]))
(profiler_view/emit (profiler_view/open (profiler/load eden '/stroke) maybe[profiler/capture]/none (profiler/result eden '/stroke '/drag).rule row[profiler_view/source]/empty))
```

`open` takes the current capture, an optional baseline, one rule and optional source excerpts. It filters both captures by the rule's event. Each must have 1–240 matching samples. A baseline must share the same entry and availability of counters. Use comparable workloads. The stage shows the first ten characters of a known pin.

**Source** shows the observed declaration, its mounted file under `extras/mounts`, line and column, the slot revision and changes to its subscriptions. Use Left and Right to step through samples. Read the complete list through `profiler/property_at`. Each capture carries its own locations. An explicit `profiler_view/excerpt` can override the display with up to six lines from a trusted local file. A baseline with a different or unknown pin cannot inherit that override. Remote labels never trigger file reads. Treat reports with source excerpts or sensitive labels as private.

## Replay a sculpt stroke

Add `PETAFAB_PROFILE_REPLAY=1` alongside `PETAFAB_PROFILE=1` when launching the native sculpt editor. This records the numeric action and its two arguments, including vertex indices and brush parameters. Only enable it on a trusted peer. The exported Goo report drops the commands on both pages.

Capture the first short stroke before the 32-entry ring wraps. The [native trigger](../petafab-live/README.md#catch-a-slow-transition) can preserve a specific slow event. In `x/eden-foil --mount profiler-view --repl` with the peer grant, enter each line separately. This example assumes event two is a preview.

```foil
(profiler/save eden '/stroke (surface/trace "sculpt/program"))
(profiler/source (profiler/inspect (profiler/load eden '/stroke) 2) "/gov/sculpt/preview").run((\ d=profiler/definition d.line)).fall(0)
(profiler/allocations (profiler/inspect (profiler/load eden '/stroke) 2) "/gov/sculpt/preview").fall(0)
(sculpt_replay/verify (profiler/load eden '/stroke)).fall([999])
(sculpt_replay/compare (profiler/load eden '/stroke) (sculpt/prepare 0)).run((\ c=profiler/comparison c.changed)).fall([999])
```

`verify` compares every recorded name, revision and read list against a fresh Foil run. `compare` runs the local implementation and the supplied candidate from the same starting state and checks their entire replies at each step. The example supplies the current implementation as a control. Both return the sequence numbers of divergent transitions. An empty row means agreement. The example uses 999 to signal rejection.

`sculpt_replay/run` returns an optional trial. Frame index zero is the state after event one. Use `sculpt/inspector` on a frame's `.state` to inspect the historical pose. Replay uses the local 317 × 317 terrain with 64-point pages. It never executes code supplied by the peer or edits the live window. It rejects missing inputs, mismatched action names, filtered gaps and rolled-over prefixes. Matching observations alone cannot certify identical geometry across builds. Keep the original implementation available for full reply comparisons.

## Explore

- Bars show elapsed CPU time scaled to the capture peak. The selected event is dark. Orange marks other events with a budget violation. Select a bar or use Left, Right, Home, End, Page Up and Page Down. **Peak** returns to the slowest event.
- Select a computation or use Up and Down. **Causes** follows a changed input to its producer. A leaf identifies a published input. Escape returns to the computation. Each computation is charged once even if it produces several slots.
- **Budget** shows the active limits and any violations for the selected event. **Source** appears only for linked computations. **Baseline** switches recordings. The two p95 numbers refer to whole calls even when the rule measures a particular producer.
- An exported report is a frozen snapshot. It receives no peer grant, live session, mutation capability or application state. Export again to inspect a later interaction. The numbers exclude GPU execution and presentation.

Run the component, budget and adapter checks together with the current Foil compiler.

```sh
FOIL_MOUNT=profiler-view extras/mounts/goo/host/export-pin --test profiler_tests live_surface_tests profiler_view_tests
```
