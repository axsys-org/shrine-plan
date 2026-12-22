# Foil source layers

Production modules are listed in [modules.tsv](modules.tsv), in these
dependency layers:

| Order | Source | Responsibility |
| --- | --- | --- |
| Bootstrap | `sys/` | Public system definitions and their stable publication roots. |
| 1 | `types.foil` | Shared private container, store, namespace, and dispatch representations. |
| 2 | `stdlib/json.foil` | JSON values, parser, and encoder. |
| 2 | `stdlib/rex.foil` | Typed Rex construction, parsing, and traversal. |
| 2 | `stdlib/lint.foil` | Style diagnostics and rules; imports Rex. |
| 2 | `stdlib/base.foil` | Container operations, record helpers, vocabulary, reference indexing, pure view/graph policies, standalone utilities, and imports of the three modules above. |
| 2 | [`stdlib/packed.foil`](stdlib/packed.foil) | Typed, fixed-width little-endian pages over PLAN bars. |
| 2 | `runtime_context.foil` | The compiling world's node identity; imported explicitly by node-dependent applications. |
| 3 | `namespace.foil` | Versioned storage, namespace composition, reads, transactions, dispatch, reactions, and publication primitives. |
| 4 | `vanes.foil` | Pact, HTTP, fetch, chore, filesystem sync, and schema behaviors. |
| 5 | `stdlib/runtime.foil`, `stdlib/runtime/` | Runtime import entry point and component modules: Helm/Eden, actors, Grove/Goo, presentation, publication, and mounts. |

For a first reading, pick a question and follow it across the files:

- **What changes when I poke a record?** Start at `writ` and `yell` in
  [sys/shrine.foil](sys/shrine.foil). Follow `sovereign_run_event` to
  `namespace/step` in [namespace.foil](namespace.foil).
  [tests/namespace_dispatch.foil](tests/namespace_dispatch.foil) shows both
  a child write that commits and a forbidden journal write that rejects
  the whole event.
- **What did this path contain at case 2?** Read `care` and `safe` in
  [sys/shrine.foil](sys/shrine.foil), `track` in [types.foil](types.foil),
  then `namespace/page`. Case numbers are local to a path and care;
  the clock maps them to store epochs.
- **Why did a failed edit leave the old assets visible?** Read
  `source_mount/reconcile_one` in [stdlib/runtime/source_mount.foil](stdlib/runtime/source_mount.foil).
  [tests/source_mount.foil](tests/source_mount.foil) follows the same mount
  through a successful publish, a failed one, and a repair.

Imports may point to the same or earlier layers; the complete production
import graph must remain acyclic. `types.foil` imports the required `sys`
modules. Runtime components that parse JSON import `stdlib/json` directly
with a prefix, keeping JSON parsing distinct from semidoc's `parse` declaration.
Section comments identify the remaining groups within each file.

Normal Eden launches compile the node-independent library once under `/sys/lib`,
using the publication owners in `modules.tsv`. Modules that import
`runtime_context` compile under each world's own identity. Shared service
constructors such as `pact/card`, `fetch/cfg`, and `chore/cfg` take that identity
as an explicit argument. `EDEN_LIBRARY=world` selects local library compilation;
`--wire-port` selects it automatically so live core reload can republish the kernel.

## Packed collections

Import `-* '/stdlib/packed` to store a bounded page of homogeneous records.
A `packing/codec[t]` lists consecutive fields in byte order. Its writer
returns a raw little-endian natural or `./none`. Its reader must invert
the writer for every accepted record. Use the same codec for every
operation on a page. The page stores data only, so a byte stream needs
its layout supplied by the caller.

```foil
 + edit
   ! t
   \ fmt=packing/codec[t] items=row[t] index=nat update={\ t ^ t}
   ^ maybe[packed[t]]
   = page (packed/from_row[t] fmt items)
   < old=_ page.get(fmt index)
   page.put(fmt index (update old))
```

