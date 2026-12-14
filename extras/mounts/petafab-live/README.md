# Operate a live Petafab window from Foil

[Foil API](surface.foil) · [Action ticket](ticket.foil) · [Editor](../petafab-editor/README.md) · [Stage reflection](../petafab-engine/REFLECTION.md) · [Headless test](test.mjs)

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
