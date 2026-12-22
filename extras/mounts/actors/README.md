# Headless Foil actors

Run `extras/mounts/actors/repl` from the Shrine checkout. It starts a local Eden console and one service at `/0x11/io/actors`. It opens no listening port or graphical window. EOF ends the session and releases its store.

The launcher builds Wisp from [Shrine's pinned Enki revision](../../../nix/enki.nix). For development, set `ENKI_ROOT` to an absolute checkout path or `WISP` to a matching executable. The first boot also compiles Eden and caches its compiler image.

With a matching Wisp, the equivalent command is

```sh
ENKI_WORKERS=4 WISP=/path/to/wisp x/eden-foil --mount actors --repl --services
```

## Explore the running application

Enter one expression per line. Each command runs against the same actors.

```foil
(actors/discover eden)
(actors/ids eden).len
(actors/read eden 42)
(actors/edit eden (actors/read eden 42) 700)
(actors/inspect eden 42)
```

`read` returns the local key, kind, generation, revision, value, interruption count and status. The actor checks generation and revision before applying an edit. Try this in the same session after the edit above. Both stale writes return 409. The remounted instance starts at revision zero with a different generation.

```foil
(actors/edit eden (actors/view 42 "geometry" 1 0 0 0 200) 999)
(actors/dispose eden 42)
(actors/ids eden).len
(actors/mount eden 42)
(actors/edit eden (actors/view 42 "geometry" 1 0 0 0 200) 999)
(actors/read eden 42)
```

| Keys | Work performed on an edit or step |
| --- | --- |
| 0–99 | Change one height in an 8 × 8 tile |
| 100–199 | Integrate integer velocity and position |
| 200–299 | Hash a generated asset name with BLAKE3 |
| 300–399 | Wait two milliseconds for value zero. For a nonzero port, fetch a bounded response from `127.0.0.1` and retain its HTTP status |
| 400–499 | Append a document edit, keeping the last 16 |

The applications are small example workloads. Treat this as a trusted local console. Use only a port you control. A failed transfer is recorded as a completed attempt with a failure status.

## Cancellation and batches

```foil
(actors/arm eden 42 30000)
(actors/cancel eden 42)
(actors/begin eden 512 0)
(actors/progress_of eden)
(actors/inspect eden 42)
(actors/stop eden)
(actors/run eden 2 0)
```

`arm` acknowledges before parking. Any new mail interrupts the timer, including a read, and remains queued for ordinary processing. An idle actor simply returns its current state on cancel. In-flight HTTP uses a deadline. Mail does not abort the transfer.

`begin` starts a private coordinator and returns immediately. `stop` drains a complete wave before returning the report. If the batch already finished it returns the last report. `progress_of` exposes the running flag and last completed report. `run` waits for a complete batch. The arguments are rounds (0–512) and a loopback port (0 for timers). The first two waves arm and interrupt every live member. Each following wave steps every member once. The coordinator checks reply identities, generations, duplicates and status. The timer includes dispatch and draining, excluding startup and console formatting.

Only one batch may own the membership list at a time. During a batch, reads, edits and inspection still go directly to the target via a forwarded reply capability. A racing edit can return 409. Stop the batch before disposal or remount. Disposal sends the final request, releases the directory's handle and lets the member answer and return normally.

## Where to extend it

- [Actor helpers](../../../src/foil/stdlib/actor.foil) mount members and pass reply capabilities separately from immutable messages. [Checkpoint](../../../src/foil/stdlib/checkpoint.foil) materializes changed state in the shared store without using a mailbox. Continue from the returned value. These versions live for the session.
- [The mount](actors.foil) owns policy and its directory. Eden boots mount services for a local prompt only when explicitly requested. The REPL session's `call` goes through Helm's service route. Routine clients receive data, never a raw worker handle.
- `inspect` reads the actor's own turn. The runtime ID is distinct from the directory key. Slices, queued mail and used working heap are per actor. Collections and last measured live store bytes are shared. Zero live bytes before the first collection means there is no sample yet. Workers is the configured shared width. Threads counts Enki pool threads, including spare workers retained for blocking effects such as console I/O.
- Enki's native `Await` parks an actor on a timer or borrowed descriptor. `actor/readable` returns 0 on timeout, 1 on readiness, 2 on mail and 3 when unavailable. The idle poll is bounded to four milliseconds. Live HTTP uses Enki's curl pump. Existing synchronous calls can still require spare workers.
- Native embedders can watch a passive adopted endpoint with `er_mailbox_watch`. Poll the borrowed descriptor, then drain with `er_mailbox_take`. A taken value stays rooted until release, the next successful take or unwatch. One consumer owns this endpoint. Only data crosses that API. The Eden application itself uses ordinary actor mail.

## Verify

```sh
extras/mounts/actors/check
extras/mounts/actors/check --network
```

`ACTORS_CHECK_TIMEOUT` bounds the whole check, including cold compiler
publication. It defaults to 900 seconds. Use `ACTORS_CHECK_TIMEOUT=300`
for a warm compiler image.

The first command drives the public console through three 512-round batches, requires a collection, checks stale edits and remounts, and interrupts a background batch. The second uses Enki's loopback-only test fixture for 1,000 GET requests. Neither command needs Petafab. Enki's actor unit suite separately forces collection with 500 pipe waits, drains a passive host mailbox, and verifies readiness and cancellation with four workers and zero spares.

## Shared native runtime

[The Foil directory](../../../src/foil/stdlib/runtime/shared.foil) is a
second host for live services. One application owns one immutable store,
one scheduler, one resident executor and one watched mailbox. A binding
owns an actor with a private working heap. Each viewport owns its camera
and selection. A mounted model can have zero or more views.

Ports receive monotonically increasing slots starting at 1. The first message includes the name.
Subsequent native inputs use the slot. Slot 0 serves an optional trusted
local [Eden evaluator](../../../src/reaver/compiler-services.rvr). The
Foil session routes calls to `/0x11/io/live` and has no Shrine namespace
read or write service. Only enable this prompt for trusted local input.
The development package embeds the Foil compiler context and may spend
seconds loading it and compiling the first expressions. The ordinary
package omits that context. Neither requires a listening socket.

Each model implements its own actions in Foil. For [Terrain Studio](../geometry/viewport.foil),
`shared/read` returns the binding, slot, revision, projected fields and
status. `shared/edit` uses the same transition as native input. The actor
checks slot and revision, rejects writes during a live stroke, and
publishes accepted changes to Goo before replying to Eden. The revision
tracks accepted actor commands. The renderer has its own geometry revision
that advances only on an actual vertex patch. Snapshots belong to one
application lifetime. Slots are never recycled during that lifetime.

```foil
(shared/discover eden)
(shared/read eden "terrain")
(shared/inspect eden "terrain")
(shared/edit eden (shared/read eden "terrain") "height" 380)
(shared/edit eden (shared/read eden "terrain") "undo" 0)
```

The other supported edits are `radius` and `material`. A stale snapshot
or a conflicting gesture gives 409, an unsupported command gives 400 and
an invalid model value gives 422. Unknown names fail the expression.
Refresh the snapshot before retrying a conflict.

Use `(shared/jobs eden)` in the native gallery prompt to sample work
without sending a message to a busy actor. Each row gives the address,
running count, queued count and completed count. For a subscribed actor
these count an outstanding request, unread publications and replies.
[Foil](../../../src/foil/stdlib/runtime/shared.foil) mounts a serial actor at
`/io/foot/<service>/<slot>` on first use. Read a discovered address with
`(shared/read eden address)`. The projection reports `idle`, `running` or
`pending` (one follow-up requested). The revision counts returned calls,
including failures. Only the owning port can request work or acknowledge it.
Foil sends one serial through the mailbox and waits for its acknowledgement
before granting the next. The native reader hands off blocking calls to
Enki's reusable spare workers. Closing discards pending demand and waits for
any borrowed callback to return. Counters disappear with the port.

A workspace opens a private `/io/workspace/<id>` port on its first
network request. Discovery exposes the name. A read returns the last
status after the pending transfer completes. The URL, credentials and
response body stay private. Remote edits return 403. Closing the pane
revokes its fetches through the parent’s `RevokeFetch` operation. The
Enki runtime moves the transfer directly
to the completion queue and wakes the HTTP pump. Only the pump removes the
curl handle, even when a response arrives during cancellation. See the
[Goo surface inspector](../goo/COMPONENTS.md#request-a-platform-capability)
for a window's physical inputs and effective Grove overlay.

[The native host](runtime.h) transfers immutable messages from the watched
mailbox to GC roots before taking the next reply. A port keeps its last
reply and pending publications in delivery order. The GUI drains pending
publications on readiness, including those for currently hidden models.
Shutdown detaches callbacks before releasing the scheduler and store.
The application never enters an actor's working heap to take its result.

Run the [native gallery or its headless checks](../goo/README.md#terrain-studio).
The existing `actors/repl` command starts a separate service for the
500-actor tests. Processes have distinct stores.

## Schedule a simulation independently of its views

[`ticker`](../../../src/foil/stdlib/runtime/ticker.foil) is a Foil producer
on the [same directory](../../../src/foil/stdlib/runtime/shared.foil) used
by Terrain Studio. Publish `ticker/prepare` with `--actor` once for the
application. Mount one [delivery port](../goo/host/ticks.hpp) per named
clock. The application owns the port for its lifetime. A view can come
and go without owning a port, scheduler or clock. Names are unique within
that runtime. A second owner is rejected before spawning an actor.

Open a clock with an integer rate from 1 to 1000 Hz. It starts paused.
On resume the first tick is immediate. The actor carries the fractional
nanoseconds between periods and rebases its deadline after a long stall.
Only one `{generation, serial}` can be outstanding. The consumer submits
that update once, even with zero views, then acknowledges the same pair.
`completed` counts accepted submissions. GPU completion and display
presentation have their own timelines.

In the [live simulation's local Eden prompt](../geometry/README.md#run-the-headless-simulation),
try the following expressions in order.

```foil
(shared/discover eden)
(shared/inspect eden "simulation").workers
(shared/edit eden (shared/read eden "simulation") "pause" 0)
(ticker/read eden "simulation")
(shared/edit eden (shared/read eden "simulation") "replace" 0)
(shared/edit eden (shared/read eden "simulation") "resume" 0)
```

Pause stops new offers. If `pending` is still set, let the consumer
acknowledge the last tick before replacing the generation. Replacement
requires a paused, drained clock and resets the serial to zero. The
control revision advances on successful controls only. It survives
replacement, so a stale read cannot control a new generation. Conflicts
return 409. The prompt cannot issue `open` or `ack` (403).

Enki's native live `Until` takes an absolute monotonic deadline in
nanoseconds. It returns the wake time or zero if there is mail, leaving
the message for `Recv`. Linux uses `ppoll`. Other native builds round the
wait up to milliseconds. Use deterministic inputs for replay and WASM,
where this live clock is unavailable.

## Send structured edits from Eden

Use `shared/edit` for a numeric argument. For structured data, wrap a
named Foil record in a `pail` and call `shared/submit eden prior action item`.
Both operations carry the binding slot and revision from `prior`.
A hosted actor with a reply capability receives a `shared/message`.
Read its `request` for the usual fields and match its optional `body`
against the expected record before adopting any changes. See
[`live/network`](../render/live.foil) for an example. Native events
continue to use the service's own input type.

## Inspect memory from Foil

The headless mount and an application's attached Eden prompt use the
same [memory report](../../../src/foil/stdlib/runtime/memory.foil).
In `extras/mounts/actors/repl`, try

```foil
(actors/capture eden).actors.len
(actors/capture eden).observer
(memory/profile (actors/capture eden))
```

The headless directory enumerates active IDs, including noncontiguous
IDs after disposal. For a new service, pass its keys, naming function,
inspection function and resource rows to `memory/survey`. Applications
using `shared/serve` already have a directory. In an attached prompt use

```foil
(memory/capture eden).actors
(memory/capture eden).gc
(memory/profile (memory/capture eden))
```

Capture once and pass that report to the pure queries. Use
`(memory/diff before after)` for chronologically ordered observations
of the same running store. Each capture asks each published actor for
its own counters. A busy actor can delay its reply. The samples are
staggered and do not request a global stop. The observer is listed
separately, so the heap subtotal includes only the named actors.
Reports are fully evaluated data. Saving one keeps the report itself
alive, without retaining actor capabilities or inspected geometry.

| Field | What it measures |
| --- | --- |
| `heaps` | Used space in the sampled actor working heaps, including scratch |
| `store` | Currently allocated GC2 slot bytes, counted once per store |
| `store_live_bytes` on the report | Live bytes from the last collection |
| `external` | Native bytes charged to Enki resource handles, including queued finalizers |
| `resources` | Bytes reported by native owners, counted once per allocation group |
| `reclaimable` | Evictable resource bytes with no outstanding use |

The fields answer different questions. Do not add them to estimate RSS.
For example a handle can account for an allocation also described by a
native owner. Zero native rows means no resources were reported.
The actor list and `memory/owners` describe registered owners. For the
actual store graph, take a separate retention trace.

### Trace retention and trim scratch

In the headless actors console, run

```foil
(actors/trace eden 42 43)
(actors/trim eden 42 1048576)
```

For a named directory, use `(memory/explain eden "terrain")` or
`(memory/compare eden "terrain" "independent")`. Each request asks the
native concurrent collector for **one full collection**. A separate
actor waits for it so the directory can continue routing messages.
Use this on demand, away from frame preparation. Ordinary captures
never request this work. The classic collector reports `available = 0`.

GC2 records paths for this collection only. The summary distinguishes
two actors' heaps, their mailboxes including saved results, and other
roots. For every newly discovered path the collector
propagates that path through the immutable descendants. Each object
contributes its allocator slot size to one bucket. Only the numeric
buckets cross into Foil.

| First actor's field | Meaning in bytes |
| --- | --- |
| `reachable` | Union of its heap and mail paths |
| `heap_only`, `mail_only`, `both` | Disjoint parts of that union, regardless of other owners |
| `exclusive` | No path from any other root at this collection |
| `shared` | Remaining reachable bytes, including objects held by the host |
| `with_peer` | Intersection with a distinct second actor, including objects also held elsewhere |
| `total` | Whole traced store, counting each allocation once |

Use `(memory/causes (memory/explain eden "terrain"))` to break down
the shared bytes. For a pair trace, this breaks down only the portion
outside `with_peer`. Each named field counts bytes held through just
that class in addition to the selected actor. `multiple` counts the
intersections once. Keep the trace if you want to inspect several
fields at the same cut.

The trace's `sources` row preserves exact combinations. Add the bits
for other actors (1), host roots (2), compiled programs (4), synchronous
host replies (8), current publications (16), queued publications (32)
and late promotions (64). For example, `trace.sources.at(12)` counts
objects shared with both compiled programs and host replies, with no
other outside path. A callback borrows its message from the passive
inbox. Only a synchronous caller keeps a separate reply root until
the next request. Older 32-bin traces have no source row.

This measures GC2 slots, excluding private heaps, memory-mapped code,
external allocations and objects allocated after the cut. Late
promotions can lower the exclusive estimate. Equal contents stored
twice count as two allocations. A trace cannot tell which field within
an actor retained a value.

`ActorTrim` runs on the receiving actor, which checks its own used
heap against the supplied byte threshold. Zero requests a collection
even for a small working set. The result is the decrease in used
working storage during that collection. Live state survives. Resident
memory and the shared store can change independently. Call this at a
maintenance boundary since the targeted actor waits for its own GC1.

### Native observation protocol

A host can register once with a slot-zero `observe` input. Eden's
`resources` request then arrives on the host's slot-zero publication
lane. On the owning thread return a slot-zero `resources` input with
a row of `memory/resource` values. A host without a provider returns
an empty inventory directly from Foil. The directory keeps the reply
capability while sampling and continues routing other messages. When
Eden and the live inspector sample concurrently, the directory sends
the next probe only after answering the previous one.

Applications can opt into a second client with
`(shared/hosted create [memory/watch])` in place of `(shared/serve create)`.
The reserved `$memory` binding starts on the host's first request. It
uses the same directory as the prompt, even without a terminal. It
samples itself locally to avoid a request to its own mailbox. It is
excluded from discovery but supports `(memory/explain eden "$memory")`
once opened. The host receives only scalar data. No PLAN geometry
or actor handle needs to enter a UI token.

The sample payload is `1`. An explicit `evict` uses a `shared/request`
on that lane with the owner, generation in `slot` and device revision.
Return an empty row for unsupported requests or a single count of
released bytes. The device owner must recheck the request against
current state and completion before releasing storage. Hosts that
only report resources can ignore eviction by returning an empty row.

Use the actor's binding name as `owner`, a domain such as `host` or
`device`, and a generation unique to a resource within this application.
Keep the generation when updating in place. Multiple views of a shared
bank contribute one row with a view count. Mark a bank `pending` if its
last reader hasn't finished. Sampling must never wait for the GPU or
change the resource's lifetime. See [Terrain Studio](../geometry/README.md#inspect-terrain-memory)
for a working integration.

## Inspect the shared collector

With a matching Enki build, every actor in one store sees the same GC2
statistics. The working heap is still private to the actor.

```foil
(actors/inspect eden 42).heap_bytes
(actors/inspect eden 42).gc.max_pause_ns
(actors/inspect eden 42).gc.pending_spans
(shared/inspect eden "terrain").gc.reclaimed_bytes
```

Use the last expression in the gallery's own prompt. `pause_ns` measures
the last successful stop for root capture. `trace_ns` measures marking
and `cycle_ns` includes sweeping. `allocated_bytes` and `reclaimed_bytes`
are cumulative rounded slot sizes. `remembered_hits` counts reused root
sets on parked actors and `reserve_hits` counts worker reserve allocations.
`young_cycles` counts collections that kept the preceding mature graph.
The native API also reports aborted capture attempts in `deferred` and
`max_deferred_ns`.

For correctness checks, `ENKI_GC2=verify` compares reachable slots against
the synchronous collector at the same stop. Any missing live slot aborts.
`verified` counts comparisons and `excess_bytes` sums conservative retention
over them. The same slot can count more than once. Verification itself
stops execution for a full trace.

```sh
ENKI_GC2=verify ENKI_GC2_BYTES=16777216 extras/mounts/actors/check
extras/mounts/actors/bench-gc2 /path/to/gallery.p6 8192 poll
extras/mounts/actors/bench-gc2 /path/to/gallery.p6 8192 force
extras/mounts/actors/bench-gc2 /path/to/gallery.p6 8192 poll --actors
extras/mounts/actors/bench-gc2 /path/to/gallery.p6 8192 force --actors
```

The Linux benchmark needs the adjacent `gallery.p6.root`. Nix links the
workspace's Enki release libraries, including any `ENKI_ROOT` override.
Without Nix, supply a compatible checkout in `ENKI_ROOT` and install its
native build dependencies, including libwebsockets. The benchmark drives
the Foil slider at 240 Hz, checks every prepared value and commits synthetic
100,000-vertex PLAN snapshots on a second heap. Both modes request a
collection 3 ms after the preceding one finishes. `poll` permits young
cycles and `force` requires full ones. `control` skips measured collections
and is limited to 240 inputs to bound memory growth.

With `--actors`, a test-only Wisp imports the gallery into the running
Eden store before the first actor turn. It attaches gallery bytecode only
to new native laws. Eden keeps its own compiler policy for shared laws.
Four workers run batches of 500 actors with cancellation and remounting.
The driver checks every batch report, counts distinct actors replying
during the timed interval, and leaves collection timing to one thread.
Use trusted local packages. The launcher runs on a disposable snapshot.

The scheduler lends stable continuations to GC2. A resuming owner can
finish its own pending scan. The GUI instead publishes its store edges
while the frame is still hot. Ordinary host callbacks remain synchronous
unless the owner explicitly lends them. See Enki's `DEVELOP.md` for the
freeze, publish and thaw contract.

`gate` and `pulse-wait` measure actual entry times for the GUI and a 10 kHz
probe. `gate-and-locks` includes the heap handoff and statically linked
pthread mutex acquisition during the update, even without contention.
It can include scheduling and contention unrelated to GC. `total-gc-work`
adds the cost of publishing roots to each input before taking percentiles.
`pause` samples every successful global stop irrespective of input timing.
`scheduled-gate` charges each absolute deadline inside a completed
pause for its remaining duration, including deadlines the OS slept through.
`deadline-to-result` includes wake-up and Foil preparation. These CPU
measurements exclude rendering and display presentation.
