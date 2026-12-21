# Inspect a running Petafab program

For the native gallery and published workspaces, see [pair a native window with the Eden REPL](../petafab-live/README.md#attach-goobase-or-a-published-workspace).

[Stage API](API.md) · [Preview](../petafab-perf/README.md) · [Goo adapter](../petafab-goo/README.md) · [Editor](../petafab-editor/README.md)

A published pin identifies code. A session identifies one running copy of that code. Two windows can have the same pin hash, different selections and different actions.

## Use the Eden REPL

Run `extras/mounts/petafab-engine/dev --live editor`. Open the printed URL and run the printed `EDEN_PEER_FILE=… x/eden-foil --repl --mount petafab-live` command in another terminal. Select text in Result, then enter the following lines in the Foil prompt.

```foil
(surface/discover eden)
(surface/capture eden "editor/program")
(surface/replace eden "OO")
```

The first line refreshes the registered windows under `/0x11/io/repl/surfaces`. Run `:ls io/repl/surfaces` to browse them. The second line reads the field, anchor, caret and text. It saves the action ticket in Shrine. If you change the selection before the third line, the running stage returns `409`. See [the live mount](../petafab-live/README.md) for discovery, multiple windows and the transport boundary.

## Where the rules live

[The static exporter](../goo/host/export.rvr) and [the Shrine publisher](mount.foil) wrap a nine-argument reducer in the same [Foil entry](reflection.foil). Regular events go straight to the reducer. The `@surface` operation reads control metadata and checks short literals for explicitly typed boolean and natural number inputs. It never receives a session token or private field text and never advances the reducer.

1. The host supplies active bindings after layout, scrolling, clipping and modal filtering. Each policy input contains a binding count, kind, flags and optional operation names. Identical inputs share one result. A tab separates cells and a line feed separates rows. These separators and NUL are reserved in kinds and operation names.
2. Foil resolves operations, allowed input types and public fields. The host copies those fields, adds public labels and bounds and binds the tickets to the window, revision and control ID. A caret change can reuse the same policy. Callers receive detached copies.
3. At invocation the host counts matching targets again. Foil checks the caller session and revision, target availability, operation and payload kind against that current input. Only success reaches dispatch. Normal typing has no dependency on an inspector or Eden connection.

Use `(^ surface/selection)` to inspect the REPL record and `(^ surface/replace)` to inspect the operation signature. The standalone Linux vector runner is offline. The [native Goobase connection](../petafab-live/README.md#attach-goobase-or-a-published-workspace) uses a separate adapter.

## Use the browser inspector directly

From the Shrine root run `extras/mounts/petafab-engine/dev editor` and open [the preview](http://127.0.0.1:8775/). Select text in Result. The live panel shows the field, revision and selection. In the top frame's developer console, read the selection, then replace it.

```js
const app = window.petafab
const s = await app.describe()
console.table(s.controls.map(({id, role, anchor, caret, actions}) =>
    ({id, role, anchor, caret, actions: actions.map(a => a.op).join(', ')})))
const field = s.controls.find(c => c.id === s.focus)
const edit = field.actions.find(a => a.op === 'replace')
await app.invoke(edit.ticket, 'مرحبا')
await app.invoke(edit.ticket, 'replay') // {ok: false, status: 409}
```

Moving the selection between the read and the first write also invalidates the ticket. A conflict requires reading the new state and reconsidering the edit. The editor measures selections in UTF-8 **byte gaps**. It offers `replace` only for the focused field outside composition. To focus an inactive field, invoke its `activate` ticket without a value and read the session again.

The same interface is available on a standalone browser build with `?inspect=1`. Normal pages omit this global. The gallery worker is asynchronous. Using `await` also works with synchronous stage hosts. A successful browser invocation returns `{ok: true}`. A low-level host also receives the reply to apply effects and schedule paint. Success means the reducer ran. Read again to learn what it changed.

| Result | Meaning |
| --- | --- |
| `400` | Wrong input type, extra value for a button or a NUL inside a string |
| `403` | No current action matching the control and operation |
| `409` | Different session or revision, including a resize that replaced geometry |

Each action has an operation, an input kind and a ticket. The REPL passes strings. Use an empty string for `none`, text for `str`, `"true"` or `"false"` for `bool` and unsigned decimal digits for `nat` (up to 16 digits, no leading zeros except `"0"`). Tagged Goobase controls can also expose [visible parts](../petafab-live/README.md#inspect-a-components-parts). Part names describe paint and grant no actions.

The resolver excludes hidden, disabled and duplicate targets from invocation. For read-only fields it withholds input and replacement. Mark secrets `sensitive` and use a public label. The projection omits their value, selection and parts. The panel receives abbreviated labels and ranges, never the session token. A ticket checks freshness. Any trusted same-origin script can request a new one. Enforce authorization, validation and idempotence in the application or Shrine hand. Normal builds expose no HTTP commands. `dev --live` enables the authenticated loopback transport on the preview port.

## Inspect the code behind the controls

```js
const root = await app.inspectPin()
console.log(root.hash, root.kind, root.arity, root.count)
const child = await app.inspectPin([0])
console.assert(root.parts[0] === child.hash)
if (root.count > 32) console.log(await app.inspectPin([], 32))
console.table((await app.describe()).protocol.device)
```

[The session adapter](../goo/wasm/enki-session.c) retains the verified root before descending to the callable entry. `inspectPin(path = [], start = 0)` follows child ordinals starting at the root. Each result gives the content hash, body kind, effective arity, **direct** dependency count and a page of up to 32 child hashes. Pass another ordinal to descend one more level. Paths are limited to 256 edges. Invalid indices, out-of-range pages and inspection after disposal fail. Inspecting the closure executes no PLAN laws. The graph does not reconstruct source names, local variables or the mutable heap.

[Foil reflection](reflection.foil) reads the faces of `(^ goo_engine/event)`, `(^ goo_engine/invocation)` and `(^ goo_paint/bounds)`. Include `goo_engine/protocol` in your manifest to expose those schemas. The compact printer handles `str`, `nat` and `bool` and marks other types `other`. The invocation record describes the logical command. The driver checks the session and revision before encoding its target and payload for Foil. The live operation list comes from the current control projection. Never infer an action from the presence of a dependency pin.

## Discover a publication before boot

Run `x/eden-foil --mount petafab-engine --port 8772` and read [surface.json](http://127.0.0.1:8772/petafab-engine/surface.json). The [Foil publisher](mount.foil) stores the entry, root hash, ordered direct dependency hashes and manifest in the same release as the bundle and initial frame. The document stays unchanged when a user edits a local session. Match `pin` to the bundle's `root` before comparing builds across a republish. The [Eden test](test-eden.mjs) compares this native `PinParts` result with every page returned by the WASM runtime.

## Compare builds offline

The [pin inspector](inspect.mjs) accepts a static site directory, a Goobase directory or a single bundle JSON file. It uses the engine's own interpreter to verify the closure and reads metadata without calling the entry.

```sh
engine=extras/mounts/petafab-engine
node "$engine/inspect.mjs" .check/petafab-editor
node "$engine/inspect.mjs" .check/previous/site.pin.json .check/petafab-docs
```

With two inputs it skips matching subgraphs by hash, walks the first differing ordinal and returns exit status 1 for different roots. A `body` result means the immediate child hashes match. A `shape` result means the kind, arity or direct dependency count changed. The path is a reproducible place to inspect, even if multiple dependencies changed. Reordering can change ordinals across builds.

The standalone exporter uses the local Eden publisher's `lib` root. A compiler fixture namespace changes the hash of reflected constructors even when the rendered output is identical. Check the entire publication in a disposable world with a matching Wisp binary.

```sh
extras/mounts/petafab-engine/build-docs
PETAFAB_REFERENCE_PIN=.check/petafab-docs/site.pin.json x/eden-foil-test
```

## Verify changes

```sh
engine=extras/mounts/petafab-engine
"$engine/check" unit
"$engine/check" --build studio editor live gallery interaction
x/eden-foil-test
```

The tests exercise stale selection rejection, session isolation, failed shaping without partial updates, worker ordering, projected target changes and native/WASM agreement. Use the [toolchain notes](DEVELOPING.md#toolchain) for prerequisites.
