# Visual Grove playground

Use the browser to edit a Grove draft, inspect the compiled view and publish a
revision in a disposable Eden world. This mount uses Explorer’s Mash patch
element. For the native Goo gallery, see [Goobase](../goo/README.md#run-goobase-from-foil).

From the Shrine root, run `x/eden --ephemeral --mount grove-playground --port 8114`
and open [Grove Playground](http://127.0.0.1:8114/grove-playground).

## Edit a view

Select a card or its outline entry to edit **Properties**. Use **Add / browse**
to create nodes or edit slot definitions. Connect a relationship port to a
node’s `ref` by dragging, clicking each end or using **Connections**.
Select a relationship to disconnect, reorder children or edit sample values.
Disconnect references before removing a node. Child indices start at zero.

To extend the example, create a `row`, disconnect the view's existing `child`
relationship, connect the view's `child` to the row's `ref`, and connect the row's
`child` to the existing `show`. Add a `text` component, set its value, and connect
it as another row child. Select either relationship and use **Reorder child** to
change its index. Incomplete intermediate drafts can report diagnostics while
the previous working preview remains visible.

| Record/component | Properties and relationships |
| --- | --- |
| `slot` | Name becomes the Grove slot name. |
| `role` | `field` connections declare text fields. |
| `sample` | `on` selects its role; value supplies field defaults. Optional `field` connections have values editable with **Save sample field**. |
| `view` | `on` selects its receiver role; `for` selects a declared presentation slot. The slot property supplies a path when there is no `for` connection. |
| `group`, `row`, `col`, `or` | Ordered `child` connections; optional presentation slot property. |
| `opt` | Ordered `child` connections; value is rank `1` or `2`. |
| `show`, `text`, `path` | Optional receiver `field` binding and presentation slot. `text` can use a literal value; unbound `path` uses the receiver itself. |
| `present` | `view` selects another view for the same receiver role. |

Click **Inspect a presentation** inside the live preview, then click the compiled
view to inspect its real recipe, subject, and resolved layout.

Semantic edits compile the draft in an isolated preview. **Source** shows the
generated Grove. **Publish revision** installs the current compiled revision in
a separate instance. Drafts survive page reloads within the running world.
Restart Eden after changing the mount implementation.

## Move and arrange cards

Drag a card body, use **Move** or use the keyboard move buttons. Escape cancels
an unsent drag. A move saves placement and reroutes edges. Movement, collapse
and visibility changes leave the generated source and preview revision intact.

**Show card kinds** filters roles, samples and views. Hiding a kind preserves
draft data, stable IDs and positions. Hiding **View / pane** hides all Goo
components. Collapsing a single view hides only its subtree. Slots appear in
the library and connections form and take no space on the canvas.

**Arrange** runs [a bounded force layout](layout.js) on visible cards using
`d3-force@3.0.0` from esm.sh. Escape, typing or a newer projection cancels
an unsent arrangement. Reduced motion skips intermediate animation. **Fit**
frames the result, including cards on either side of the origin.

[Placement](model.foil) stores signed coordinates in the range −100000 to
100000 as `bx` and `by` biased by 100000. Actions and returned geometry
use signed coordinates. Subsequent moves must use the last accepted origin.

## Route edges

The [server projection](scene.foil) supplies card rectangles, port anchors
and fallback cubic curves. After a graph or placement change, the
[routing worker](routing-worker.js) loads
[`libavoid-js@0.5.0-beta.5`](https://github.com/Aksem/libavoid-js)
(LGPL-2.1-or-later) from jsDelivr. It proposes orthogonal guides around the
cards. **Route edges** retries. **Cancel routing** or Escape cancels pending
work. A failed download, timeout or impossible route leaves the fallback usable.

[Save routing](routing.foil) checks graph identity, endpoints and obstacles,
fits cubic splines and checks their clearance by subdivision. It updates only
`board.scene`. Reload reuses accepted routes. Limits are 128 cards, 512 wires,
128 points per wire and 8192 points overall. Overlapping cards can block a
route. Arrange can separate them.

## Integration

Explorer's [preview adapter](../explorer/patch-preview.mjs) adds programmatic
movement to the pinned patch element. Arrange captures the same binding as a
pointer drag, paints temporary origins locally and submits one move when it
settles. Cancellation, suspension and a replacement projection release the
capture. Builds with Mash's own preview API use that implementation directly.

Routing shares the draft receiver with the inspector. A route save can
advance the receiver's case even when the Grove source revision is unchanged.
While a write is in flight, the other form buttons pause and inputs remain
editable. After acceptance, the new projection supplies fresh button bindings.
Arrange waits for the patch's `viewSeq` to reach the receipt's `projectionSeq`
before capturing a move. A stale request still fails on the server.

Use `goo_runtime/reject` for validation messages intended for the person
editing the graph. Goo catches these before writing the receiver. Unexpected
handler failures return a generic error. The object and publication checks
still run before either kind of handler outcome.

`/goo/patch-query` supplies advice. The bound action validates each change.
A reconnect query includes the relationship and endpoint being replaced so
the server can check cardinality with that relationship removed. The compiler
bridge serializes installations with edits and retains the last executable
preview if compilation fails.

## Checks

Run from the Shrine root with Wisp available. For the local geometry tests,
set `D3_FORCE_MODULE` to the d3-force ESM module, `LIBAVOID_MODULE` to
`dist/index-node.mjs` and `LIBAVOID_WASM` to `dist/libavoid.wasm` from the
versions above.

```sh
p=extras/mounts/grove-playground
python3 extras/x/check --mount grove-playground
node --test extras/mounts/explorer/tests/*.test.cjs
node --test "$p/test-layout.mjs" "$p/test-routing.mjs"
```

The browser checks edit a live draft. Use a fresh disposable world for each
suite. With Playwright installed in the Mash integration workspace, run one
of the following checks at a time. Set `BROWSERS` to a comma-separated list
to select engines.

```sh
p=extras/mounts/grove-playground
suite=check-drag-browser.mjs
BROWSERS=chromium node "$p/$suite" http://127.0.0.1:8114 ../mash "$(mktemp -d)"
```

| Suite | Coverage |
| --- | --- |
| [Editor](check-browser.mjs) | Draft actions, compilation, preview and publication |
| [Dragging](check-drag-browser.mjs) | Signed movement, cancellation, reload and stale moves |
| [Visibility](check-visibility-browser.mjs) | Kind filters, hidden connections and restored positions |
| [Layout](check-layout-browser.mjs) | Arrange preview, cancellation and save |
| [Routing](check-routing-browser.mjs) | Obstacle routing and curve geometry |
