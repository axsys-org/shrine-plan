# Eden source mounts

For a complete notes application using the existing workspace host, see
[Making a Grove and Goo mount](extras/tutorials/grove-goo-mount.md).

The [native Shrine application mounts](extras/shuin/README.md) provide chat,
namespace navigation, commentary, a local wallet, agents and a change workbench.
Their server tests and study setup tools live in `extras/shuin`.

`x/eden` boots Shrine's namespace, Pact, helm, filesystem driver and HTTP
transport. It does not install a browser application or build browser assets.
Unregistered HTTP routes return 404.

```sh
x/eden
x/list-mounts
x/eden --mount debugger --mount srs
x/eden --extras-root ../shrine-extras --mount explorer --mount codex
```

## Starting a world

By default `x/eden` starts a temporary world. Pass `--world DIR` to keep
a world and resume it on later launches. `--mount NAME` adds a source
folder to that world. A mount can also be added to an existing world.

The first run builds the pinned Eden tools. Later launches run their Python
interpreter and Wisp directly from the Nix store. The link in `.check/eden-tools`
keeps that environment alive until the flake or lock file changes.

To exercise a restart, stop the first command after editing a note, then run
the second command. The saved world asks for its own mounts.

```sh
x/eden --world .check/notes --mount hello-grove --mount shrine-actions --mount virtual-ledger
x/eden --world .check/notes
```

A saved continuation keeps the boot code that created it. Use a new directory
to pick up kernel changes. For worlds using the older `world.json` protocol,
use the original launcher. Eden leaves those directories untouched.

Fresh boot and resume use the same startup protocol. Eden prepares the
namespace and checkpoints the continuation with `Save`. The world's
`/phase` at `/<node>/io/eden` starts at `saved`. Once the feet and services
start, Eden commits `ready`. If a service throws during startup, Eden
commits `failed` so the launcher can exit even if HTTP is listening.
The launcher reads the phase from one file, `io/eden/status`. The next
launch can resume the checkpoint in any of these phases.
A ready world may still have scans in flight. Each folder reports its own
publication status under `/<node>/io/fs`.

On resume, an explicit `--port` updates the candidate listener in `/<node>/io/http`.
If startup preflight fails, the previous checkpoint keeps its port.
The saved continuation sends one `EDEN-HOST` line over stdout.
Its space-separated fields report the node, the port from `/<node>/io/http`, and
the filesystem records that need host preparation. The launcher checks
explicit node and port options against those fields, then replies on stdin
with one JSON array of `[name, arguments]` pairs for this process.
No host arguments enter the checkpoint. Later writes are saved before
acknowledgement.

A directory from an older launcher (`world.json` or `io/eden/world`) must
be opened with its matching runtime and launcher. Eden refuses to overwrite
an existing snapshot without a recognized status. A failed fresh launch
preserves its unconfirmed snapshot under `unfinished-*/snap`.

For an interactive prompt, choose the evaluator and services you need.

| Command | Session |
| --- | --- |
| `x/eden --repl` | [Bootstrap evaluator](note/repl-v0.md) with arithmetic, lexical bindings and namespace commands |
| `x/eden --foil-repl --mount petafab` | Compiler-backed Foil in the same world as the HTTP services and mounted hands |
| `x/eden-foil --repl --mount geometry` | Local Foil prompt with no HTTP listener. See [geometry examples](extras/mounts/geometry/README.md). |

