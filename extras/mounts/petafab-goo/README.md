# Goobase on the Petafab stage

[Gallery instructions](../goo/README.md#run-goobase-from-foil) · [Foil entry](catalog.foil) · [Stage contract](../petafab-engine/API.md) · [Live inspection](../petafab-engine/REFLECTION.md)

The source mount depends on Goo and Petafab. It exports `goo_stage/program`, a nine-string closure around the Goo catalog. The same pin drives the native and browser galleries. Run from the Shrine root with [the gallery toolchain](../petafab-engine/DEVELOPING.md#toolchain).

```sh
extras/mounts/petafab-engine/dev gallery
```

Open [the local preview](http://127.0.0.1:8775/). Filter the catalog from the page or from the preview's console.

```js
const app = window.petafab
const action = async (id, op) => (await app.describe()).controls
    .find(c => c.id === id).actions.find(a => a.op === op).ticket
await app.invoke(await action('catalog/search', 'input'), 'checkbox')
await app.invoke(await action('catalog/go/component/checkbox', 'activate'))
console.table((await app.describe()).controls)
```

## Follow a binding

1. [The resident session](../goo/wasm/enki.mjs) loads the verified program. Each gallery instance has its own stage. The manifest declares `profile: "goo"` and inline layout. Initialization selects the catalog, files or layers story.
2. [The prepared scene](../goo/wasm/prepared-scene.mjs) maps visible control IDs to active Foil bindings, applies viewport, modal and scroll rules and translates input. The stage passes the binding in `event.target` and the operation payload in `key`. Foil returns a token and prepared items.
3. The [browser adapter](../goo/wasm/browser-scene.mjs) opens the Enki pin in a module worker when available. The main thread reuses the pin's filter records and compiled viewport rules for search and scrolling. The adapter forwards the last query and subsequent scroll in order before resolving a read, click or command. The read-only `project` operation supports differential tests, record lookup and exports from a captured token.
4. [The native host](../goo/host/gallery.hpp) compares the normalized PLAN row with the previous rooted row. It reuses matching items and [borrows changed records](../goo/host/borrow.hpp) to fill NoGraphicsAPI's item and scroll-pane vectors directly. [The browser client](../goo/webgpu/client.js) renders with WebGL 2 or WebGPU. Both run the same `goo_stage/program` pin. The basic SDL vector renderer cannot draw that vocabulary directly.

Set `retainValue` only on a binding whose entire immediate effect is the new
field or slider value. The visible control owns the current value. Repeated
changes coalesce until the next Foil transition, which incorporates the dirty
values before handling the new action. Reflection sees the visible value and
selection immediately. Leave the flag absent when an edit can change another
node, validate input, move layout or produce an effect. Such edits go straight
through the reducer. See [fields](../goo/base_fields.foil) and
[controls](../goo/base_controls.foil) for examples.

## Browser execution

The canvas shows the active Enki host in `data-execution` (`worker` or `main`). This choice is independent of the renderer. If workers are unavailable, a module is blocked or initialization takes over ten seconds, the same verified bundle opens on the main thread. Both modes share one boot routine and fetch the pin and interpreter once. Heavy updates can compete with painting in main-thread mode.

The canvas also exposes `data-renderer`. In automatic mode WebGPU startup failure or device loss switches to WebGL 2. The new painter keeps the same Enki session, current page and drafts. Force a specific renderer with `?renderer=webgl2` or `?renderer=webgpu` when diagnosing a driver. The gallery requires at least one working GPU interface. The [vector host](../petafab-engine/DEVICES.md) has separate software paths.

Once the app opens, a worker failure stops the session. Reload to start a fresh one. This keeps drafts and actions from being silently replayed against another session.

The asset name `wasm/checkbox.pin.json` is retained for existing launchers. Rebuild when the entry or runtime changes. Running a single site's build once lets both hosts share it.

```sh
site=.check/goobase
extras/mounts/goo/wasm/build-gallery "$site"
GOO_WASM_SITE="$site" extras/mounts/petafab-engine/check gallery interaction
node extras/mounts/goo/wasm/catalog-inventory.mjs "$site" --require-complete
```

[The headless test](test.mjs) reads the pin graph and schemas, filters the real catalog, rejects stale and missing targets and invokes a checkbox. [The browser test](test-browser.mjs) interleaves typed input with reflected commands in worker and main-thread modes. It covers both a blocked worker script and a missing Worker API.