A dense page uses one bar with a trailing sentinel. `packed/open[t]`
checks the sentinel and record alignment. The codec owns field semantics.
If a write cannot fit, the whole page retains the exact typed row.
An edit that brings all values back into range repacks it. Random reads
use `loadvar`. A write copies at most one page, and `page.row(fmt)`
materializes all its records. Keep page sizes bounded for frequent edits.
See [byte tests](tests/packed.foil) and [point and triangle layouts](../../extras/mounts/geometry/pages.foil).

## Cost of common operations

The [Foil bindings](../reaver/foil-builtins.rvr) target PLAN primitives.
A shared value can be cheap to retain and still expensive to reconstruct.

| Operation | Work to expect |
| --- | --- |
| Indexed reads | `row/at` and `row/get` bind to `Ix`. Both length methods use `Sz`. The [execution tests](../reaver/foil-exec-tests.rvr) cover the receiver-last calling convention. |
| Row construction | `snoc` grows a flat application. Repeated growth copies prefixes. For a long sequence, collect with constant-time list conses and materialize once with `row`, reversing if needed. |
| Row concatenation | `weld` and `append` use `Weld`. It copies the two rows of references. Repeated prefix concatenation still has quadratic cost. |
| Flattening children | `row/bind` merges up to 32 child rows in a balanced tree. Larger fan-outs collect elements and materialize one result to bound copying. |
| Slices and updates | In-bounds `take` and `drop` use `Slice`. `put_at` uses `Up` for an existing slot. A write at the end appends, and a write beyond the end keeps the existing padding behavior. |
| Record updates | [Generated field setters](../reaver/foil-new-elab.rvr) also use `Up`. Each copies the outer application. Prefer one constructor for many simultaneous changes to a wide record. |
| Map, filter and reverse | The bindings walk the source by index and produce one result stream. Chaining operations can still allocate intermediate rows. Use [`row/sift` or a fold](sys/types.foil) when filtering and projecting together. |
| Text | Cords are little-endian packed bytes. `str/from_atom` and `str/to_atom` preserve the value. `str/len` uses `Bytes`. Slices use `LoadVar`. `str/split_byte` scans for delimiters with `scan8`. The input length excludes trailing NUL bytes. |
| Building text | `str/cat_all` handles short rows directly and balances longer merges. `str/join` shares the separator in a balanced tree and uses `StrTree` to flatten the result. |
| Ordered data | [`mop` and `bee`](sys/types.foil) share unchanged branches. A bee replaces slots along the search path. Converting the whole tree to a row before an edit loses that advantage. |
| Namespace paths | `axal` walks a path by index. `fit` returns the suffix after the deepest stored value. Descending through empty intermediate nodes does not consume that suffix. Avoid copying a path with `drop(1)` on every edge. |
| Equality | `equal` calls PLAN `Equal`, which can recognize shared values before structural comparison. Reconstructing equal data can require traversal. Numeric `eq` has a different contract. |
| Pins | `pin`, `unpin`, hash observation and byte export are separate operations. Byte export can materialize the payload. Keep the original pin when only identity is needed. |

See [compiler execution tests](../reaver/foil-exec-tests.rvr) for edge
cases. When changing these bindings, rebuild the published program before
measuring it. Existing pins continue to execute their captured code.

## Retaining a Grove computation

Import `stdlib/runtime/grove/access` to track a pure computation over an
immutable Grove record. Choose a boundary with a stable owner, such as
one document or one scene instance.

```foil
+ caption
  \ model=myth
  ^ str
  ? model.bool_at('/expanded ./false) model.txt_at('/content)
  model.txt_at('/title)

+ observed_caption
  ^ derived/call[{\ myth ^ str}]
  | derived/observe[str] caption
```

At a direct call to `derived/observe`, the [compiler](../reaver/foil-observe.rvr)
builds the possible input paths in `slots` and a companion function
`active` that returns indices into them. Inspect `dependencies(model)` for
the paths active on one record. Here a collapsed caption subscribes to
`/expanded` and `/title`. The companion rechecks simple guards, includes
both arms of unknown conditions, and uses the empty path to watch the
whole record if a key cannot be resolved.

