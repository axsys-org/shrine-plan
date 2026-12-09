# Codex desk

A flat source bag in `extras/mounts/codex`. This desk includes the
protocol reducer, JSON boundary validation, I/O foot, mount-aware host
helpers, Python app-server bridge, and regression tests.

## Mount and activate

From the core checkout:

```sh
python3 extras/mounts/codex/bridge.py          # prints the bridge's port and token
x/eden --mount codex --arg codex=PORT --arg codex=TOKEN --arg codex=/0x11/io/codex
x/check mount:codex
```

Source records live at `/<node>/io/fs/codex/source`, published definitions
retain their logical module identities, and the driver runs at
`/<node>/io/codex`. `mount.json` declares module mappings, dependencies,
and activation. The bridge is the companion process: it runs the Codex
executable (`--codex` selects it), and the mount's service takes its port, its
token and the driver's path as host arguments. The check uses the fake server.
Rescans publish source changes; replacing the live driver requires a restart.

For manual embedding, use the bridge and driver entrypoints below.

Run `python3 /path/to/shrine/extras/mounts/codex/bridge.py` from the workspace Codex should
operate in. It prints a private loopback port and token, then waits for
the foot. `--codex /path/to/codex` selects the executable. The bridge starts
`codex app-server --listen stdio://` only after the foot authenticates.
Keep it running for the connection; Ctrl-C closes the child process.

Bootstrap calls `codex_driver/install state` before starting the helm. It
installs the control form and the initial `/<node>/io/codex` record, plus the
console face at `/<node>/io/codex/kook/face`. Then the trusted start hook calls:

```foil
| codex_driver/start server [self 'io 'codex] port token
```

This registers `codex_foot/run_with port token`. Credentials stay in the actor's
initial closure. The running foot receives a data-only gateway. Build command
records with `codex/start`, `codex/steer`, and `codex/interrupt`, and submit them
using `feet/query/commit`; use the shared read requests for snapshots. There
are no privileged driver write helpers. Start takes a JSON input array, an
options object, and an optional existing thread ID.

Slot paths are exported by `codex_slots`; do not use bare global keys
such as `/kind` or `/payload`. They are publisher-owned and preserve their
identity when a driver instance is mounted elsewhere. JSON-RPC field
names remain the app-server's ordinary strings.

Approval and question requests appear as `request-effect` records.
Reply explicitly; the bridge never approves requests or interprets RPC.
The installed Codex CLI retains its existing authentication, sandbox and
approval configuration. A normal mount starts the configured Codex server; checks use a fake child.

## Check the port

```sh
WISP=/path/to/wisp extras/x/check --mount codex
python3 extras/mounts/codex/codex_bridge_tests.py
```

The Foil check stages the desk as compiler inputs in an isolated source
copy, compiles the host helper, and runs reducer/foot regressions against
this checkout. The runner prints its temporary results directory. Transport tests
use local sockets and fake child processes; they need no Codex account.

The driver retains its original limits: one connection, no reconnect or
automatic replay, explicit replies to server requests, 4 MiB frames and
a bounded write queue. Pre-existing commands are marked unresolved at
registration rather than replayed. Multiple Codex threads can share the
connection.

### Shrine console

With `x/eden --mount codex`, open `/ns/0x11/io/codex` on Eden’s URL. Its face is a
prompt composer and a live event log. Leave Thread ID empty to start a
new thread; use the thread ID shown in events to continue it. Steer and
interrupt additionally require the active turn ID.

Pending server requests appear as explicit reply forms. Enter the JSON
result required by the displayed method and parameters, or select Error
and enter a JSON-RPC error object. Nothing approves or answers a request
automatically. Drafts survive polling and failed submissions.

The UI hand converts form submissions into ordinary command children,
and replies into writes on pending request records. `codex_ui.foil`
contains the hand and HTTP face; `codex_driver/install` installs them during
bootstrap. The console does not expose bridge credentials.
`x/eden --check --mount codex` uses a fake server to exercise prompting,
streaming, answering a request, and interrupting through HTTP.

Run `node extras/mounts/codex/codex_ui_browser_tests.cjs` to check the
browser submit handler, including form fields that shadow DOM properties.

Solicited requests use `feet/request(wire, query)`; replies echo the same
caller-relative path in `feet/reply(wire, result)`.