To operate a running window, use the [live preview's grant](extras/mounts/petafab-live/README.md)
with the local Foil prompt or the [stdio adapter](extras/mounts/mcp/SETUP.md).

The world uses the native runtime selected by `flake.lock`. Native `Save` and
reconnection establish persistence independently of arena-sharing optimizations
or compaction. This stack does not change the runtime's arena format or install
prototype storage-maintenance patches. Checkpoint space reclamation remains a
separate runtime concern; pinning contracts does not solve checkpoint growth.

An existing arena written by the layout-2 sharing prototype still requires a
layout-2-compatible runtime. Removing that patch from this stack does not downgrade
or convert the arena, and an older upstream runtime cannot reopen it. Keep the
compatible runtime for such a world; independent review of storage optimization
does not remove this existing format dependency.

## Tapes and filesystem mounts

A tape is an `axal[myth]` under `/<node>/tap/<name>`. The root holds
`tape/metadata`, with a declaration and an ordered row of `safe` references
to dependency tapes. Files and assets are sibling records immediately
below the root. A single `y` case identifies the root and all those files.
For example, `/h/y/3/3/0x11/tap/srs` names version 3 of the SRS tape.
The compiler reads exactly that case and the specified dependency cases.
Its products live under `/<node>/compiler/tapes/<publisher>/<name>/<case>`
so writing them cannot change the input version.

A filesystem mount at `/<node>/io/fs/<name>` is one way to supply a tape.
It stages a complete scan, resolves the names in `mount.json` to versioned
tape paths and removes the host hook and unresolved dependency names from
the tape declaration. A changed input produces a new tape version. The
previous version and its dependency references remain readable. A failed
publication retains the previous tape and reports diagnostics on the mount.
A missing folder on resume leaves the saved publication available. Services
that need fresh host resources still need their host hook.

A trusted installer can also call `tape/install` with an in-memory tree.
The compiler watches the tape directory and each tape at care `y`.
Locally installed copies can refer to earlier dependency versions.
A network distribution protocol and a lockfile format are outside this PR.

The world reads each named mount's `mount.json` from the mount's folder. It
takes the mounts that those depend on, puts a dependency before its consumer,
and refuses a start whose mounts do not fit together:

- a descriptor names the mount whose folder holds it, at version 1;
- no mount depends on itself through others;
- a module belongs to one mount, and never to the kernel;
- no publication root is inside another;
- a route belongs to one mount;
- a hook is in a module of its mount or of a mount that it depends on.

Then it opens each mount:

| The world | What happens |
| --- | --- |
| does not hold the mount | It is registered, scanned, published and activated. Its routes and services start. |
| holds it with another descriptor | The new descriptor replaces the old one. The mount is published again and its install hook runs. Activation does not run again. |
| holds it unchanged | After services start, Eden compares names and bytes with the last successful scan. A match skips the scan event. Changed files, pending work and errors go through the filesystem foot. |

Routes and services are assembled from the records at every start. So
`x/eden --world W --mount new` adds a mount to a kept world, and an edited
`mount.json` takes effect at the next start. A world keeps every mount it
has: there is no removal.

The runtime reads each folder where it is. `x/eden` gives it a file table:
each directory of `src/` under its own name, the mounts folder at `/mounts`,
and the world's own folder at `/io`. Nothing is copied into
the world, and there is no scan server. A host hook that builds files writes
them into the mount's folder. The runtime has no read-only table entry, so a
world could write into a mounted folder; the kernel writes only under `/io`.

The launch program lives in `src/reaver/eden-launch.rvr`.
The runtime checks descriptors in `src/reaver/eden.rvr`. A failure
appears in the world's `out.log`.

The compiler belongs to the saved world. A saved world resumes its captured
compiler, transport and persistence code. Editing repository sources does not
alter that saved program, and restarting does not load a new core runtime.

| Change | Existing update path | What stays captured |
| --- | --- | --- |
| Mounted Foil modules and Grove definitions | Explicit source scan compiles against selected pinned dependencies and publishes through the native store | Earlier artifacts, typed values and their x/y/z cases |
| Installed hands, forms and operations | An application's native code-refresh operation rebinds its declared behavior records | Existing flow definitions and attempts keep their chosen laws |
| A mount's descriptor, a new mount | The next start takes it | Activation of a mount the world already holds |
| HTTP route handlers and post-start hooks | Each start resolves them from the published mount images | Core HTTP transport, supervisor and compiler closures |
| A source dependency with no local file change | Synchronize the consumer with the updated dependency to create a new pinned tape | Imports remain explicit; no automatic relinking of existing code |
| Core Reaver compiler, publication policy, supervisor or persistence code | Validate in disposable worlds built from the changed sources | Existing saved worlds continue running their captured implementations |

Native publication appends new definitions; it does not rewrite historical laws
or infer type identity from unchanged declarations.

Startup first computes reconnect and draft reconciliation, constructs and
validates routes, and resolves provider and foot entrypoints. These pure
preparations must finish before checkpointing the candidate or spawning the
supervisor. A preparation failure on restart leaves the prior native root
unchanged. The supervisor adopts the graph returned by that checkpoint. Providers then reconnect through ordinary supervisor messages,
followed by filesystem and HTTP foot registration. This is not a transaction
over external I/O: a provider/listener failure after checkpointing retains the
checkpoint and any acknowledged provider writes. Retry reconnects that state;
it must not roll back already acknowledged work. A first boot retains its
initial native continuation before serving, so interrupted initialization is
recoverable through the same saved program.

Native command admission uses one budget of 128 reaction rounds after the
submitted event. Supervisor writes, guarded operations and Grove installation
share this policy. A quiescent candidate can commit; exhaustion, reaction failure
or unsupported outbound effects discard the candidate and its dependency index.
The budget limits reaction rounds, not execution time inside an individual hand.

The default mount sources are this checkout's `extras/` directory.
`--extras-root` selects another source directory, including its Nix configuration.
Dependencies are loaded once, before their consumers. Only selected
mounts and their dependencies prepare host tools or assets. Mash and Node belong
to the debugger's extras environment, not the core Eden shell.

Each flat bag has a version-1 `mount.json`. It maps logical Foil module names to
filenames, declares ordered Grove units and their publication roots, and declares
assets, dependencies and optional activation, HTTP and host entrypoints. See the
[extras guide](extras/README.md) for the schema and application checks.
The world rejects unknown names, cycles, core-module overrides,
overlapping publication ownership and duplicate route claims. HTTP dispatch uses
the longest matching path prefix, with segment boundaries.

## Mount authoring tools

The small commands under `x/` use the same version-1 descriptors as Eden. They
default to this checkout's `extras/`; pass `--extras-root ../shrine-extras` to
work on another checkout.

```sh
x/create-mount clockwork
x/add-file clockwork actors.grove
x/add-file clockwork rules.foil
x/add-file clockwork tests.foil --kind test
x/add-file clockwork style.css --kind asset --url /clockwork/style.css
x/list-mounts
x/show-mount clockwork
x/eden --mount clockwork --wire-port 8679
```

`create-mount` writes a manifest, a Foil module, a small Grove tree, and a README.
Use `--kind foil` to omit Grove, and repeat `--dependency NAME` to select existing
mount dependencies. `add-file` creates missing files or registers existing ones
without overwriting their contents. `.foil` and `.grove` infer their kind; other
files default to unregistered support files. Override Foil names with
`--module apps/clockwork/rules`, or choose a Grove unit with `--root gov/clockwork`.
Files appended to a Grove unit compile in their manifest order. `--from FILE`
(or `--from -` for stdin) supplies initial contents for a new file. Roots are
updated with the registrations and validated before the descriptor is written.
Generated module paths use underscores for hyphens in mount/file names so they
can be written directly in Foil imports (for example, `apps/my_game/main`).

With Eden running, use the same loopback wire endpoint as the editor:

```sh
# Inspect live publication status and source hashes.
x/show-mount clockwork --live

# Reload files already edited on disk.
x/reload-mount clockwork

# Save replacement text through the wire, then reload.
x/save-mount clockwork main.grove --from /tmp/main.grove
cat /tmp/main.grove | x/save-mount clockwork main.grove --from -
```

Wire commands accept `--port` (default `8679`) and `--timeout` in seconds. With no
`--from`, `save-mount` reads the named file from the local extras checkout. A save
atomically replaces an existing flat text file in the server's selected mount;
it never adds a registration or edits `mount.json`. Reload requests Eden's
filesystem rescan, waits for publication, and then refreshes selected dependent
mounts in dependency order. It requires no Explorer or HTTP application.

A failed publication returns an error and diagnostics, keeps the previous live
publication, and leaves the edited source on disk for repair. The response's
`saved` field tells you whether the disk write succeeded. A timeout can leave a
reload in progress; inspect live status before retrying. Reload republishes
definitions and assets; it does not rerun activation or migrate existing
application instances. A changed `mount.json` is taken at the next start; a
reload under a changed descriptor fails and keeps the last publication. A host
`scan` hook (a build step) runs before each reload.

The standalone `x/repl --mount clockwork` server supports status and
`save-mount --no-reload`; live reload requires `x/eden --wire-port`. The wire is a
trusted local development interface, bound to `127.0.0.1`.

For editor clients, requests are newline-terminated JSON, one per TCP connection:

```json
{"op":"mount/status","mount":"clockwork"}
{"op":"mount/save","mount":"clockwork","file":"main.grove","text":"…","expected":"SHA-256 from status.files","reload":true}
{"op":"mount/reload","mount":"clockwork"}
```

Save requires the last observed SHA-256 in `expected`; a mismatch returns
`conflict: true` without writing. `reload` defaults to true. Status returns file
hashes and, on Eden, the current epoch, readiness, publication, and diagnostics.
Replies use `ok`; descriptor changes return `restart_required: true`. Commands
exit nonzero on errors and print wire replies as JSON.

## Terminal mounts

Create a mount with a Foil terminal entrypoint and run it directly:

```sh
x/create-mount clockwork --terminal
x/eden --terminal clockwork --wire-port 8679
```

The generated `cli.foil` is an echo loop using `(Input 4096)` and `Output`.
Replace it with your command parser and application logic. `--terminal NAME`
selects that mount and its dependencies automatically; `--mount` can select
additional mounts. Arguments after `--` are passed as a `row[str]`:

```sh
x/eden --terminal clockwork --wire-port 8679 -- campaign-one
printf 'look\n' | x/eden --terminal clockwork
```

For an existing mount, register a Foil module and add a `terminal` entry to
`mount.json`, using the same entrypoint format as `start`:

```json
"modules": {
  "apps/clockwork/cli": "cli.foil"
},
"terminal": {
  "module": "apps/clockwork/cli",
  "entry": ["terminal", "main"]
}
```

Its function has the signature:

```foil
+ terminal
  + main
    \ server=nat arguments=row[str]
    ^ nat
    ' Read commands, use server to talk to the live helm, then return.
    0
```

Activation and background `start` hooks run first. The terminal function runs
on the main actor with the helm capability in `server`. Use `SendCaps`
and `Recv` for live namespace operations. Keep blocking terminal input out of
background `start` hooks: only the selected `terminal` entrypoint owns stdin.

The runtime inherits stdin and stdout directly, including a real terminal's
line discipline or a pipeline's bytes. Bootstrap expressions are read from a
separate file, so command text cannot become Reaver expressions. `Input` takes
a byte limit and returns a byte bar; reads can be partial, and a value at most
1 indicates EOF. `Output` writes byte bars to stdout, including prompts without
a newline. Compiler diagnostics and `Print` output remain in the runtime log;
launcher messages go to stderr.

Return a number from 0 to 255 as the command's exit status. Returning shuts down
Eden's background actors; an uncaught error reports failure and exits 1.
Ctrl-C stops the launcher. Terminal mode cannot be combined with `--check`.
Saved-world launch (`--world`) currently supports HTTP only. It cannot be
combined with `--terminal`, `--repl`, `--foil-repl` or `--wire-port`.

With `--wire-port`, `save-mount` and `reload-mount` continue to work while the
terminal is waiting in `Input`. Control requests run through a separate actor
connection. Reload updates published source and assets; the already running
terminal function retains its compiled code. Restart to run an edited terminal
loop or change its manifest registration.

The `eden-terminal` suite in `x/check` exercises a real PTY, helm calls,
save/reload while waiting for input, EOF, argument passing, and exit status.

## Declarative Goo workspaces

An ordinary workspace can use the shared Explorer host instead of writing a
Foil endpoint, HTTP dispatcher, installation hook, query parser, and page shell.
Declare `explorer` as a dependency and add `workspaces` to `mount.json`:

```json
{
  "version": 1,
  "name": "reader",
  "dependencies": ["explorer"],
  "modules": {},
  "grove": [{"root": ["gov", "reader"], "files": ["reader.grove"]}],
  "assets": {"/reader/style.css": "style.css"},
  "workspaces": [{
    "name": "main",
    "route": "/reader",
    "entry": ["gov", "reader", "workspace"],
    "receiver": {
      "slot": ["gov", "reader", "source_path"],
      "initial": ["lib"],
      "admission": "namespace"
    },
    "shell": {
      "title": "Namespace reader",
      "brand": "goo / reader",
      "subtitle": "Explore the namespace",
      "stylesheet": "/reader/style.css",
      "breadcrumbs": true,
      "navigation": [["Library", ["lib"]], ["System", ["sys"]]]
    }
  }]
}
```

The Grove source declares `source_path = @slot`, a context role with a required
path-valued field at that slot, and a `workspace = @pane` whose `#on` names that
role. The entry pane has no external selection ports; it can declare selections
and supply ports to its child panes. See
[`documentation.grove`](extras/mounts/goo-documentation/documentation.grove)
for a complete example.

Paths in registrations are arrays of symbolic namespace names. Eden prefixes
them with the current node, except paths starting with `sys`, which are absolute.
An empty `initial` or navigation path denotes the node root. `entry` and the
receiver slot must be within this mount's declared Grove roots. The route is a
canonical non-root HTTP path. Names and entry panes must be unique within the
mount. The loader rejects duplicate route claims across selected mounts.

`receiver.admission` defaults to `namespace`, allowing structural namespace nodes
with children; `record` requires a record at the selected path. This is subject
validation, not an authentication policy. Requests may supply only one canonical
absolute `?path=…`; they cannot choose a different pane or receiver slot. The
initial subject need not exist when definitions are published, allowing an
activation hook to create it; admission runs when it is requested.

`shell` is optional. Its text fields are escaped. It supplies `title`, `brand`,
`subtitle`, `footer`, `breadcrumbs` (default false), `navigation` (default empty),
and a `stylesheet` URL from this mount's assets. Standard Goo scripts and styles
come from Explorer. The header/brand/breadcrumb classes are
`goo-workspace-header`, `goo-workspace-brand`, and `goo-workspace-breadcrumbs`.
No application-specific JavaScript is needed for normal panes, navigation,
selection, or rendering.

Workspace page routes and all assets on a declarative mount are claimed
implicitly. Do not repeat them in `routes`. Additional custom `http` routes must
still be declared in `routes`. Existing manual `activate` and `http` hooks remain
supported, including on mounts that also declare workspaces; shared installation
runs after activation. A workspace's stylesheet comes from the last successful
source publication, through the same asset service as other mount assets.

The importer creates a typed `goo_workspace_mount/bundle` at the mount control
record, under the `source_mount/slot 'workspaces` slot. It contains registrations
and the candidate namespace version at validation. This is inspectable,
versioned namespace data; it is not a new evaluator or a second browser runtime.
Each candidate publication validates the actual compiled entry pane, its lack of
external ports, the path receiver's role match, and its pane description. Failure
rejects the candidate and retains the previous published definitions, registration,
and assets. Installation reuses `goo_workspace/install` and hosted receivers;
HTTP and hydration continue through the existing Goo boundaries.

Mount descriptor changes (including shell and receiver settings) take effect at
the next start. Grove and asset rescans retain the existing atomic
publication behavior. Custom receiver constructors, guards beyond the two
admission policies, host operation mappings, and custom page shells still use
the manual Foil endpoint interface. Documentation's compiler-metadata reader is
an independent capability and is not part of this registration format.

## Source, definition and instance identities

For node `0x11` and mount `srs`:

- `/0x11/io/fs/srs` is the mount control record.
- `/0x11/io/fs/srs/source/<filename>` stages the latest scan.
- `/0x11/tap/srs/<filename>` holds a file in the accepted tape.
- The `apps/srs/main` Foil module retains its compiler identity beneath the
  publisher's `/lib` root.
- `/0x11/gov/srs` is the published Grove template.
- `/0x11/app/srs` is one possible installed instance.

The compiler reads the tape, its pinned imports and core sources. Extras are never overlaid into core's Foil
source directory. The runtime reads each mount's folder at `/mounts/<name>`, and
every scan reads the current checkout. Missing files in old namespace history
are excluded from the compiler snapshot.

## Explicit rescan

Warp the mount control record with its `op/rescan` operation. With explorer
mounted, this is also available through the ordinary operation UI, or:

```sh
curl --data-urlencode 'op=/0x11/io/fs/srs/op/rescan' \
  http://127.0.0.1:8130/op/0x11/io/fs/srs
```

The control record's publisher-owned `fs/source/status` slot reports the scan
epoch, readiness, message and last successful publication. `fs/source/diagnostic`
contains the publication failure, if any. The filesystem `res` report records
known and missing files. Read failures, missing inputs and compilation failures
retain the previous successful definitions. Obsolete scan completions are ignored.
Unchanged captured bytes do not compile or publish again.

Each mount is compiled against one captured namespace state. Its complete candidate
is installed only after all Foil modules, Grove units and required assets validate.
Activation runs on initial selection. Existing instances and feet retain their
captured code and state; rescan does not rerun activation, replace drivers or
migrate instances. New installations can use the newer definitions. Route handlers
remain captured by the running HTTP foot. Declared asset URLs read bytes from
the latest successful mount publication, so rescan followed by browser reload
picks up HTML, CSS and JavaScript changes. Failed publication retains the previous
assets. A restart resolves route handlers and services from the published mount
images, and it takes new mounts and changed descriptors (including asset URL
mappings). Core driver code requires a world built with it; restarting a saved
world does not change that.

Watching, persistence and automatic instance migration are outside this interface.

## Cached overlays

Import `overlay_cache` to materialize an existing `/o` application in an ordinary
namespace record. `overlay_cache/path version transform input` constructs its
source path, with a pinned transform version and live input. Then
`overlay_cache/install target source state` returns `either[iota namespace]`,
priming the result before it returns. Place the target outside the overlay's input
subtree; installation rejects targets covered by the resolved source dependencies.

Consumers watch the cache record with `.x` care and decode its result with
`overlay_cache/value record`, which returns `axal[myth]`. Existing `/o` dependency
rules refresh the materialization on relevant changes, including nested overlays,
input deletion and successful source publication. Poking the cache's
`/sys/from` path slot rebinds and refreshes it. The transform remains
pinned until that source path selects a different version. Callers committing
prepared namespace batches outside dispatch must run `sovereign_reconcile` against
the before/after states; source-mount publication already does this.

Explorer's view catalog is a `felt` overlay over the node's `/gov` subtree,
materialized at `/weft/view_catalog_cache`. Page requests read that record instead
of rescanning published definitions. HTTP and journal writes are outside `/gov`
and do not invalidate the catalog. The cached catalog includes an inverted index
of required slots: an object supplies candidate view ranks through its current
slot keys, then the normal contract check validates those candidates. Views with
no required slots remain candidates for every object; alternatives are deduplicated
and original catalog order is preserved. Changing a published contract rebuilds
the index through the same overlay invalidation, while object edits use their new
slots immediately without retaining per-object cache entries.

## Checks

```sh
python3 x/eden-mounts-test.py
python3 x/test_runner_tests.py
x/check eden-mounts-tests eden-add-mount
x/check foil:tests/source_mount foil:tests/fs_reconcile foil:tests/http_foot foil:tests/inspect_read
x/eden --check
x/eden --extras-root ../shrine-extras --mount debugger --mount srs --mount codex --check
```

Application suites live in extras. Core Grove compiler tests use independent
fixtures in `src/grove/fixtures`; they do not read SRS or debugger sources.

## Live Grove development

Start a small, editable Grove with both the explorer and compiler inspector:

can
```

Open `http://127.0.0.1:8144/grove/dev?selected=/0x11/app/demo/notes/welcome`.
The **Develop this Grove** link in object and view pages opens the same panel for
an existing installation. The Grove selector lists the selected mounts' published
units; source filenames, published version, installed version, and instance
revision stay visible. **Objects**, **Views**, and **Internals** open the existing
slot inspector, Goo preview, and debugger. The published-template link exposes
Grove declarations and their compiled records; follow `note` and its role constraints in the
demo to inspect its role. Goo presentation is provided by `goo-inspector`;
the development mount itself no longer declares views.

Domain development rehearsal:

1. Open `extras/mounts/grove-dev/demo.grove` in your editor. Change the welcome
   content; save.
2. Click **Rebuild · reset to seeds**. The panel requests a fresh scan, waits for
   that scan's publication, and atomically replaces the instance. No Eden restart
   is needed. Runtime edits are reset. If the selected object was removed, the
   panel returns to the instance root.
3. Add a child tree, remove another, and rebuild. Inspect their slots.
4. Introduce a syntax error and rebuild. Diagnostics remain visible and the old
   instance remains installed. Fix the file and rebuild again.
5. Click **Delete instance subtree**, then **Install latest**. Deletion retains
   the published template and panel context, so reinstall works without a restart.

Rebuild is explicit: saving alone does not publish or reset anything. Compilation
failure prevents replacement. If publication succeeds but installation fails, the
old instance is retained and the differing published/installed versions remain
visible. A concurrent instance edit or newer publication rejects a stale request.
The management controls operate on independent Grove installations below `/app`;
they cannot remove publication roots or unrelated occupied roots. Core/Foil driver
changes require a service built with that code; restarting retains the saved service. Browser assets reload through mount rescan;
the Goo inspector provides a **Reload mount assets** button.

For an automated rehearsal against a disposable demo instance:

```sh
python3 extras/mounts/grove-dev/rehearse.py --url http://127.0.0.1:8144
node extras/mounts/explorer/test_grove_dev.mjs
```

The rehearsal temporarily edits the demo source, checks successful and failed
publication, replacement rollback guards, independent instances, deletion,
reinstallation, and debugger pages, then restores the source and live seed data.
On the local native runtime with `grove-dev` and `debugger` selected, the
rehearsal measured 1.9–4.9 seconds from rescan through atomic replacement
(1.1–4.0 seconds for publication); rejecting the syntax error took 1.9 seconds.
These are small-fixture measurements, excluding cold server startup.

The `/grove/dev/status` endpoint is read-only; management requests use POST and
carry the template version, instance subtree revision, and scan epoch observed by
the panel. Epochs and versions are decimal strings in JSON to avoid integer loss.

### Date and duration literals

Grove tree slots accept quoted temporal literals directly:

```grove
"/example" =
  @tree
  stamp: '@2026.9.30..12.0.0
  precise: '@@1969.7.21..2.56.15
  elapsed: '@h1.m30
```

The compiler stores these as `pails/dm`, `pails/ds`, and `pails/dr`, retaining
which timestamp precision or duration unit was supplied. Published `time` and
`duration` codecs accept these wrappers as well as their existing `pails/n`
values. Their numeric read/write APIs still expose the payload without unit
conversion; arithmetic must use the appropriate units.

Goo `show` on a `time` or `duration` field renders UTC timestamps and readable
unit groups. Tagged values also format through `text` and the object inspector.
Timestamp fractions retain their exact binary precision. Existing untagged
numeric `time` values render as `dm` (1,024 ticks/second from Apollo zero), and
numeric durations as milliseconds. Ordinary `number` values remain decimal.
The leading apostrophe and full date/time are required; date-only literals are
not supported.

The development mount includes `dates.grove`; open
`/grove/dev?selected=/0x11/app/demo/dates/example` for the live example.

## Goo inspector

`goo-inspector` is a small server-rendered Goo workspace with a bounded child
list and a synthetic Values pane. The shared browser adapter adopts the initial
HTML and attaches local selection/follow behavior. Its layout lives in
`extras/mounts/goo-inspector/inspector.grove`, using a path-typed receiver field
for the namespace source.

```sh
WISP=/path/to/wisp python3 x/eden --compiler none --mount goo-inspector --mount srs --port 8176
```

Open `/goo-inspector?path=/0x11/app/srs/cards` and select a child. Address changes,
Parent and Browse children links navigate to a new server-rendered workspace.
This version supports existing source records with at most 64 physical children;
matching-view catalogs, evidence, structural roots and pagination are deferred.
Edit the Grove layout or CSS, then use **Reload mount assets**. See
[the mount README](extras/mounts/goo-inspector/README.md) for details.

## Visual Grove playground

`grove-playground` provides a combined declaration/component patch canvas, ordinary
Goo editing forms, generated source export, and an isolated compiled preview at
`/grove-playground`. Semantic edits compile through Eden's namespace draft adapter;
publication into the separate `published` instance is explicit. The mount depends
on `explorer` and `codecs`. See [the playground README](extras/mounts/grove-playground/README.md)
for the matching Mash build, launch command, supported authoring model, and checks.

### Goo moodboard

`python3 x/eden --mount goo-moodboard --port 8135` serves `/goo-moodboard`:
notes, image references, and real live Goo subject presentations on the existing
patch canvas. Positions and card content are typed namespace data, with ordinary
Goo create/edit/delete forms and bound movement receipts. The default seed includes
an editable project brief. See `extras/mounts/goo-moodboard/README.md` for the shared
rendering boundaries, verification commands, and current limits.

### Goo documentation

`--mount goo-documentation` serves `/goo-documentation`: a Grove-authored namespace
outline with Documentation and Values tabs. It reads actual lore, source, and
reflected types through the shared Goo rendering and selection boundaries.
See [usage and integration](extras/mounts/goo-documentation/README.md).
