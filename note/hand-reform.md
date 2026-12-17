# Hand Reform: Making Hands First-Class Over Feet

## 1. Motivation: Why Feet Have Been Eating Hands

Shrine divides active behavior between two mechanisms ([shrine.foil](../src/foil/sys/shrine.foil), [effects.md](arch/effects.md)):

- **Hands (kooks)** are pure, deterministic reducers (`form` records invoked via `/sys/limb`) whose state lives in versioned namespace myths, whose inputs arrive reactively through `/sys/crew` and child gifts, and whose entire execution history is inspectable and `/h`-scrubbable.
- **Feet** are concurrent, imperative actors registered with Helm (`helm/startup/register`) that hold OS/runtime resources, communicate over a data-only gateway (`feet/request`, `feet/reply`, `feet/fact`), and perform real I/O.

In principle, feet should be thin syscall bridges and hands should own application and protocol logic. In practice, recent subsystems—`gw_mesa`, `shuin-chat`'s agent and wallet drivers, `codex_foot`, `repl_foot`, and earlier Python-to-Foil migrations—have pulled pure state machines, deduplication tables, routing logic, and write queues *into feet*.

`src/foil/gw_mesa.foil` illustrates the drift clearly:
- Its decision kernel (`gw_mesa/core`: knock intake, `pending` tickets, `seen` dedup, sponsor tracking, translating verification outcomes into `/io/mesa/<peer>` and `stand` writes) is **100% pure namespace-to-namespace state management**.
- Yet because it is written as a foot registered at `/<self>/io/groundwire`, it cannot subscribe to `/<self>/io/mesa` directly. It spawns a 1-second `poller_actor` to repeatedly `feet/query/peek` `/io/mesa`, implements its own serial `write_job` queue with `poke`-then-`make` retry (`tried_make`), and keeps all in-flight verification state in ephemeral actor RAM—invisible to Explorer, lost on restart, and un-scrubbable in `/h`.

Developers reach for feet even for pure logic because **hands currently have six concrete ergonomic and safety disadvantages**:

| Friction point | What happens with a hand today | Why a foot feels easier |
| --- | --- | --- |
| **Failure blast radius** | Any `hear` trap or fuel exhaustion rolls back the *triggering publisher's* commit (`feet/run_guarded` in `helm.foil`). | A foot crashes or logs independently; it can never break upstream writers like `/io/mesa`. |
| **Missing core I/O pipes** | Eden boots only `fs_foot` and inbound `http_foot`. No standard `/io/http/outbound`, no `/io/timer`, and `btc_foot` speaks raw actor handles (`Spawn`/`SendCaps`), not namespace records. | A foot can call `Fetch`, `Sleep`, `Connect`, or message `btc_foot` directly. |
| **Publishing & reload ceremony** | `form` and `op` closures must be installed into protected `/<self>/kook/*` or app records and manually refreshed (`eden/refresh`) on reload. | Feet are plain Foil functions passed at startup via `mount.json` `"start"` hooks. |
| **Write semantics (`poke` vs `warp`)** | `poke` fails with `'poke_missing` on absent nodes and cannot delete slots; `make` clobbers unrelated slots; `warp` always runs `init` on existing kooked targets, cannot distinguish absent from empty, and cannot return domain errors. | A foot holds a `namespace` snapshot so it can check-then-write or retry on failure. |
| **Read scope & untyped state** | `bowl` sees only `kids` and static `/sys/crew` (forcing "parked peeks" like `pc_slot` in `extras/mounts/chat/main.foil` or abandoning `form` for `command_hand`), and handlers manually box/unbox raw `myth`/`pail` maps. | A foot works with ordinary typed Foil structs and issues arbitrary `snapshot`/`peek` queries. |
| **Testing & wiring overhead** | Testing a hand requires seeding `/kook/*`, `limb_slot`, `crew_slot`, and driving `sovereign_cycle`. | Testing a foot's core is a direct Foil function call. |

### The Design Goal and Litmus Test

Hand reform aims to make **writing a hand strictly simpler and safer than writing a foot** for anything that does not touch the OS, while enforcing one clear architectural boundary:

> **Litmus test:** Does a piece of code touch a socket, file descriptor, `Fetch`, OS process, timer, or host-side secret/anti-rollback file? If yes, keep it in the thinnest possible **foot**. If it transforms namespace records, tracks pending work, deduplicates, enforces policy, or coordinates across subtrees, it belongs in a **hand**.

The rest of this document specifies six coordinated reforms—most of them small, localized changes to `compiler.foil`, `namespace.foil`, `helm.foil`, `stdlib`, and `eden.foil`—that remove each friction point without weakening Shrine's determinism or security invariants.

---

## 2. Pillar 1: Direct `/lib` Publication for `form` and `op`

### The Problem Today

