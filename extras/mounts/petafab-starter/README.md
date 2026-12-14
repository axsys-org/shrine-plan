# A first Petafab application

[Counter source](counter.foil) · [Mount descriptor](mount.json) · [Build script](build) · [Stage contract](../petafab-engine/API.md)

The counter is a complete application in one Foil module. Build and inspect it from the Shrine repository root with Bash, Node and Nix installed.

```sh
extras/mounts/petafab-engine/dev
```

Open [the paired preview](http://127.0.0.1:8775/). Click **Add one** or press Space or Enter in the application. Hold the button, drag outside and release. The count stays put. Resize the application and the count stays visible. Click the performance panel to use its [shortcuts](../petafab-perf/README.md).

## Follow one click

1. [The browser shell](../petafab-engine/browser/boot.mjs) loads the pin. [The stage](../petafab-engine/core.mjs) asks for the manifest. The counter declares the outline file and opts into inline layout.
2. On `init` the engine passes an empty token and the logical window size. [The counter](counter.foil) computes the button position once for both paint and hit testing. The first reply includes the token `0|`, the vector list and a control named `add`.
3. On `down` the counter records the pointer ID after the separator, asks for capture and darkens the button. On `up` it checks both the pointer and the bounds. Cancellation and resizing clear the press. The count changes only on a matching release inside the button, a key or a semantic activation.
4. A move with no state change returns only the event properties. The browser updates the cursor and keeps the canvas. The count label and control description update together when the value changes.

The delimiter works here because counts and device IDs are restricted values. Encode arbitrary text with an unambiguous format before storing it in a token. The session lives in memory and ends when the window closes.

## Run without graphics

```sh
extras/mounts/petafab-starter/build
node extras/mounts/petafab-starter/headless.mjs
```

The [headless example](headless.mjs) opens the pin and submits the retained list to an assertion instead of a graphics driver. It checks pointer ownership, cancellation and semantic activation across resize.

## Use the same pin elsewhere

```sh
engine=extras/mounts/petafab-engine
extras/mounts/petafab-starter/build .check/counter
node extras/mounts/goo/wasm/serve.mjs .check/counter 8776
```

Open [the standalone build](http://127.0.0.1:8776/). The site contains the counter only. For an SDL window, follow the [SDL setup](../petafab-engine/README.md#sdl-desktop-shell) and run the following in a second terminal.

```sh
node extras/mounts/petafab-engine/sdl/run.mjs .check/counter \
  --driver .check/goo-sdl/goo-sdl.node --perf
```

## Start another mount

Copy this directory under `extras/mounts` with an unused name. Change `name`, the module key and its matching `roots` entry in `mount.json`. Keep the `petafab-engine` dependency. Update the mount, module and default output directory in `build`. Rename the Foil namespace and its `counter/program` entry together. Run the new build and pass the output directory to `extras/mounts/petafab-engine/dev`.

For the next step, compare [reflowing a retained article](../petafab-engine/guide.foil) with [animating a shader over retained plates](../pelagic/dive.foil). See the [developer guide](../petafab-engine/DEVELOPING.md) for headless tests and packaging.
