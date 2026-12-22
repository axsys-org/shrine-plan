# Setup: a world, an agent, a browser

Six steps from a clone to an agent working in a world you can watch. Nothing
here needs more than Nix, Python 3 and the AI tool you already use.

For a local client that evaluates Foil directly, see [Use the live Foil REPL as an MCP server](#use-the-live-foil-repl-as-an-mcp-server).

## 1. Boot a world

From the checkout, with Nix on the PATH:

```bash
python3 x/eden --mount mcp --mount probe --mount explorer --extras-root $PWD/extras --port 8300
```

`x/eden` enters its own Nix shell and brings the runtime; you do not set
`WISP` or anything else. The first boot with `explorer` builds the browser
bundles and takes a few minutes; later boots take about a minute. Without the
live page, `--mount mcp --mount probe` boots in under a minute and needs no
Node. The world is up when it prints its URL:

```
Eden: http://127.0.0.1:8300; mounts: mcp, probe, explorer
```

Run one world at a time on a machine. A world is a process that holds its
namespace in memory: a loaded one takes a gigabyte or more, and two at once
have crashed a laptop.

## 2. Connect your tool

The MCP endpoint is `http://127.0.0.1:8300/mcp`, local only, no credential.
Four tools: `mcp/read`, `mcp/write`, `mcp/history`, `mcp/apply`.

Claude Code, from the checkout:

```bash
claude mcp add --transport http shrine http://127.0.0.1:8300/mcp
```

Claude Desktop (the Code tab): Settings, MCP servers, add an HTTP server named
`shrine` at that URL. Any other client that speaks JSON-RPC over HTTP takes
the same URL; a `tools/list` call shows the four tools and their descriptions.

## 3. Give the agent the skill

The skill is three pages under `extras/mounts/mcp/skills/shrine-mcp`:
`SKILL.md` (the one form of each thing you use most), `knobs.md` (every knob)
and `qa.md` (QA mode).

Claude Code: link it into the project's skills folder and it loads on demand:

```bash
mkdir -p .claude/skills && ln -s "$PWD/extras/mounts/mcp/skills/shrine-mcp" .claude/skills/shrine-mcp
```

Any other tool: paste `SKILL.md` into the system prompt, and `knobs.md` when
the agent asks for a knob it does not have. The pages are plain Markdown and
stand on their own.

## 4. The live page

`http://127.0.0.1:8300/live?views=/0x11/user/<folder>` shows a folder's cells
with their current answers and every write as it lands, over the world's
stream. The agent opens it in your browser when it starts and again when the
folder it works in changes, closing the old tab; if its tool has no browser,
it gives you the link on its own line. A green chip in the page header
appears when an agent keeps a QA tree; a click opens that view, back returns.

## 5. The ask hand, when a cell needs a model

Formulas run in the world. An `ask` cell is answered by a hand, a process you
start beside the world:

```bash
OPENAI_API_KEY=... python3 extras/mounts/mcp/hands/ask.py http://127.0.0.1:8300 --model <name> --endpoint <chat completions url>
```

`--fake` answers deterministically without a model, for a try. The hand
follows the stream, answers every ask that is pending (including those
written before it started) and writes each answer as `<cell>/result`. Its
model and endpoint can also live in the world at `/0x11/agent/hands/ask`.

## 6. Sessions, more than one agent, and what survives

Every write carries `who`; give each agent its own name and history can be
filtered by it. An agent keeps its plan, scratch and `seen` epoch under
`/0x11/agent/<name>` and wakes with `history after <seen> with x`. Several
agents in one world are fine: a write is one event, admitted whole or refused
whole, and a cell is computed on read.

A world lives as long as its process. A new boot is a new world: the standard
cells and the mounts' seeds are there, your records are not. Until a world is
proven to keep its records across a reboot, keep what you would not want to
retype as a batch you can write again (one `records` list is one event), and
mirror anything you must not lose, such as a QA tree's bugs and score, to a
file at the end of a stretch. `tests/perf.py` and `tests/product.py` show
the seeding shape.

## Check it

With no world up, the compile checks and the Foil suites:

```bash
bash x/foil-check --node 0x11 lain_peek weft_std http_foot
python3 extras/x/check --mount mcp --contracts-only
bash x/check foil:tests/cells
```

Then one fresh world and the tests against it, in order: `safety`, `stream`,
`ask`, `library`, `product`, `signature` (the oracle, one seed), each as

```bash
python3 -I -c "import runpy; runpy.run_path('extras/mounts/mcp/tests/product.py')['check']('http://127.0.0.1:8300', '0x11', 120)"
```

The walkthrough in `DEMO.md` is the ten-minute version of using it.

## Use the live Foil REPL as an MCP server

The HTTP `/mcp` endpoint above serves the record tools of the `mcp` mount.
The optional stdio server starts its own world and works without that mount.

Point a local MCP client's stdio command at `x/eden-mcp`. The same five tools
work across mounts. A Goo app declares a control once, in its view. An agent
can discover the control on a matching record and invoke it through Goo's own
hand. Foil expressions also have access to the world's published hands and
constructors. A GUI is optional.

For example, configure a server named `eden` with this command and arguments,
substituting the absolute path of this checkout:

```json
{
  "command": "/path/to/shrine-plan/x/eden-mcp",
  "args": ["--mount", "flows"]
}
```

The server uses this checkout and its `extras` directory by default. Set
`EDEN_ROOT` or pass `--eden-root DIR` to choose another checkout. Repeat
`--mount` to compose mounts and use `--extras-root DIR` for another catalog.
Set `WISP` or pass `--wisp /absolute/path/to/wisp` for an explicit runtime.

Tool listing is immediate. The first operation starts one temporary world
through `x/eden --foil-repl` with the shared `shrine-actions` mount. All
five tools below share that world until the client exits.

For an **existing Petafab window**, use the private file printed by
[the live preview](../petafab-live/README.md).

```sh
x/eden-mcp --mount petafab-live --peer-file "/absolute/path/to/peer"
```

This starts the same local `x/eden-foil --repl` used by a terminal. The
three namespace and evaluation tools are available. Evaluate
`(surface/discover eden)` through `eden_eval` to find the window. Each
prompt owns its own capture tickets. The window retains its state when
the client exits. Keep the grant private and use the current checkout's
mounts in this mode.

| MCP tool | Arguments | What you get |
| --- | --- | --- |
| `eden_list` | `path`, optional zero-based `page` | Children of an absolute namespace path. Start at `/`, then explore the local authority's `lib`. |
| `eden_inspect` | `path`, optional `page` | The REPL's record metadata, available operations and slot previews. |
| `eden_eval` | `expression` | The printed result of one Foil expression in the live world's scope. `eden..read` reads records. `eden..send` can invoke a published hand and change the world. |
| `goo_actions` | `path` | Published controls for a record, including each label, view, control address, input fields and an opaque handle. A published action contract is included when available. |
| `goo_act` | `handle`, optional `inputs` | Goo's admission status and receipt for invoking the observed control with the supplied field values. |

### Use a declared control without opening a window

For example, Hello Grove's note editor declares “Save and read” inside a group
with two input bindings. On a world with that application installed, call
`goo_actions` with this argument:

```json
{"path":"/0x11/app/hello_grove/notes/first"}
```

Find the entry labeled `Save and read` and pass its returned handle to
`goo_act`. Copy field names from the entry's `inputs`. Both inputs in this
view accept plain text.

```json
{
  "handle": "<handle returned for Save and read>",
  "inputs": {"input:/sys/lede": "First note", "input:/sys/content": "Saved through Goo"}
}
```

Discovery captures the displayed object's version, its writable source, and the
view publication against which the control was observed. Goo checks those
again when it admits the action. Repeating the same handle and inputs on the
same connection returns the original receipt. If another writer changes the
record first, the tool returns Goo's `409` and reason. Read the record again,
rediscover the control and decide whether the edit still makes sense. Handles
belong to their MCP connection and age out as newer observations accumulate.

Discovery covers domain controls in matching published views and panes that
can operate on the record alone. A pane's live selection, focus or draft has
to be published by the session owner before an agent can address it. For
example, the note's save operation can run with the window closed. Selecting
a row in an open pane refers to a particular session.

To use the full Hello Grove mount in an MCP client, use this stdio command
from the checkout:

```sh
x/eden-mcp --mount hello-grove --extras-root extras
```

Run `python3 extras/mounts/mcp/tests/goo_actions_live.py --extras-root extras`
for the full mount's end-to-end check. With no arguments the test loads the
same note and view declarations in a smaller world without the browser assets.
Both runs check receipt replay and rejection of an older observation.

### Call a published hand from Foil

For the `flows` mount, inspect
`/0x11/lib/clarification_flow/clarification/hand`. This example opens a question
then asks the hand to answer it using the greeting from the same world. Send each
line as a separate `eden_eval` call in a fresh demo world:

```foil
(eden..send '/0x11/lib/clarification_flow/clarification/hand (clarification/open 1 ./none '/0x11/hello "Choose a greeting")).status
(eden..send '/0x11/lib/clarification_flow/clarification/hand (clarification/answer 1 1 (eden..read('/0x11/hello)).txt_at('/message))).status
```

Eden checks the input and version guards on invocation. A returned `409` is a
domain result. Evaluation errors are marked as MCP tool errors. The adapter
does not retry a failed or interrupted expression, since it may have had effects.
