# Petafab performance monitor

[Foil panel](monitor.foil) · [Sampler](meter.mjs) · [Preview shell](studio.html) · [Integration test](test.mjs)

The companion is a separate Shrine source mount. Its Foil program draws the chart, chooses budget colors and handles controls. The sampler reads a monotonic clock on the application stage and keeps at most 240 numeric records. The preview uses two local browser frames with independent Wisp instances. It measures only the application. No event payloads, text or tokens go into the sampler. There is no telemetry endpoint.

## Run a preview

From the Shrine root with Bash, Node and Nix installed, choose one target.

```sh
extras/mounts/petafab-engine/dev
extras/mounts/petafab-engine/dev editor
extras/mounts/petafab-engine/dev gallery
extras/mounts/petafab-engine/dev type
extras/mounts/petafab-engine/dev handbook
extras/mounts/petafab-engine/dev pelagic 8775
extras/mounts/petafab-engine/dev .check/my-site 8775
```

Open [the preview](http://127.0.0.1:8775/) in a browser. The default target is the [counter](../petafab-starter/README.md). Use Pelagic for continuous sampling. A custom directory must be a trusted, current Petafab static build. Both frames share an origin. The [pairing tool](pair) copies their runtime files into a private preview directory. The original sites stay unchanged. Ctrl+C stops the loopback server and removes its preview. Restart to pick up source changes.

For faster repeated runs, build the monitor and your application once.

```sh
extras/mounts/petafab-perf/build
extras/mounts/petafab-starter/build
PERF_SITE=.check/petafab-perf extras/mounts/petafab-engine/dev .check/petafab-starter
```

Click inside the panel before using its keyboard shortcuts.

| Control | Key | Effect |
| --- | --- | --- |
| Pause / Resume | Space | Freeze collection and keep the current window of samples |
| Reset | R | Clear the window, including startup work |
| Budget | B | Cycle 240, 60 and 120 Hz. This changes the threshold only |
| Previous / Next | Left / Right | Browse current controls, including their role and selection range when supplied |
| Invoke | Enter | Run the displayed control's `activate` action if available |

## Inspect a session

The second section reads the application's verified root, effective entry arity and direct dependency count. The short hash identifies the code. The revision identifies the currently reflected state within this session. A change of focus follows the newly focused control. While browsing, Previous and Next stay on your chosen position until focus changes or the list changes. A paused panel can show a stale action. If the application has moved on, invoking an old ticket leaves it untouched. Resume to inspect again.

Start `extras/mounts/petafab-engine/dev --live editor` to attach [a local Eden REPL](../petafab-live/README.md). The [console guide](../petafab-engine/REFLECTION.md) shows how to read the full Unicode labels and pin graph, replace a selection or submit a new value to a field. The performance sampler keeps numbers only. Separately, the preview shell reads a control snapshot on revision changes and passes short printable labels, roles, ranges and activation availability to the Foil panel. It keeps the tickets for the displayed controls locally. Use trusted applications in the preview.

## Read a sample

The panel refreshes twice per second while submissions arrive. The bars show the most recent 48 submissions in order. The line is one refresh at the chosen budget. A bar reaches the top at twice the budget. Red means CPU work exceeded the budget. The other statistics use up to 240 submissions. Percentiles use the nearest rank.

| Reading | Definition |
| --- | --- |
| CPU work p95 | Per submission, add the stage work since the previous submission to the synchronous renderer duration. Take p95 of those sums. |
| Submissions | Successful calls to the renderer divided by elapsed seconds since the preceding sample. An idle stage retains its last history and returns to zero. |
| Stage p95 | Sum of stage calls in each submission, including layout, WASM execution, decoding and retained updates. Cursor-only events discarded by the idle browser scheduler are excluded. |
| Renderer p95 | Time spent in `renderer.submit`, including synchronous canvas or graphics driver work. |
| Wait to submit p95 | From the start of the first contributing stage call to renderer entry, minus stage work. This includes scheduling and host effects. Shader-only draws without an event record zero. |
| Reused vectors | Submissions with clean vectors divided by the sample count. A shader may still draw. |

The timer starts at the stage boundary. Earlier input dispatch, asynchronous GPU completion, SDL swap, OS composition and scanout fall outside it. A high submission rate alone cannot establish visible FPS. Use the [Wayland trace](../petafab-engine/RESIZE.md) for compositor presentation. Browser timer precision, the preview's narrower viewport and its own work on the main thread can all affect results. Run standalone benchmarks for performance comparisons.

In Goobase the Stage measurement sums Foil updates inside the worker. Renderer measures the synchronous gallery draw. Waiting includes messaging and scheduling after a worker request starts. Browser-only previews and retained filtering can draw without a worker call. They have no corresponding worker wait. Goobase does not report clean vector reuse. Compare observations within the same driver.

## Other hosts

Use [`--perf`](../petafab-engine/sdl/run.mjs) to print a JSON summary about once per second during SDL rendering and on exit. Time values are in microseconds. The SDL event loop can sleep during inactivity. A single capture gives one startup sample.

To sample your own host, import `createMeter` from [meter.mjs](meter.mjs) and pass `meter.observer` to `createStage(program, observer)` or as `observer` to the browser or SDL host. Read `meter.sample()` periodically. It resets the rate interval and retains the rolling window. Use `meter.pause(true)` and `meter.reset()` to control collection. The optional clock argument returns monotonic milliseconds.

The preview sends `sample` events to the monitor pin. The key contains decimal integers separated by `|` in the order `rate, size, work, stage, render, reused, wait, ...history`. The panel returns `paused` and a one-shot `reset` flag. The separate `surface` event contains the display projection. The monitor never receives the application token.

Run `extras/mounts/petafab-engine/check --build unit studio` to check the fake-clock math, eviction, real pins and interactions.