Today, a kook's `form` closure lives inside a dedicated record under `/<self>/kook/<name>` (installed by `eden/boot` or mount activation), and a `warp` target's `op` closure lives inside a custom record holding `/sys/op`. Because `/<self>/kook` is in `feet/protected` ([helm.foil](../src/foil/stdlib/runtime/helm.foil#L402-L412)), ordinary mounts and rescans cannot easily update behaviors without custom refresh hooks (`eden/refresh`), and saved-world reloads must keep `/kook/*` closures synchronized with newly published `/lib` code.

Meanwhile, `command_hand` already solved this cleanly in [compiler.foil](../src/foil/stdlib/runtime/compiler.foil#L43-L49):

```foil
' Retain only explicitly exported command grants. Ordinary compiled
' values stay in the artifact; feet cannot supply executable code.
= card1
  ? value.len
    > grant=command_hand/grant value.at(0) card0
    | card0.put command_hand/slot grant
  card0
```

When a Foil module defines a value of type `command_hand/grant`, the trusted compiler publisher automatically attaches it to the definition's `/<self>/lib/<owner>/<decl>` record. Source rescans and core reloads update `/<self>/lib/...` automatically, with zero extra registry or bootstrap code.

### The Reform

1. **Retain `form`, `op`, and `weep_op` values on `/lib` definition records during publication.**
   Extend `compiler_publication/build_record` in `src/foil/stdlib/runtime/compiler.foil` to inspect `value.at(0)` for `form`, `op`, and `weep_op` alongside `command_hand/grant`:

   ```foil
   = card1
     ? value.len
       ? value.at(0)
         > grant=command_hand/grant card0.put(command_hand/slot grant)
         > behavior=form card0.put(system_vocabulary/form behavior)
         > operation=op card0.put(system_vocabulary/op operation)
         > upsert_op=weep_op card0.put(system_vocabulary/op upsert_op)
       card0
     card0
   ```

   **Why this preserves all security invariants:**
   - `/<self>/lib` is already protected by `feet/protected`, and `feet/literal` still forbids any foot from submitting executable closures in `feet/query/commit`. Only the trusted compiler publisher writes `/sys/form` and `/sys/op` slots beneath `/<self>/lib`.
   - `resolve_access` ([namespace.foil](../src/foil/namespace.foil#L3574-L3598)), `dispatch_warp` ([namespace.foil](../src/foil/namespace.foil#L3688-L3705)), and `dispatch_weep` (Section 3) all look up `system_vocabulary/form` and `system_vocabulary/op` at whatever path the ref names—none restricts refs to `/<self>/kook`. Pointing `kook([[self 'lib 'my_app 'verifier_hand]])` or `writ/weep([self 'lib 'mesa 'accept_peer] input)` works directly.
   - Because `/lib` is versioned, refs naturally follow the latest published behavior on mount rescan/reload, while callers that want frozen behavior can reference a pinned historical path `/h/x/<case>/...` once historical resolution is permitted for read-only `/lib` refs.

2. **Declarative `"hands"` registration in `mount.json`.**
   Just as declarative Goo workspaces in [MOUNTS.md](../MOUNTS.md#L249-L282) eliminated manual HTTP/route activation boilerplate, add an optional `"hands"` array to version-1 `mount.json`:

   ```json
   "hands": [
     {
       "path": ["io", "groundwire"],
       "form": ["lib", "gw_mesa", "verifier_hand"],
       "crew": {
         "mesa": ["z", ["io", "mesa"]],
         "btc":  ["z", ["io", "btc"]]
       },
       "seed": {
         "domain": "urbtc"
       }
     }
   ]
   ```

   On mount activation (when the target record does not yet exist), Eden seeds the record with `/sys/limb` pointing at the published `/lib` form, `/sys/crew` wired to the declared deps, and initial data slots—without overwriting live state on restart or rescan. Rescanning the mount republishes `/<self>/lib/gw_mesa/verifier_hand`, so the live hand immediately runs the updated behavior on its next event.

---

## 3. Pillar 2: `writ/weep` — Upsert-by-Operation Over Raw `poke`

### Why `poke` Is the Wrong Default for Hands

`writ/poke` is an unstructured shallow map-meld:
- It aborts with `'poke_missing` if the target record does not exist ([namespace.foil:3711](../src/foil/namespace.foil#L3711)), whereas `writ/make` replaces the entire record and wipes unrelated slots.
- It lets any writer blindly overwrite arbitrary slots—including `/sys/limb`, `/sys/crew`, or slots owned by another subsystem.
- **It cannot delete a slot.** Callers are forced into sentinel hacks like overwriting fresh markers to `0` ([vanes.foil:120](../src/foil/vanes.foil#L120)).

Consider a concrete flow from [gw_mesa.foil](../src/foil/gw_mesa.foil#L334-L432) writing to two records owned by Mesa:
1. **`/<self>/io/mesa/<peer>` on `on_accept`:** On first contact (from a stranger knock at `/<self>/io/mesa/<peer>/knock`), `/<self>/io/mesa/<peer>` does not exist yet—so `writ/poke` fails with `'poke_missing`. On a later key rotation (`life = 2`) where the Groundwire pass carries `fief = ./none`, `build_card` omits `/host` and `/port`—so `writ/make` wipes the existing `/host` and `/port` slots, breaking UDP routing.
2. **`/<self>/io/mesa/<peer>/stand` (shared between Mesa and Groundwire):** Mesa writes `/head` (the latest synced stamp), while Groundwire writes `/status`, `/cause`, and `/barred`. Before the first epic lands, `stand` does not exist (`poke` fails); after epics land, `make` destroys `/head`. And when a previously rejected peer is later admitted, `poke` cannot delete `/barred`.

Today `gw_mesa` works around this as a foot with a two-round retry queue (`write_job.upsert` + `tried_make` in [gw_mesa.foil:572-630](../src/foil/gw_mesa.foil#L572-L630): try `poke`, and if Helm returns an error, resend `make`). A synchronous hand cannot run that retry dance, and checking existence first requires either pre-subscribing every dynamic target or peeking first.

### Introducing `writ/weep` (Sibling to `writ/warp`)

`writ/warp` already points in the right direction (named transitions instead of blind map-melding), but leaves three gaps: it unconditionally finishes with `initialize_access` (re-running `init` on already-existing kooked records and prizing `mode/add`), its `op.fn` collapses absent and empty records into `myth/new`, and `op.fn` cannot return structured domain errors.

Rather than breaking existing `warp` callers or adding a raw `writ/upsert` map-meld, introduce a sibling `writ` verb **`weep`** with crisp upsert semantics and a minimal single-field operation type **`weep_op`**:

```foil
' src/foil/sys/shrine.foil
+ writ
  & ,/make ,/poke ,/cull ,/warp ,/weep

  + weep
    ' Upsert-with-an-overlay: resolve op, inspect maybe[myth] at dst,
    ' run the transition (allowing domain rejection), and commit:
    '   - absent  -> create (note/make + mode/add + init on kooks)
    '   - present -> replace (note/make + mode/dif, preserving existing
    '                kooks without re-running init; init only newly
    '                attached kooks)
    @ op=path input=myth

+ weep_op
  ' Minimal presence-aware, fallible transition for writ/weep.
  ' existing is ./none when dst is absent/tombstoned, ./some(cur) when live.
  @ fn={\ myth maybe[myth] ^ either[iota myth]}
```

**Why `weep_op` has only one field (unlike legacy `op`):**
- `op.receiver` and `op.output` are unused documentation stubs (Grove/Goo actions use their own typed schemas).
- `op.name` and `op.lede` are redundant under `/<self>/lib/...`, where `compiler_publication/build_record` already populates the path, `/sys/lede`, `/sys/help` (from docstrings), and `/sys/mold`.
- `op.inputs` is only read by the legacy HTML form renderer in `extras/mounts/web/web.foil`. Any future UI metadata belongs on the record's own slots, not inside the kernel's `weep_op` struct—matching single-field `command_hand/grant` and `wing`.

### Exact Dispatch Semantics (`dispatch_weep` in `src/foil/namespace.foil`)

1. **Resolution & backward compatibility:** Look up `system_vocabulary/op` at `op_p`. If it holds a `weep_op`, call `wop.fn(input, existed)`. If it holds a legacy `op`, adapt it via `./ok (legacy.fn(input, existed.fall(myth/new)))`.
2. **Precondition support (`/sys/if_case`):** Add `{./weep op=_ i=_} (judged i).run(\ i2=_ writ/weep(op i2))` to `precondition` ([namespace.foil:3932](../src/foil/namespace.foil#L3932)) so callers get optimistic CAS (`/sys/if_case = 0` for create-only, `/sys/if_case = N` for compare-and-swap) for free.
3. **Create branch (`existed = ./none`, including reviving a tombstoned target):** Delegate to `initialize_access b next wm1 access` (`note/make(out)`, `mode/add` in `wm.prize`, run `init` on all attached kooks, ingest cards).
4. **Update branch (`existed = ./some(cur)`):**
   - Validate `next`'s `limb_slot` via `resolve_access` (preserving `'kook_bad`/`'kook_unknown` checks).
   - Compute `added = new_kook_refs cur next` (refs in `next` that were not already on `cur`).
   - Do **not** re-run `init` on already-attached kooks, and do not double-run `talk` (`fn` *is* the transition). Only run `init` for `added` kooks, if any.
   - Commit via `record_with_mode dst (./make out) ./dif wm1`:
     - **`note/make(out)` in `wm.toil`** guarantees wholesale replacement so slots removed with `.del(...)` genuinely vanish (unlike `note/poke`, which melds and resurrects deleted slots).
     - **`mode/dif` in `wm.prize`** ensures parent `take` gifts (such as `fetch/take`) see an update (`./dif`), not a spurious child creation (`./add`)—avoiding `note_mode`'s `make -> add` mapping.
   - In `sov/step`, deep structural equality against `was` ensures a no-op `weep` mints no case, sign, or notification, while a real update advances `data` without advancing `shape`. `guard_diffs` (`lash`) and `gate/blocked` (tombstone prefixes) apply unchanged.

### How the Five `writ` Verbs Fit Together

| `writ` | Missing target | Existing target | Can delete slots? | Kook lifecycle on existing target |
| --- | --- | --- | --- | --- |
| `make` | Create | Wholesale replace | Yes | Always re-runs `init` |
| `poke` | Fails (`'poke_missing`) | Shallow map meld | No | Runs `talk` |
| `cull` | Tombstone | Recursive tombstone | N/A | None |
| `warp` | `op(input, empty)` → create | `op(input, cur)` → replace | Yes | Always re-runs `init` (legacy behavior preserved) |
| **`weep`** | **`fn(input, none)` → create or reject** | **`fn(input, some(cur))` → replace or reject** | **Yes** | **Preserves existing kooks (no re-`init`); `init` only newly added kooks; prizes `./dif`** |

### Stdlib `weep` Combinators (`stdlib/base`)

Small pure combinators cover the common patterns and prevent ops from accidentally dropping `/sys/limb` or `/sys/crew`:
- `weep/keep_sys`: wraps a `weep_op` function so existing `limb_slot` and `crew_slot` are copied forward unless explicitly replaced.
- `weep/upsert`: `{\ myth myth ^ either[iota myth]}` (receives `existing.fall(myth/new)` with `keep_sys`).
- `weep/update`: rejects `./none` with `./err 'weep_missing` (strict update-only, with `keep_sys`).
- `weep/create`: rejects `./some _` with `./err 'weep_exists` (create-once).
- `weep/meld`: a single published stdlib `weep_op` (`cur.meld(input)`) for callers that genuinely want generic merge-or-create.

With `/lib`-published `weep_op`s, **hands should default to `writ/weep`** for cross-record writes instead of raw `poke` or `make`.

---

## 4. Pillar 3: Fault-Isolated Reactive `hear` Delivery

### The Problem Today

In [helm.foil](../src/foil/stdlib/runtime/helm.foil#L471-L480), `feet/run_guarded` calls `sovereign_cycle_guarded` with a shared 128-round budget and rejects the entire commit if `spill` is `some`:

```foil
? (sovereign_cycle_guarded command 128 soul/empty state guard)
  > {./fail why=_} (./err why)
  > {./spun next=_ moves=_ rounds=_ ack=_ spill=_}
    ? spill
      > {./some why=_} (./err why)
    ? moves.len (./err 'outbound_not_supported)
    | ./ok next
```

This couples every upstream publisher to every downstream subscriber:
- If `/<self>/io/groundwire` is a hand watching `/<self>/io/mesa`, and a bug in the verifier traps or hits `cycle_exhausted` during `hear`, **Mesa's knock write is rolled back and fails**.
- Any third-party mount attaching a `hear` watcher to an app or `/io` subtree can inadvertently DoS unrelated commits.

This single property is arguably the strongest practical reason engineers currently choose feet over hands for critical services.

### The Reform: Two-Phase Commit with Per-Subscriber Isolation

Split admission into two distinct phases with clear failure semantics:

1. **Phase 1 — Atomic Write Transaction (synchronous, all-or-nothing):**
   Runs the submitted command (`make`, `poke`, `cull`, `warp`, `weep`, `command_hand`), its `init`/`talk`, its parent `take` gift cascade, `lash` contract validation (`guard_diffs`), and `feet/admitted` protected-tree checks.
   - **Rule:** Anything in Phase 1 can veto the write. If Phase 1 fails, nothing commits and the caller receives the error.
   - `publication_hand` (the privileged compiler hand) keeps its existing synchronous hook when needed, or runs explicitly between Phase 1 and Phase 2.

2. **Phase 2 — Isolated Reactive `hear` Delivery (post-commit, per-subscriber):**
   Once Phase 1 produces a valid committed `state_1`, compute `news = sovereign_react(signs, state_1)` (plus lens reactions). Process each subscriber `(sub_path, changed_deps)` **in its own isolated guarded step** (canonical `lte_pith` order, preserving full determinism!):
   - Run `dispatch_hear` for `sub_path` (plus any local cards/gifts it emits within its own transaction) with a per-subscriber fuel budget (e.g., 32–64 steps) and inside `Try`, guarded by `feet/admitted` and `guard_diffs`.
   - **On success:** Advance `state` with `sub_path`'s committed delta and enqueue any newly triggered downstream `hear` subscribers for the next round (bounded by an overall round cap, e.g., 128).
   - **On failure** (runtime trap, `'kook_bad`, `'curb_type`, `'grind_exhausted`, `'publication_requires_authority`, `'outbound_not_supported`):
     - **Roll back only `sub_path`'s candidate transaction.** Phase 1 and all other subscribers' commits remain intact.
     - **Surface the fault deterministically on `sub_path`:**
       - Revive the dormant `goof` arm already declared on `form` in [shrine.foil:353](../src/foil/sys/shrine.foil#L353) (run inside a tight, no-card `Try`), or by default record a structured `/sys/fault` slot on `sub_path` containing `{code=iota, epoch=nat, deps=row[dep]}` (without triggering another `hear` loop on itself).
       - Explorer and `hand_test` can display `/sys/fault` directly so broken hands fail loudly and visibly rather than silently—while never breaking upstream producers.

### Automatic Initial `hear` on Crew Attachment

In [CONTEXT.md](../CONTEXT.md#L437-L442), subscribing via `/sys/crew` is specified to deliver an **init event carrying the current value of the newly watched name**, so a subscriber is never blind. Currently, `overlay_cache.foil` has to work around the lack of this by emitting a self-poke (`writ/poke myth/new` in `overlay_cache/schedule`) just to trigger a second step after `/sys/crew` lands.

Under Phase 2, whenever a committed delta adds a new entry to a record's `/sys/crew` (either in `make`/`init` or when re-aiming `/sys/crew` in `weep`/`warp`/`talk`), automatically enqueue a `hear` activation for that record carrying the newly added `dep`s in Phase 2 (deduplicated if already triggered in the same round). Hands immediately observe initial state without self-poke tricks.

---

## 5. Pillar 4: Ergonomic Hand Authoring — Typed State and Scoped `peek`

Even with `/lib` publishing, `weep`, and isolated `hear`, raw `form` authoring still feels heavier than writing a foot because of untyped `myth` manipulation and `bowl`'s narrow read window.

### 5.1 Typed Hand Combinators (`stdlib/base` `hand` Module)

A foot's core (like `gw_mesa/core` or `btc_chain/state`) is pleasant to write because it operates on a typed Foil record (`@ ...`) rather than stringly-typed `myth.nat_at('/foo 0)` / `myth.put('/bar pails/n(x))` calls.

Provide a small pure-Foil combinator layer in `stdlib/base` (no kernel changes required) that wraps a typed state struct `S` into a standard `form`:

```foil
+ hand
  + spec
   !! s
    @ initial={\ bowl myth ^ s}
      on_init={\ bowl s ^ {* row[{* p=path q=writ}] s}}
      on_talk={\ bowl s myth ^ {* row[{* p=path q=writ}] s}}
      on_take={\ bowl s axal[mode] ^ {* row[{* p=path q=writ}] s}}
      on_hear={\ bowl s row[dep] ^ {* row[{* p=path q=writ}] s}}

  + typed
   !! s
    ' Stores the typed state value S in /sys/state (or a chosen slot),
    ' preserving all /sys/limb, /sys/crew, and metadata slots automatically.
    \ sp=hand/spec[s]
    ^ form
    ...
```

Alongside small helpers:
- `hand/emit/weep dst op input` → `(* dst (writ/weep op input))`
- `hand/emit/cull dst` → `(* dst ./cull)`
- `hand/crew entries` → builds `/sys/crew` from `row[{* iota care path}]`
- `hand/crew_value slot bowl` / `hand/crew_records slot bowl` → typed helpers to read hydrated crew records without repeating `b.crew.get(...).run(...).fall(...)`

Because `S` is a single nominal Foil type stored in a slot, it:
- Typechecks completely at compile time;
- Automatically reflects into Explorer and `namespace_text` via `/sys/mold`;
- Never accidentally drops `/sys/limb` or `/sys/crew` when updating state;
- Keeps the exact same pure-reducer ergonomics as `gw_mesa/core`, but persisted in the namespace.

### 5.2 Scoped Read-Only `peek` on `bowl`

Today, a `form` handler can only read `bowl.kids` (direct children at care `y`) and static `/sys/crew` entries. Whenever a hand needs to look up a *dynamically named* path—for example:
- Checking whether `/<self>/io/groundwire/known/<sponsor>` exists when a knock arrives from an unknown `<peer>`;
- Reading `/<self>/io/mesa/<peer>` to inspect an existing card before emitting an update;
- Reading a user-selected path in a chat/agent tool call (which forced `extras/mounts/chat/main.foil` to invent "parked peeks" `pc_slot` that stall for an extra commit round, and forced `shuin-chat/agents.foil` out of `form` into `command_hand`),

the hand has no way to read it synchronously.

**The Reform:** Add a pure, deterministic, fuel-bounded read-only lookup to `bowl`:

```foil
' Inside bowl (src/foil/sys/shrine.foil):
@ src=path
  here=path
  now=nat
  eny=nat
  kids=axal[myth]
  crew=mop[path axal[saga] lt_pith]
  peek={\ care path ^ res[axal[saga]]}
```

**Semantics and guardrails:**
1. **Committed snapshot only (matching `CONTEXT.md`):** `bowl.peek` wraps `sovereign_reader` captured at the start of the round (`state` before the current activation's uncommitted writes). This keeps reads deterministic and prevents order-dependent peeking of sibling inflight writes.
2. **Authority-scoped:** `peek` is permitted for paths under the local sovereign (`state.self`), `/sys`, and read-only peer stores (`namespace.peers`)—or further attenuated if a record carries an explicit read-scope grant later. It cannot execute side effects or mutate state.
3. **Bounded fuel / size:** Care `x` and `y` peeks are cheap O(depth) lookups; care `z` peeks should enforce a node budget (e.g., matching existing bounded read limits) so a hand cannot stall Helm with an accidental full-namespace `z` walk. (Large standing scans still belong in `/sys/crew` + incremental updates or cells/overlays.)

With `bowl.peek`, hands no longer need parked-peek state machines or `command_hand` workarounds just to inspect a dynamic record.

---

## 6. Pillar 5: Thin, Standard "Dumb Pipe" Core Feet

A hand can only stay pure if the external world is already reachable through **namespace records**. Every missing generic I/O foot forces mount authors to spin up a custom foot—and once a custom foot exists, logic inevitably accretes inside it.

### The Dumb-Pipe Foot Contract

Every I/O foot should follow one uniform pattern under `/<self>/io/<service>`:
1. **Foot owns only:** OS/network handles, blocking syscalls, timers, background worker actors, and host-side secrets/anti-rollback files.
2. **Inbound external events:** The foot `weep`s (or `make`s) raw event records under `/<self>/io/<service>/events/*` or updates well-known status records (e.g., `/<self>/io/btc/tip`, `/<self>/io/mesa/<peer>/knock`).
3. **Outbound I/O requests:** Hands emit `writ/weep` (or `writ/make`) to create a request record under `/<self>/io/<service>/req/<id>` carrying literal request data (and, if needed, a credential *name*, never the secret).
4. **Foot fulfills requests:** The foot receives a `feet/fact` for its `/io/<service>` binding (or watches `/req`), claims the request, performs the raw I/O in a spawned worker actor, and `weep`s the result onto the request record (or `/res/<id>`).
5. **Hands react:** The requesting hand watches its request/result path (or `/events`) via `/sys/crew` and runs its next state transition in Phase 2.

*(Note: Helm currently delivers `feet/fact` at care `y` for a foot's registered `home`. Registering a foot at `/<self>/io/<service>/req`—or letting a foot watch direct child request records under `/<self>/io/<service>`—means the foot wakes immediately on new requests with zero polling and without even needing a `take` tripwire kook.)*

### Three High-Leverage Feet to Standardize

1. **Core Outbound HTTP Foot (`/<self>/io/http/outbound`)**
   - Unify the existing `fetch` record vocabulary in [vanes.foil](../src/foil/vanes.foil#L110-L160) with [shuin-chat/namespace_http.foil](../extras/mounts/shuin-chat/namespace_http.foil) and boot it as a standard Eden foot (opt-in via host credential map).
   - Hands submit `{method, url, headers, body, credential, deadline_ms}`; the foot attaches the secret header from its closure, enforces URL allowlists per credential, calls `Fetch` in a worker actor, and `weep`s `{state="complete"|"failed", status, headers, body}` onto the request record.
   - Immediately eliminates custom HTTP feet in `shuin-chat`, `openrouter`, and the MCP sync/digest/web runners.

2. **Core Timer / Alarm Foot (`/<self>/io/timer`)**
   - Hands create an alarm record `/<self>/io/timer/<id>` carrying `{at_ms, repeat_ms?}` (or `{after_ms}`).
   - The foot tracks deadlines in an in-memory priority queue with one `Sleep` waiter actor; when a deadline fires, the foot `weep`s `{fired_at=now, count=count+1}` onto `/<self>/io/timer/<id>`.
   - Hands watch their alarm record in `/sys/crew` for timeouts, retries, exponential backoff, and periodic reconciliation—completely eliminating ad-hoc `poller_actor` / `Sleep` threads in mounts.

3. **Namespace-Facing Bitcoin SPV Foot (`/<self>/io/btc`)**
   - Register `btc_foot` with Helm at `/<self>/io/btc` instead of keeping it a private `Spawn`/`SendCaps` actor:
     - Publishes sync status and tip at `/<self>/io/btc/tip` (`{ready, best_height, best_hash, best_filter_height, reorg_seq}`).
     - Accepts raw read requests at `/<self>/io/btc/req/<id>` (`get_header`, `get_filter`, `get_block`, `get_tx`, or `scan_bip158_range`), fulfilling them asynchronously via TCP P2P and `weep`ing the raw verified Bitcoin data back onto the request record.
   - Now *any* Bitcoin-backed protocol (Groundwire verification, watchtowers, payment watchers) can be written as a pure hand without touching sockets or spawning actors.

---

## 7. Pillar 6: First-Class Hand Testing Harness

Today, testing a foot's pure core is a one-line function call (`gw_mesa/intake_knocks ...`), whereas testing a hand requires assembling `/<self>/kook/*` form cards, seeding myths with `limb_slot` and `crew_slot`, constructing `soul` contexts, and unpacking `sovereign_gyre`.

Add a compact `hand_test` module (in `src/foil/stdlib/runtime/hand_test.foil` or `tests/` helpers) that makes testing a live hand in a real namespace just as short:

```foil
+ hand_test
  + world
    @ state=namespace faults=row[{* path=path why=iota}]

  ' Boot a minimal single-node namespace with the given /lib forms & ops bound.
  + boot
    \ forms=row[{* path=path f=form}] ops=row[{* path=path o=weep_op}]
    ^ hand_test/world

  ' Seat a hand record at target with its /lib form ref, crew, and initial myth.
  + seat
    \ target=path form_ref=path deps=crew init=myth w=hand_test/world
    ^ hand_test/world

  ' Apply a writ through real Phase 1 + isolated Phase 2 dispatch.
  + weep
    \ target=path op_ref=path input=myth w=hand_test/world
    ^ hand_test/world

  ' Inspect resulting record or recorded subscriber faults.
  + record
    \ target=path w=hand_test/world
    ^ maybe[myth]

  + fault_at
    \ target=path w=hand_test/world
    ^ maybe[iota]
```

With `hand_test`, a test for a reactive hand looks like:

```foil
= w0 | hand_test/boot [(* '/0x11/lib/gw/verifier gw_hand/form)]
       [(* '/0x11/lib/mesa/accept mesa_ops/accept)]
  w1 | hand_test/seat '/0x11/io/groundwire '/0x11/lib/gw/verifier crew init
  w2 | hand_test/make '/0x11/io/mesa/0x22/knock knock_card w1
' Assert the verifier hand reacted automatically and wrote a /io/btc request:
= req | hand_test/record '/0x11/io/btc/req/1 w2
```

This tests the *actual* crew hydration, `weep` transitions, `lash` contracts, and fault isolation—not a mocked stand-in—in roughly 10 lines.

---

## 8. Flagship Case Study: `gw_mesa` Before and After

To verify that hand reform actually beats writing a foot in practice, compare [gw_mesa.foil](../src/foil/gw_mesa.foil) before and after these reforms:

| Aspect | Today (`gw_mesa` as a foot) | After reform (`gw_mesa` as a hand) |
| --- | --- | --- |
| **Total foot code** | ~780 lines in `gw_mesa.foil` + 969 lines in `gw_provider.foil` + 721 lines in `btc_foot.foil` (3 coupled actor loops + bridge actor + connect actor + poller actor). | Only `/io/btc` (the TCP SPV socket driver) is a foot. All Groundwire coordination, dedup, ticket tracking, and Mesa card/stand translation live in a pure hand (~250–350 lines). |
| **Discovering knocks** | Spawns `poller_actor` (`Sleep 1`) to poll `/io/mesa` via `feet/query/peek`. | `/sys/crew` watches `/<self>/io/mesa` (`z` care) — wakes immediately on knock commit, zero polling. |
| **Writing peer cards & `stand`** | Serial `write_job` queue with `tried_make` `poke`→`make` retry in `on_committed`. | Emits `writ/weep` targeting `/<self>/lib/mesa/accept_peer` and `/<self>/lib/mesa/set_stand` directly in `yell` cards. |
| **Pending tickets & dedup state** | Invisible actor RAM (`rt_state`); lost on restart. | Typed `gw_state` stored in `/<self>/io/groundwire` (or child ticket records); persisted automatically, inspectable in Explorer, scrubbable in `/h`. |
| **Failure isolation** | Separate actor prevents breaking Mesa knocks. | Isolated Phase 2 `hear` delivery prevents breaking Mesa knocks *and* surfaces faults visibly at `/sys/fault`. |
| **Hot reload / upgrades** | Requires restarting the foot/service. | Rescanning the `groundwire` mount republishes `/<self>/lib/gw_mesa/verifier_hand`; live hand picks up the new code immediately. |

### Sketch of the Refactored Verifier Hand (Foil 1.0)

```foil
+ gw_state
  @ domain=str
    ready=bool
    next_ticket=nat
    pending=row[gw_pending]
    seen=row[gw_seen]

+ on_hear
  \ b=bowl st=gw_state changed=row[dep]
  ^ {* row[{* p=path q=writ}] gw_state}
  = mesa_tree | hand/crew_tree 'mesa b
    btc_tip   | hand/crew_record 'btc_tip b
    btc_res   | hand/crew_tree 'btc_res b
  ' 1. Sync readiness from /io/btc/tip -> weep /io/mesa
  = {* c1=_ st1=_} | gw_sync_ready b.here.at(0) btc_tip st
  ' 2. Intake any new knocks from /io/mesa/*/knock -> emit /io/btc/req/<tk>
  = {* c2=_ st2=_} | gw_intake_knocks b mesa_tree st1
  ' 3. Process completed SPV/BIP-158 results -> weep /io/mesa/<peer> or stand
  = {* c3=_ st3=_} | gw_apply_results b.here.at(0) btc_res st2
  (* c1.weld(c2).weld(c3) st3)

+ verifier_hand
  ^ form
  | hand/typed[gw_state] (hand/spec gw_init gw_on_init gw_on_talk gw_on_take on_hear)

' Companion /lib/mesa weep_ops used by the verifier hand:
+ accept_peer
  ^ weep_op
  | weep/upsert
  \ input=myth cur=myth
  ? (gt cur.nat_at('/life 0) input.nat_at('/life 0))
    (./err 'stale_life)
  | ./ok cur.meld(input)

+ set_stand
  ^ weep_op
  | weep/upsert
  \ input=myth cur=myth
  = merged cur.meld(input)
  ? (equal input.txt_at('/status) "ok")
    (./ok merged.del('/barred).del('/cause))
  | ./ok merged
```

No `Recv` loop, no `CloseHandle`, no `poller_actor`, no `ev_bridge_loop`, no `write_job` queue, no `tried_make` retry—and every intermediate state is ordinary versioned Shrine data.

---

## 9. Phased Rollout Plan

Each phase is independently shippable and testable without breaking existing feet or saved worlds:

### Phase 1: Publishing, `writ/weep`, and Authoring Ergonomics (Low Risk)
1. Extend `compiler_publication/build_record` ([compiler.foil](../src/foil/stdlib/runtime/compiler.foil#L43-L49)) to retain `form` in `/sys/form` and `op` / `weep_op` in `/sys/op` on `/<self>/lib/...` records.
2. Add `writ/weep`, single-field `weep_op`, `dispatch_weep` (with `record_with_mode` prizing `./dif` on update and `new_kook_refs` preserving existing kooks), and `/sys/if_case` precondition support in `namespace.foil`, plus the `weep/*` combinators (`keep_sys`, `upsert`, `update`, `create`, `meld`) in `stdlib/base`.
3. Add `hand/typed[S]`, `hand/emit`, and `hand_test` in `stdlib`, with native tests verifying `/lib`-published forms and `weep_op`s survive mount rescans and core reloads.

### Phase 2: Isolated `hear` Delivery and Crew Priming (Core Safety)
1. Split `sovereign_cycle_with` / `feet/run_guarded` into atomic Phase 1 (`init`/`talk`/`take`/`warp`/`weep`/`lash`) and per-subscriber fault-isolated Phase 2 (`hear`).
2. Wire `goof` / `/sys/fault` recording on subscriber failures so faults are visible and inspectable without aborting upstream writers.
3. Auto-deliver an initial `hear` in Phase 2 whenever a commit adds a new `/sys/crew` dependency (eliminating `overlay_cache/schedule`'s self-poke workaround).

### Phase 3: Scoped `bowl.peek` and Declarative Mount Hands
1. Add bounded, committed-snapshot `peek` to `bowl` (backed by `sovereign_reader`), closing the read-scope gap between `form` and `command_hand`.
2. Add declarative `"hands"` support to version-1 `mount.json` and `x/eden`.

### Phase 4: Standard Dumb-Pipe Core Feet and Reference Refactor
1. Promote `/<self>/io/http/outbound` and `/<self>/io/timer` into core Eden.
2. Expose `btc_foot` as a Helm-registered namespace foot at `/<self>/io/btc`.
3. Refactor `gw_mesa` into a hand as the reference blueprint, and adopt the foot-vs-hand litmus test in PR review.

---

## 10. Non-Goals (What Should Stay in Feet)

Encouraging hands does **not** mean eliminating feet. The following belong permanently in feet:
- **Raw transport & FFI engines:** `http_foot` (inbound HTTP sockets & SSE streams), `fs_foot` (host directory scans), `mesa_wire` (UDP socket, `libmesa` engine, and out-of-store `ring`/`mark` anti-rollback files), `btc_foot` (TCP P2P sockets & frame buffers), `repl_foot` (blocking `Input`/`Output` and backpressured subscriber queues).
- **Host secrets & external process bridges:** API keys/tokens in actor closures (`namespace_http`, `codex_foot`, `wallet_driver` Anvil bridge).
- **Cross-world store admission:** `foot_command/land` advancing read-only peer stores (`namespace.peers`) atomically alongside local statements.

Keeping feet strictly to this boundary—while giving hands `/lib` publication, `writ/weep`, fault isolation, typed state, scoped `peek`, and dumb-pipe I/O feet—turns hands back into the natural, default way to build on Shrine.

---

## 11. Implementation Notes (`hand-reform` branch)

- **Deferred:** Allowing `poke` (`writ/poke` / `note/poke`) to delete slots was intentionally deferred. Slot deletion and create-vs-update transitions are handled cleanly via `writ/weep` + `weep_op`.
- **Outbox integration:** Because `ax/main` ships first-class outbox cards (`/<self>/out/<foot>/<epoch>/<seq>` + `foot_command/retire`), the standard dumb-pipe feet (`http_out_foot`, `timer_foot`, `btc_io_foot`) and `gw_hand` use `hand/emit_out` -> `/out/<foot>` + atomic `foot_command/retire` with `writ/weep` replies instead of polling `/io/<foot>/req`.
- **Observer placement:** `idx/deps/file` and `sovereign_observer` now allow reactive `hear` observers under `/<self>/io` (e.g., `gw_hand` at `/<self>/io/groundwire`), with `idx/deps/edition` bumped to `3` so existing worlds refile automatically; only `/<self>/out` and `/<self>/log` remain excluded. Watched container subpaths (such as `<here>/res`) are created in `on_init` so `sov/finish` emits `z` signs rather than staying transparent.
- **Publication boxing:** `src/reaver/foil-publication.rvr` pail-boxes standalone nominal records (`typed-head = 0`) in `definition-records` so `compiler_publication/build_record` matches `command_hand/grant`, `form`, `op`, and `weep_op` uniformly on real `/lib` publications.