Use `derived/capture[f]` for a function of type `f` with additional
arguments. The first remaining parameter must be the record. For example,
`(derived/capture[paint] (draw column))` fixes an immutable column at
publication. The owner supplies the remaining layout arguments at paint
time and tracks them independently. A branch on one of those arguments
subscribes to both alternatives. Captures belong to the definition and
must stay fixed for the lifetime of its scope.

The owner binds the paths once with `grove_access/observations` and
retains the result and scope across calls to `derived/refresh_from`.
Calling `run` alone still evaluates the original function. Start a fresh
scope if the definition or its captured inputs change. See the
[standalone test](tests/derived.foil) for subscription changes and the
[Goo implementation](../../extras/mounts/goo/RETENTION.md#observe-a-pure-record-computation)
for a mounted consumer. Explicit typed projections remain available
through `derived/field/via`.

`derived/evaluate` records each port once in first-read order. Changing
that order updates the trace you inspect. Only added or removed ports
change subscriptions. Wide traces compare the changed range by numeric
address, so a sparse port number needs no array of intervening slots.

## Variable-height collections

Use [`extents/pattern`](stdlib/extents.foil) to represent a run of estimated
heights. `update` corrects one row and `join` combines runs in a balanced
tree. To preserve a scroll position, `capture` the anchor before a change,
map its rank through the edit, then `restore` it on the new tree. The
[history test](tests/extents.foil) covers prepends and zero-height rows.

## Runtime components

`stdlib/runtime.foil` imports the complete runtime. Existing bare imports keep
working; components import their dependencies directly and never import this
entry point. All runtime components remain in layer `runtime`, with publication
owner `stdlib/runtime`. Moving a declaration into a component changes its source
location, not its declaration path or type identity.

| Component under `stdlib/runtime/` | Responsibility |
| --- | --- |
| `helm.foil` | Helm transitions and receive loop; data-only feet protocol, registration, and fixed gateways. |
| `eden.foil` | Namespace boot, service startup, and saved-world continuations. |
| `http_foot.foil`, `fs_foot.foil` | HTTP and filesystem actors. HTTP includes response helpers, routing, request correlation, and streams. |
| `compiler.foil`, `slot_documentation.foil` | Compiler publication and generated slot documentation. |
| `source_mount.foil`, `overlay_cache.foil`, `task_helpers.foil` | Source reconciliation, overlay refresh, and shared task/install constructors. |
| `reads/` | Bounded journal, value, physical, inspection, and asset projections; HTTP response encoders. |
| `grove/` | Stored models, syntax, compilation passes, backend, installation, application rendering, and development/workbench/draft integration. |
| `goo/` | View models and vocabulary, composition/interaction execution, values/paths, captured context, and bounded traversal. |
| `presentation/` | Value formatting/previews, fragments, slot filtering, semidoc, and templates. |

Compiler definitions are published with their reflected types and pinned
artifacts. Editor and documentation views inspect those artifacts directly.
Bootstrap builds no separate compiler mirror.

For orchestration, read `eden/boot` and `eden/serve_keeping`, then Helm's
`gateway`, `commit`, `continue`, and `notify_with`. The filesystem foot is the
smallest complete I/O example. `tests/helm.foil` exercises revision guards,
atomic commits, executable-payload rejection, and bindings before acknowledgements.

Requests and replies have matching envelopes: `feet/request(wire, query)`
and `feet/reply(wire, result)`. A wire is a caller-relative `path`, echoed
unchanged even for `peek`; the namespace target is a separate path. Wires
correlate work and convey no authority or actor destination. Binding updates
are unsolicited `feet/fact(revision, binding)` messages. Startup, filesystem
scan, source-control, and reload capabilities remain separate.

`feet/query/snapshot` captures a revision and immutable namespace.
The ordinary query protocol has only `snapshot`, `commit`, and `peek`;
`peek` also supports Hyp's routed guest reads. Journal, value, physical,
inspection, and asset reads project captured snapshots in the requesting
connection. Their existing limits and historical-read rules still apply.
Helm captures the state and remains available while a connection renders it.
`feet/query/commit(expected, commands)` submits explicit `task/vine`,
`task/vines`, or `foot_command/install` commands. A revision contains the local
epoch and system publication pin. Each command and its effects are validated;
a failure discards the whole candidate. Functions, including functions hidden
inside pins or records, are rejected. Atomic pins (native opcode encodings)
are rejected too. Pins may wrap validated data structures. Acknowledgements
contain the exact committed revision and snapshot. Snapshots transfer no actor
handles; existing feet still have full namespace read access.

Simple callers capture, construct commands, and commit. Service drivers inspect
`feet/conflict` when retrying a pure preparation step and perform external I/O
only after the durable acknowledgement. HTTP batches render from that reply,
without a second-read race. The HTTP coordinator routes replies by wire and
keeps `/wait` requests pending until their durable result records are ready.

HTTP uses one `action/commit(expected, commands, finish)` for namespace writes.
Its connection-local `finish` receives the full acknowledgement and returns
the next action. Grouped writes retain one `task/vines` command; a sequence of
commands remains a sequence. `after(action, next)` composes actions using their
unencoded answers, and `broadcast(line, next)` sends a stream notification
before continuing. These continuations stay in the connection actor: the
coordinator receives only the revision guard, commands, or notification text.
A commit continuation can notify streams only after the acknowledgement, which
follows persistence and binding delivery. `http_foot/write` and
`http_foot/install` are convenience constructors for commit-and-redirect plans.

Multi-step application operations run in published `command_hand/grant`
values under the local `/lib`. The trusted publisher retains these grants in
the definition record’s `/sys/command` slot; other values stay in compiler
artifacts. An invocation writes a data-only request record
naming the hand and its input. The installed command behavior emits an effect;
the event loop resolves the published grant, runs its sequential operation,
and stores its result atomically. A non-success status rolls back intermediate
application writes while retaining the failure result. Ordinary protected-tree
checks still apply, including to the result write. Compiler publication hands
retain their separate authority. No foot supplies a callback, and no planner
recovers commands from journal history or replays a speculative namespace.

The HTTP `invoke` action uses this path for Goo writes, Grove development,
Shuin actions, navigation, and menu hooks. Agent services use `feet/invoke`
and read the result from its acknowledged snapshot. Source publication updates
the hand value at its published path, so there is no second callback registry
to refresh. Read projections continue to run locally against snapshots.
Explorer's `explorer_dev.foil` chooses Goo and Grove snapshot reads or hand
invocations and converts interaction replies to protobuf when requested;
the HTTP transport has no Goo or Grove operation dispatch.
`action/snapshot` accepts a callback returning a complete HTTP answer, including
content type and binary bodies. `json_snapshot` and `bat_snapshot` adapt the
existing JSON-text and binary callbacks. Debugger routes capture their own
renderers; HTTP configuration contains only routes, with no shared inspection
renderer actor or renderer-specific reload protocol.

The helm computes and validates, persists through `keep`, sends changed
bindings tagged with the revision, then replies. Each foot has one immutable
gateway with a fixed identity and reply capability. Gateways discard transferred
handles and do not accept reload functions. Terminal code runs in its own actor
with such a gateway. Registration and reload remain private bootstrap operations;
startup hooks are trusted installers, not ordinary foot entrypoints.

Library, form, compiler, filesystem-source, and registered publication inputs
are protected from ordinary foot writes. Bootstrap installs their initial records
directly, then installs a compiler hand at `/<self>/compiler/hands/compiler`.
Its crew watches mount scans and registered draft/workbench inputs. The hand emits
a publication signal; dispatch checks its identity and invokes the compiler
function registered by bootstrap. Ordinary event writes are validated before
this effect runs. Publication changes wake dependent hands before the helm
persists, sends binding updates, and acknowledges the request.

The filesystem foot only reads directories and sends `fs_scan/request`: a mount
key and a scan batch or failure. Its fixed gateway accepts only this protocol;
the helm supplies the destination and ingestion command. The scan contains
no compiler callback or arbitrary write commands. Compilation reads captured
namespace files, compiled artifacts, and bootstrap-captured core inputs and
module ownership metadata. A failed compilation retains the last successful publication
and records diagnostics alongside the newer scan.

Grove's source-independent schemas and compiler bundle metadata live in
`grove/model.foil`; the compiler passes depend on these without importing the
backend. Goo's `published` and `route` types live with its other declarations in
`goo/model.foil`, below `grove/views.foil`. Foot-driven Goo/Grove planning runs
in the caller. Bootstrap and fixtures call `grove_install/change`, `apply`, and
`instantiate` directly and handle their `either` results.

`feet/request` and `feet/reply` are the shared data protocol on both sides of the
gateway: there is no Helm card translation. `feet/message[t]` only composes an
actor mailbox from these replies, initialization, private lifecycle messages,
and the actor's own messages. `helm/startup` handles service registration only.
There is no general admin write or source protocol. The editor's `source_control`
handle requests a rescan or reads its status; it cannot submit bytes or mutations.
Its separate `runtime_reload` handle carries the privileged lifecycle callbacks
needed to replace and resume the runtime. Feet receive neither control handle.
Only the bootstrap launcher holds the raw helm handle.

Helm adapters expose `handle`, `scan`, and `rescan` handlers, alongside read
and revision operations. They contain no compiler wrappers or general write hook.
Source and draft reconciliation belong to the installed compiler hand. Its
registered publication function builds a namespace candidate because publication
needs namespace versions and pinned compiler artifacts. Bootstrap installs the
compiler hand before submitting initial scans; saved-world resume reuses that
hand and sends fresh scans through it.

## Source inventory and ownership

Each tab-separated row in `modules.tsv` records a loader name, dependency
layer, and publication owner. Every production `.foil` file needs a row;
fixtures and mounted applications have their own inventories. The layer gate,
production compile roster, source publisher, and live reload capture use this
inventory. Missing files, unknown owners, ownership chains, duplicate entries,
and ownership across the system/local boundary are rejected.

A loader name chooses a source file. A publication owner chooses the root
passed to the publisher's resolver. JSON, Rex, and lint all retain
`stdlib/base` as their owner. For example, JSON's `json/str` declaration still
publishes beneath `/<node>/lib/stdlib/base/json/str`, even though its source
is now `stdlib/json.foil`. Declaration paths within the file remain unchanged.
Multiple files may share an owner, but cannot claim the same declaration.

Bare imports of `stdlib/base` still expose the extracted declarations through
transitive imports. An explicit `[at=…]` prefix applies only to the directly
imported module, so prefixed JSON callers import `stdlib/json` directly.
This follows the existing import rules; source aliases do not determine brands.

When extracting another section, add its inventory row with the existing
owner, preserve its declaration paths, and update imports. Moving a type to a
new owner changes its public path and requires a migration. Merely moving it
to another source file with the same owner does not.

`types.foil` may include constructors and small representation helpers. Helpers
that need slot vocabulary belong in `stdlib/base.foil`; operations that
interpret or change the store belong in `namespace.foil`. Higher layers retain
their own private data types. HTTP and filesystem actor adapters live with Helm
in the final layer, above the corresponding service behaviors.

Fallible store and dispatch operations use `either[iota T]`: `err` carries the
failure code and `ok` carries the result. Kernel success carries
`[fate=fate ack=maybe[path]]`; a command acknowledges its path, while a
notification has no acknowledgement.

Import module names omit the extension, for example `- namespace` or
`- stdlib/runtime`. Declaration paths such as `namespace/create` and `http/cfg`
do not change. Local publishers split canonical owner names into path segments
using `foil-source:module-segments`; Eden's boot declaration is published beneath
`/<node>/lib/stdlib/runtime/eden/boot`. The publisher chooses the authority and
publication prefix. Historical `[order=…]` annotations are not layer boundaries.

`x/slot_catalog.py` owns `sys/slots.foil` and the explicitly marked generated
sections in `stdlib/base.foil` and `stdlib/runtime/slot_documentation.foil`. It updates only those
sections, preserving all surrounding handwritten code. Edit
`slots/system.slots.json` to change the generated vocabulary and documentation.

`tests/` contains native tests and shared test harnesses classified in
`test-inventory.json`. `test_fixtures/` contains compiler examples and fixtures;
`fixtures/` contains filesystem test data. Production cannot import these
directories. Application tests remain in `extras` and run through
`extras/x/check`.

Run `python3 x/foil_layers.py` to check boundaries, missing imports, and cycles.
`x/check` runs this gate and its regression tests before compiler and runtime
suites. Run `x/check foil-compile-all-tests` to compile all production sources;
native and compiler fixture coverage stays in the other test suites.

The event, schema, and view definitions live together in `sys/shrine.foil`.
Their public brands now use that module, with `crew/pail` replacing `cpail`
and `flaw` replacing `definition_reference`. Consolidation also changes
declaration ownership and source module names. The earlier `sys` consolidation
requires rebuilding system artifacts and their callers together. Subsequent
local file splits preserve declaration ownership through the inventory.

## Crypto primitives

Reaver exposes the runtime operations through `(#module crypto)`; Foil exposes
these builtins without an additional module import:

| Reaver (`crypto:` prefix) | Foil | Arguments → result |
| --- | --- | --- |
| `Blake3` | `blake3` | message bar → 32-byte digest bar |
| `Sha256` | `sha256` | message bar → 32-byte digest bar |
| `Blake3Keyed` | `blake3_keyed` | 32-byte key bar, message bar → 32-byte MAC bar |
| `HmacSha256` | `hmac_sha256` | key bar of any length, message bar → 32-byte MAC bar |
| `Ed25519PublicKey` | `ed25519_public_key` | 32-byte seed bar → 32-byte public-key bar |
| `Ed25519Sign` | `ed25519_sign` | 32-byte seed bar, message bar → 64-byte signature bar |
| `Ed25519Verify` | `ed25519_verify` | public-key bar, message bar, signature bar → `bool` |
| `Ed25519AddScalarPub` | `ed25519_add_scalar_pub` | 32-byte public-key bar, 32-byte scalar bar → 32-byte tweaked public-key bar |
| `Ed25519AddScalarSec` | `ed25519_add_scalar_sec` | 64-byte expanded secret-key bar, 32-byte scalar bar → 64-byte tweaked secret-key bar |
| `BatHash` | `bat_hash` | BAT → SHA-256 digest bar |
| `PinHash` | `pin_hash` | any PLAN value → 32-byte pin hash bar |
| `PinBytes` | `pin_bytes` | any PLAN value → encoded pin bar |

Bars use the existing runtime I/O encoding: payload bytes followed by a `0x01`
sentinel, interpreted as a little-endian natural. Foil types them as `nat`.
The empty byte string is `1`; one zero byte is `256`. A raw text cord is not a
bar. The sentinel preserves trailing zero bytes in messages, keys and results;
a 32-byte output occupies 33 bytes as a PLAN natural. For example, `sha256 1`
hashes the empty message. BAT inputs use the existing opaque `any` representation
and hash their byte contents directly, independent of tree shape.

`PinHash` and `PinBytes` preserve an existing pin; all other PLAN values
(nats, laws and applications) are pinned first. `PinBytes` returns the canonical
bytes used for that pin's identity, including direct subpin hash references,
not a recursive bundle. Thus `Sha256 (PinBytes x) = PinHash x`. Both results are
bars carried as nats. These operations force the value and finalize its pin
closure in the current store without publishing a root or committing a snapshot.

Verification returns false for invalid signatures and malformed runtime inputs,
including invalid bars and wrong key/signature lengths. The other operations
raise native runtime errors on malformed inputs; they do not truncate keys
or convert errors into empty digests. The current runtime does not catch these
input-validation errors with PLAN `Try`. These are direct primitive bindings, not key generation, key
storage, an oath encoding, or an authority policy. `bat:bat-hash` remains
available to existing Reaver callers.

Run `x/check crypto-tests crypto-errors bat-tests` for shared known-answer and boundary tests
through both Reaver wrappers and compiled Foil callers. Restart compiler/Eden
sessions after updating these host bindings; non-`sys` Foil live reload does not
replace the host FFI.

## Live core reload

Start Eden with `x/eden --wire-port 8679` and the desired mounts, then run
`x/reload-core --port 8679` after editing production Foil sources. This rebuilds
the local production graph rooted at `stdlib/runtime`, including its component
modules and JSON, Rex, and lint, followed by all selected mounts in dependency order.
The launcher captures every local inventory source and the manifest before
preparation; the editor also invalidates its cache when the manifest changes.
The existing `/sys` publication and node identity remain selected. The running
launcher must include this inventory-aware loader; Foil reload does not replace
the Reaver host or Python launcher.

Reload retains the defining moments and published records of existing types
whose schemas are unchanged, including opaque type parameters. It matches
types by canonical declaration path across source modules, so extraction and
source-file retirement preserve existing brands and stored typed values.
Functions and values receive new publication cases. Removing a type or changing its schema
requires an explicit migration; reload rejects that candidate. Newly introduced
types are published normally. The host's continuation entrypoints must also
retain compatible parameter and return types.

The helm serializes preparation with namespace requests. Requests queue
while it compiles, validates, and publishes into an isolated candidate. A core
or mount failure discards the candidate, preserving the active code, namespace,
and history. A successful handoff retains actor handles, HTTP sockets, pending
responses, and stream registrations; subsequent requests use the new code.
Fixed data gateways retain their original code and never receive callback handoffs.
Application activation hooks are not rerun, so boot seeds do not overwrite live
application records. Registered feet outside Eden's HTTP and filesystem pair
currently cause reload to reject rather than leave a partly upgraded world.

`python3 x/core-reload-test.py` (with `WISP` set) exercises successful replacement,
retained current and historical records, failed candidates, and a repaired
reload in an isolated checkout and world. It requires loopback listener access.

Add `--split-runtime` to boot with a reconstructed monolithic runtime, store
typed runtime values, then introduce the component files and inventory during
live replacement. Current and historical reads must retain the identities and
contents of Grove templates, Goo routes, and compiler documentation. This can
be combined with `--split-stdlib`.

Add `--split-stdlib` to that regression to boot with a reconstructed monolithic
base, commit JSON and lint values, then introduce the extracted files and new
inventory into the running world. It checks typed reads of both current and
historical values after replacement and after rejected candidates.

## Execution context

Commit and publication APIs take `soul` instead of separate clock and signing
arguments: `soul now block seed poc eny`. It is transient context, not namespace
state or journal data. `seed = 0` selects unsigned execution; a nonzero seed is
a 32-byte Ed25519 seed bar. `soul/empty` and `soul/unsigned now block` construct
unsigned contexts at bootstrap, test, and host entry points, with zero entropy.
Use `context.set_eny(entropy)` to supply event entropy; dispatch and reaction
rounds carry it through to `bowl.eny` without a separate entropy argument.
`bowl.now` likewise receives `soul.now` unchanged for every activation and
reaction round; it is not an activation counter.

`sov/step` assigns `poc = state.top + 1` before traversing a commit. Trial and
final passes therefore agree, and every reaction round derives its own epoch.
`namespace/replay event context state` takes the signing context explicitly,
restores the event's recorded time/block, and derives the destination epoch.
The journal records public timing and changes, never the seed.

The current `yuga/to_aeon` signing exercise still signs only the path digest;
payload/version commitments, predecessor hashes, and tombstone signing remain
unfinished. `view_with context care case path store` and
`sovereign_view_with context care case path namespace` sign computed `/o`,
`/x`, and `/c/x` records using that same experimental commitment. Each record
uses its full virtual address and the computed view's existing version header;
folders and whole y/z responses receive no aggregate signature. Physical reads
retain their stored assertions. Historical aliases retain the resolved target's
address and carry the context through frozen readers.

Event crew hydration uses the event's `soul` automatically. Explicit hydration
can use `sovereign_crew_with context record namespace`. Existing `view`,
`sovereign_view`, and `sovereign_crew_of` calls remain unsigned for computed
results. Reader contexts are transient; computed caches retain plain values.
Computed assertions map the existing tree structure lazily: reading values or
version headers does not demand the oaths. Accessing an oath's signature forces
that signature once on the shared result; canonicalizing the complete result
forces the remaining signatures. There is no separate unsigned internal format
or sealing API. `x/bench-signing --audit-only` checks this demand behavior with
an instrumented crypto wrapper in an isolated source copy.

This does not choose an authority registry or complete the signing protocol.
