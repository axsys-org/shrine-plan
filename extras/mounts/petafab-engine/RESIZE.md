# Measuring resize on Wayland

Use a fresh [Eden handbook](README.md#run-the-handbook-in-eden) on port 8772 or set `DOCS_URL` to a current standalone handbook build. The benchmark registers [observer callbacks](API.md#driver-observations) at boot. `prep` spans the stage update. `draw` includes applying the reply, waiting for the renderer and submitting the canvas calls. With `DETAIL=1` the WASM markers isolate the pin call itself. For day-to-day inspection use the lighter [live monitor](../petafab-perf/README.md).

These diagnostics run in a private Sway with a headless 1366 × 920 output at 240 Hz. They measure when Sway reports a buffer as presented. They cannot measure a physical display, scanout, or another compositor.

## Reproduce

Install Sway, wlroots 0.20 headers, Wayland, Pixman, pkg-config, a C compiler, D-Bus, Node, Chromium and Playwright. Build a **private** copy of wlroots 0.20.2 with the [paced headless clock](../goo/scripts/bench-gpui-input/README.md#test-headless-fifo-pacing-on-linux). Its soname must match the installed Sway. Do not replace the system library.

```sh
export WLR_LIBRARY=/path/to/fixed-build/libwlroots-0.20.so
export CHROMIUM=/usr/bin/chromium
# Set PLAYWRIGHT_PACKAGE to the package path for a shared Playwright install.
engine=extras/mounts/petafab-engine
COUNT=2400 "$engine/bench-wayland" .check/resize-viewport
WINDOW_RESIZE=1 COUNT=1200 "$engine/bench-wayland" .check/resize-window
WINDOW_RESIZE=1 COUNT=1200 CONTROL=1 "$engine/bench-wayland" .check/resize-control
WINDOW_RESIZE=1 COUNT=1200 PACED=1 "$engine/bench-wayland" .check/resize-browser-paced
WINDOW_RESIZE=1 HZ=60 COUNT=300 "$engine/bench-wayland" .check/resize-60
```

The wrapper compiles a diagnostic library, starts an unprivileged Sway copy, checks the private display and mode, then launches a windowed Chromium process there. By default it requests ANGLE Vulkan with browser pacing limits disabled, matching the original submission test. Check the renderer in the log. `PACED=1` removes the two pacing overrides. The compositor uses Pixman to read the tagged output directly. This setup can involve browser GPU readback and different presentation feedback from a hardware output. In particular, the headless backend reported a refresh interval of zero in Wayland feedback even at a configured 240 Hz.

* **Viewport** resizes a same-origin iframe inside a fixed fullscreen browser. It issues at most one change per browser animation callback. The measured request rate may be lower than the target.
* **Window** sends timed tile-size changes over Sway IPC, varying the space available to one tiled Chromium window. Each sweep of desktop widths adds a pixel of height to disambiguate repeated widths. The browser receives only the sizes that make it through configuration. This stresses Sway transactions using synthetic requests. Direct scanout is disabled for this mode so the sampled coordinates correspond to the composed output.
* **Control** uses the same window test with a plain white canvas and no engine, fonts, WASM or Foil.

## Reading the traces

Each test frame has a small RGB tag with a checksum on the same canvas as the content. The compositor reads one pixel on its output presentation signal, without a screencopy client. Two Chromium user timing marks align the page clock with the monotonic compositor clock. The report rejects excessive clock drift, negative ordering beyond clock precision and mismatched sizes. Only the first presentation of each ID is counted.

`summary.json` reports requests, submissions and distinct presented sizes separately. Latencies are milliseconds for matching IDs. Replaced frames have no presentation latency. Compare `requestHz` with `presentationHz` and the distribution of presentation gaps. A 240 Hz average alone does not show every refresh was met. `joined.json` keeps every request, including missing frames. `protocol.log` records configure, acknowledgement, surface commit and presentation feedback. `configure.json` pairs configure serials in the window test. The surface commit breakdown covers only `feedbackMatches` because Sway may display saved buffers during a transaction without forwarding presentation feedback for them.

For a separate CPU diagnostic, run the original headless benchmark with `DETAIL=1 GPU=vulkan COUNT=2400`, `DETAIL_DIR` set to an existing empty directory and `TRACE_FILE` set to a file there. In `trace.json`, compare `prepare-ID`, `wasm-ID`, `reply-ID` and `ready-ID` on the same renderer thread. Trace marks include elapsed and thread CPU time where Chromium provides them. Detailed tracing adds overhead, so keep it separate from scored runs.
