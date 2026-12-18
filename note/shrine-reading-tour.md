# Shrine Interactive Reading Tour — Detailed Design & Curriculum

> **Goal:** Turn the Lore Workbench's **Reading Tour** into a self-contained, deeply educational walkthrough of Shrine — from zero to writing reactive hands, understanding Helm & dumb-pipe feet, and tracing boot, persistence, mounts, and live hot-reload — **without ever needing a separate code editor open beside it.**
>
> **Scope assumption:** Core namespace mechanics (`src/foil/namespace.foil` — `sov`, cares `x`/`y`/`z`, versioned history, two-phase commits) are treated as the solid foundation we reference and exercise, while everything *built around* the namespace (types, hand helpers, service protocols, Helm, persistence, compiler publication, source mounts, bootstrap, Eden, dumb-pipe feet, flagship hands, and the Reaver host bridge) gets deep, concrete, hands-on explanations and runnable experiments.

---

## 1. What Makes This Tour Actually Teach (vs. a Module Directory)

The first prototype listed 25 components flatly with 2-sentence summaries and 1-line examples. That works as an **index**, not as a **reading tour**. To actually build a working mental model from scratch, the tour needs four things:

1. **Structured Acts (not a flat 1..25 list):** Group components into **6 progressive Acts** where each Act answers one concrete architectural question before introducing the next layer.
2. **Real Multi-Step Live Labs (not trivial 1-liners):** Each chapter has 1–2 substantial, editable Foil labs that demonstrate *both the happy path and the failure/safety boundary* (e.g., watching Helm reject a stale revision or executable closure, watching a broken hand fault onto `/sys/fault` without rolling back Phase 1, watching `eden/converge` run idempotently twice, watching `gw_hand/op_accept_peer` reject a `stale_life` replay).
3. **Annotated Excerpts ("What to Notice"):** Every inline code excerpt highlights the 2–3 non-obvious lines that actually carry the invariants — why a check runs in a specific order, what happens on the error branch, or what data crosses a trust boundary.
4. **Cross-Cutting End-to-End Traces:** Real understanding comes from following one request across 5–6 files. Dedicated Trace chapters step through the exact path of (a) an HTTP request + outbox round-trip, (b) a reactive hand + Phase 2 fault + retirement, and (c) cold boot → saved-world resume → live core reload.

*(Meta-tooling components `lore_arch`, `lore_workbench`, and `lore_cli` move out of the main tour into an optional **Appendix: How This Workbench Works** so the core curriculum stays laser-focused on Shrine itself.)*

---

## 2. Proposed Curriculum (6 Acts + Appendix)

### Act I — Vocabulary & Mental Model ("What Data Flows Through Shrine?")
*Goal: Understand the shapes of records, transitions, and service protocols before any actors enter the picture.*

#### Chapter 1: Core Data Types (`src/foil/sys/shrine.foil`)
- **Narrative focus:**
  - The difference between a node's **record** (`myth`: ordered map from slot paths to typed `pail`s), its **version stamp** (`yuga`: independent `x`/`y`/`z` data & shape counters), and a **committed snapshot** (`saga` = `aeon` + pinned `myth`).
  - The write vocabulary: `note` (raw store mutations) vs. `writ` (dispatched mutations: `make`, `poke`, `warp`, `weep`, `cull`).
  - How reactive behaviors are represented as pure values: `form` (init/talk/take/hear/goof), `bowl` (what a handler can see), `crew` (what a hand subscribes to), and `weep_op` (presence-aware fallible record transitions).
- **Inline Excerpts to Feature:**
  - `myth` & `myth/meld` (why union is right-biased and how slots stay opaque keys).
  - `yuga` & `lock` (the distinction between *data* counter vs. *shape* counter — why watchers can distinguish "content changed" from "children appeared/disappeared").
  - `writ` & `weep_op` (why `weep_op` receives `maybe[myth]` instead of `myth`, and why it returns `either[iota myth]`).
- **Live Foil Lab:**
  - *Lab 1A — Records, Melding & Locks:* Build a multi-slot `myth`, meld an overlay onto it (observing collision precedence), inspect `yuga`/`lock` counters, and see why `myth/sing` demands a boxed `pail` rather than raw untyped data.
  - *"Try changing this":* Swap the argument order in `myth/meld` and re-run to verify which side wins slot collisions.

#### Chapter 2: Hand Builders & Safe Transitions (`src/foil/stdlib/base.foil`)
- **Narrative focus:**
  - Why raw `form` callbacks are verbose, and how **Hand Reform** makes writing pure reactive hands more ergonomic than writing feet:
    - `weep` combinators (`weep/upsert`, `weep/update`, `weep/create`, `weep/meld`) and `weep/keep_sys` (automatically preserving `/sys/limb` and `/sys/crew` so an app update never accidentally unseats a hand!).
    - `hand/typed` (typed state stored at `/sys/state`, returning `hand/step[s]` with state + outbound cards) and `hand/fault_of` (reading isolated Phase 2 faults from `/sys/fault`).
- **Inline Excerpts to Feature:**
  - `weep/keep_sys` & `weep/upsert` / `weep/update` / `weep/create` (showing exact slot-preservation and `'weep_missing` / `'weep_exists` rejection behavior).
  - `hand/typed` & `hand/step` (how typed state deserializes from `/sys/state`, runs pure handlers, and serializes back automatically).
- **Live Foil Labs:**
  - *Lab 2A — `weep` Lifecycle Matrix:* Run `weep/create`, `weep/update`, and `weep/upsert` against both `./none` (absent) and `./some(cur)` (existing with `/sys/limb` and `/sys/crew` attached). Verify: `create` rejects existing with `'weep_exists`, `update` rejects absent with `'weep_missing`, and `upsert` preserves `/sys/limb` even when the handler returns a fresh record without it.
  - *"Try changing this":* Pass a `weep/update` on `./none` or explicitly overwrite `limb_slot` to see the escape hatch.

#### Chapter 3: The Pure Kernel Boundary (`src/foil/namespace.foil` — Reference Recap)
- **Narrative focus:**
  - Assumes familiarity with `sov` and cares `x`/`y`/`z`; focuses specifically on the **four kernel contracts** everything above relies on:
    1. **Two-phase commits:** Phase 1 (`dispatch_access`) is atomic; Phase 2 (`sovereign_drain_news`) isolates each reacting hand so a throw lands on `/sys/fault` without rolling back Phase 1.
    2. **Bounded reads (`sovereign_peek_bounded`):** `bowl.peek` / `bowl.peek_x` are authority-scoped (excluding `/log`, `/out`, `/compiler`, `/sys`, peers) and capped at 512 live records.
    3. **Outbox (`/out`):** Outbound effects written to `/out/<foot>/...` are validated as pure data (`outbox/literal`), materialized at `/<self>/out/<foot>/<epoch>/<seq>`, and only culled via `sovereign_cycle_retire`.
    4. **Publication authority (`publication_hand`):** Normal hands cannot write executable code into `/lib`; only trusted publication paths advance `/lib`.
- **Inline Excerpts to Feature:**
  - `outbox/split` & `outbox/confined` (how outbound cards are separated from normal writes and verified data-only).
  - `sovereign_peek_bounded` (authority check + 512-record cap).
  - `sovereign_cycle_retire` (how Phase 1 + outbox drop + Phase 2 news drain compose).
- **Live Foil Lab:**
  - *Lab 3A — Outbox Path Parsing & Pure-Data Gate:* Run `outbox/parse` on `/out/timer/a` vs. `/<self>/out/timer/a` vs. normal paths, and run `outbox/literal` on pure data (`myth`) vs. a closure (`\ x=nat x`) to watch the kernel reject executable outbound payloads.

#### Chapter 4: Built-In Service Protocols (`src/foil/vanes.foil`)
- **Narrative focus:**
  - Shrine's core architectural split: **vanes** (pure namespace protocols) vs. **feet** (side-effecting I/O actors).
  - Walkthrough of `chore` (async job cards), `http` (request/response records), `fs` (scan request/report records), `pact` (application manifests), and `command_hand` (typed JSON command endpoints).
- **Inline Excerpts to Feature:**
  - `chore/req`, `chore/cfg`, `chore/cmd` (how async work is modeled purely as records).
  - `http/cfg_port` & `http/serve_form` (how HTTP config lives in the namespace without importing sockets).
  - `pact/card` & `pact/init` (how a manifest expands into seeds and behaviors).
- **Live Foil Lab:**
  - *Lab 4A — Protocol Records Without I/O:* Construct a `chore` driver record + request card, check `chore/fam_of` default vs. override, and build an `http/cfg_port` record to see the exact slots `http_foot` reads at startup.

---

### Act II — Writing & Testing Reactive Hands ("How Application Logic Lives in Shrine")
*Goal: Learn how to build, compose, and test real stateful reactive behavior purely in memory before touching a single actor or socket.*

#### Chapter 5: Testing Hands in Memory (`src/foil/stdlib/runtime/hand_test.foil`)
- **Narrative focus:**
  - Why you should never need to boot Eden to test application logic.
  - `hand_test` drives hands through `feet/run_guarded` — the **exact same guarded Phase 1 + isolated Phase 2 commit boundary** that Helm runs in production.
- **Inline Excerpts to Feature:**
  - `hand_test/boot`, `hand_test/seat`, `hand_test/apply`, `hand_test/fault_at` (the entire 86-line harness is short enough to understand completely!).
- **Live Foil Labs:**
  - *Lab 5A — Reactive Counter Hand End-to-End:* Boot a `hand_test/world` with a `/lib` `form` and a companion `weep_op`, seat a hand watching an input path via `crew`, write to the input path, and watch **Phase 2 `hear` fire automatically** and update the hand's derived state!
  - *Lab 5B — Phase 2 Fault Isolation in Action:* Seat a second hand whose `hear` deliberately calls `error`, commit a Phase 1 write to the watched path, and prove: (1) Phase 1 still succeeded and committed, (2) the healthy hand still updated, and (3) `hand_test/fault_at` captured the broken hand's error on `/sys/fault`!
  - *"Try changing this":* Add an outbox card emission (`['out 'timer 'ping]`) from the hand and inspect the materialized card under `/<self>/out/timer`.

#### Chapter 6: Flagship Case Study — Groundwire Verifier (`src/foil/gw_hand.foil`)
- **Narrative focus:**
  - Why recent Shrine work moved logic *out* of polling feet and *into* pure reactive hands (see `note/hand-reform.md`).
  - Dissecting `gw_hand` piece by piece:
    1. **Companion `/lib` `weep_op`s** (`op_accept_peer`, `op_set_stand`, `op_withdraw_peer`, `op_set_ready`) that protect shared Mesa records from clobbering unrelated slots (like Mesa's `/head` or `/host`/`/port`).
    2. **Typed hand state** (`gw_hand/state` at `/sys/state`: `pending` tickets + `seen` dedup cache).
    3. **Async I/O without sockets:** watching `/<self>/io/btc/tip` + `/<self>/io/mesa/*`, emitting `/<self>/out/btc` SPV proof queries, and handling replies via `hear`!
- **Inline Excerpts to Feature:**
  - `gw_hand/op_accept_peer` (first-contact upsert + `stale_life` & withdrawn-replay protection).
  - `gw_hand/op_set_stand` (slot-preserving merge + clearing `/barred` & `/cause` on `"ok"`).
  - `gw_hand/state` & the `hand/typed` wiring.
- **Live Foil Labs:**
  - *Lab 6A — Peer Lifecycle & Replay Protection:* Run `gw_hand/op_accept_peer` across 4 transitions: (1) first contact at `life=5`, (2) rotate to `life=6` preserving existing `/host` and `/port`, (3) reject downgrade to `life=4` (`'stale_life`), (4) withdraw via `op_withdraw_peer` and verify same-life replay `life=6` is also rejected (`'stale_life`)!
  - *Lab 6B — Stand Update Without Clobbering:* Run `gw_hand/op_set_stand` on a stand record that already has `/head`, `/barred`, and `/cause` — verify `"ok"` removes `/barred` and `/cause` while keeping `/head` intact!

---

### Act III — The Live Actor Runtime ("How State Becomes Live, Durable & Reloadable")
*Goal: Cross from pure functions into live actors, understand Helm's trust boundary, and see how durability and hot-reload work without risking corruption.*

#### Chapter 7: Helm — Single-Writer Actor Hub (`src/foil/stdlib/runtime/helm.foil`)
- **Narrative focus:**
  - Why Shrine has **one writer actor** (`helm`) instead of shared mutable state or per-service locks.
  - Capability scoping: bootstrap holds the full Helm handle; each foot only gets a scoped gateway tied to its `/<self>/io/<foot>` home and paired `/<self>/out/<foot>` outbox.
  - The 4-step admission gauntlet in `helm/commit_from`: (1) revision CAS check, (2) `feet/literal` pure-data check, (3) `feet/allowed_from` authority check, (4) `feet/execute_from` inside `Try`.
  - How `outbox_foot` gives every dumb-pipe foot deduplication, in-flight tracking, and atomic `foot_command/retire`.
- **Inline Excerpts to Feature:**
  - `foot_command` (the complete 5-variant wire contract between feet and Helm).
  - `helm/commit_from` (every security check in exact execution order + `Try` fault boundary).
  - `helm/out_path` & `helm/out_snapshot` (how `/<self>/io/<foot>` pairs automatically with `/<self>/out/<foot>`).
  - `helm/handle_reload` (the two-step `prepare` → `commit` swap inside `Try`, and why actor handles never cross Kelvin-8's `Try` boundary).
- **Live Foil Labs:**
  - *Lab 7A — Testing Helm's Admission Gate Live:* Call `helm/commit_from` directly on an in-memory namespace with: (1) a valid write (succeeds, advances revision), (2) a stale expected revision (rejected with `'revision_conflict`, state untouched), and (3) a payload containing a closure (rejected with `'executable_payload`, state untouched)!
  - *Lab 7B — Outbox Path Pairing:* Test `helm/out_path` on enrolled `/io/<foot>` paths vs. non-`/io` paths.

#### Chapter 8: Durable Persistence & Restart Reconnect (`src/foil/stdlib/runtime/eden_store.foil`)
- **Narrative focus:**
  - How persistence wraps Helm *decoratively* (`eden_store/access`) instead of polluting Helm's core loop.
  - Why `eden_store/handle` and `eden_store/deliver` compare `access..version(next)` against `access..version(state)` so read-only/rejected requests never trigger redundant disk saves, while every real state transition commits to disk **before** any reply leaves Helm.
  - What `eden_store/reconnect` cleans up on process restart (abandoned process-local HTTP request records `'r<N>` + port update).
- **Inline Excerpts to Feature:**
  - `eden_store/handle` & `eden_store/access` (the 15-line decorator pattern).
  - `eden_store/reconnect` (why abandoned HTTP requests are culled only if present, avoiding empty journal epochs).
- **Live Foil Lab:**
  - *Lab 8A — Persist-Before-Notify Wrapper:* Wrap `helm/local_access` with a spy commit function in `eden_store/access` and verify that a no-op/rejected commit does not fire `commit`, while an admitted write does; plus test `eden_store/http_request_name` on `'r0`, `'r42`, `'r`, and `'config`.

---

### Act IV — Dumb-Pipe I/O Feet ("How Shrine Talks to the Outside World")
*Goal: Understand the uniform dumb-pipe foot pattern — thin actors that translate between `/<self>/out/<foot>` + `/<self>/io/<foot>` and OS/network I/O without holding business logic.*

#### Chapter 9: Outbox-Driven Feet — Timers, Outbound HTTP & Bitcoin SPV
*(Covers `timer_foot.foil`, `http_out_foot.foil`, `btc_io_foot.foil` side by side so the shared pattern jumps off the page!)*
- **Narrative focus:**
  - The universal 4-step **Dumb-Pipe Outbox Pattern**:
    1. A pure hand writes a data-only card to `/out/<foot>/<tag>`.
    2. Helm materializes it at `/<self>/out/<foot>/<epoch>/<seq>` and pushes an outbox snapshot to the foot.
    3. The foot spawns an isolated worker actor to do the blocking I/O (sleep, HTTP fetch, Bitcoin SPV query).
    4. When done, the foot sends a single `foot_command/retire` that **atomically deletes the outbox card and writes the result** (via `poke` or `weep_op`) back to the hand's target path!
  - **Security highlight (`http_out_foot`):** Why hands only name a credential *alias* (`"openai"`) — real bearer tokens live strictly in the foot's startup actor closure and are checked against an `allow_prefix` URL guard before ever leaving the host.
- **Inline Excerpts to Feature:**
  - `timer_foot/parse_alarm` & `timer_foot/launch_new` (minimal ~40-line template for any outbox foot).
  - `http_out_foot/parse_cred` & `http_out_foot/find_cred` (host-held credentials + URL allow-prefix guard).
  - `btc_io_foot/parse_query` & `btc_io_foot/tip_card` (combining continuous tip mirroring at `/io/btc/tip` with request/reply queries on `/out/btc`).
- **Live Foil Labs:**
  - *Lab 9A — Outbound Credential Security Boundary:* Parse `"api=tok123@https://api.example.com/"` and test `http_out_foot/find_cred` against (1) an allowed URL, (2) a spoofed prefix URL, (3) an unknown credential name, and (4) an unauthenticated request (`""`).
  - *Lab 9B — Timer & SPV Card Codecs:* Build & parse both a timer alarm card (`timer_foot/parse_alarm` + `fire_card`) and a Bitcoin SPV header/tx query (`btc_io_foot/parse_query` + `tip_card`), including testing malformed cards that fail closed to `./none`.

#### Chapter 10: Inbound & Host-Facing Feet — Filesystem & Inbound HTTP
*(Covers `fs_foot.foil` and `http_foot.foil`)*
- **Narrative focus:**
  - How `fs_foot` separates *scanning bytes from disk* (untrusted I/O) from *compiling & publishing* (trusted compiler hand): `fs_foot/scan_config` deliberately strips publications, diagnostics, and code before returning data-only `fs_scan/request` payloads.
  - How `http_foot` handles both traditional request/response cards and mounted `http_foot/route` handlers + live SSE fanout streams (`http_foot/fanout`) without ever coupling to Eden.
- **Inline Excerpts to Feature:**
  - `fs_foot/read_scan` & `fs_foot/scan_config` (pure data boundary).
  - `http_foot/route`, `http_foot/plan`, & `http_driver/result` (how longest-prefix route matching works and how namespace response records map to HTTP status/headers/body).
- **Live Foil Lab:**
  - *Lab 10A — Route Matching & Response Encoding:* Register two overlapping routes (`"/app"` and `"/app/api"`) in `http_foot/config`, test longest-prefix matching via `http_foot/matches`, check duplicate-route rejection, and encode an `http_response` via `http_foot/encode` to inspect the raw HTTP/1.1 wire bytes!

---

### Act V — Compilation, Mounts & World Lifecycle ("How Code Enters and Boots a World")
*Goal: Demystify the entire path from source files on disk to a running, persistent, mount-enabled Shrine world (reflecting the cleaned-up architecture from `note/bootstrap-reform.md`).*

#### Chapter 11: Library Publication (`src/foil/stdlib/runtime/compiler.foil`)
- **Narrative focus:**
  - Why compiling code doesn't automatically mutate the namespace: every `/lib` definition carries its expected predecessor version (`prior`), and `compiler_publication/publish_with_docs` aborts the entire batch (`stale_publication`) if anything moved concurrently.
  - What `compiler_publication/build_record` is allowed to promote onto `/lib` records: `mold`, `form`, `op`, `weep_op`, `command_hand/grant`, docs (`lede`/`help`), and the pinned code artifact.
- **Inline Excerpts to Feature:**
  - `compiler_publication/build_record` (exact whitelist of executable/callable slots promoted to `/lib`).
  - `compiler_publication/publish_with_docs` (authority check + predecessor CAS).
- **Live Foil Lab:**
  - *Lab 11A — Predecessor Assignment:* Run `compiler_publication/assign_system` on sample `/sys` paths and inspect the pinned manifest structure.

#### Chapter 12: Live Source Mounts (`src/foil/stdlib/runtime/source_mount.foil`)
- **Narrative focus:**
  - Why **scan epoch** and **publication epoch** are separate clocks: if you save a syntax error in your editor, the scan epoch advances and displays the diagnostic, while `publication` stays on your last working build so live readers never see a broken app!
  - How `source_mount/seat_hands` reads declarative `"hands"` entries from `mount.json` and seats them automatically.
- **Inline Excerpts to Feature:**
  - `source_mount/status` (the 4-field state machine: `epoch`, `ready`, `message`, `publication`).
  - `source_mount/reconcile_one_with` (fingerprint comparison skipping no-op rebuilds vs. preserving last good build on compile failure).
  - `source_mount/hand_path` / `hand_crew` / `hand_seed` (declarative hand seating from `mount.json`).
- **Live Foil Lab:**
  - *Lab 12A — Mount Status & Declarative Hand Paths:* Build `source_mount/status` records for healthy vs. failed-compile states (seeing `epoch > publication`), and derive mount keys via `source_mount/mount_key`.

#### Chapter 13: Mount Convergence & World Lifecycle (`bootstrap.foil` & `eden.foil`)
- **Narrative focus:**
  - How **Bootstrap Reform** moved all mount orchestration out of untyped Reaver into typed Foil behind a narrow 8-field `bootstrap/compiler_port`.
  - The single 6-step `bootstrap/converge_mounts` pipeline shared identically by fresh boot and live core reload.
  - Fail-closed HTTP route assembly (`bootstrap/routes_declared`): mounts cannot silently hijack undeclared URLs or collide with another mount.
  - How `eden/converge`, `eden/world_root`, and `eden/start_host_with` keep saved worlds 100% free of host ports, scanner tokens, and API credentials so a world file can resume cleanly on any machine or port.
- **Inline Excerpts to Feature:**
  - `bootstrap/compiler_port` & `bootstrap/converge_mounts` (the complete typed convergence pipeline).
  - `bootstrap/routes_declared` (fail-closed route validation).
  - `eden/converge` (idempotent poke-if-exists / make-if-absent convergence in one commit).
  - `eden/world_root` & `eden/start_host_with` (credential-free persistence + unified boot/resume startup).
- **Live Foil Labs:**
  - *Lab 13A — Fail-Closed Route Guard:* Parse routes from a `mount.json` string with `bootstrap/manifest_routes`, then test `bootstrap/routes_declared` with (1) exact matching routes (passes), (2) an undeclared sneaky route (fails closed), and (3) duplicate routes (fails closed)!
  - *Lab 13B — Idempotent `eden/converge`:* Run `eden/converge` twice on a fresh namespace (adding a custom slot onto `/<self>/io/http` in between) and prove the second converge preserves the custom slot and produces zero unintended churn!

---

### Act VI — The Reaver Host Bridge & Live Reload ("What Lives Below Foil?")
*Goal: Understand the intentionally small Reaver layer that hosts Foil, compiles batches, connects the local launcher, and performs atomic zero-downtime core reloads.*

#### Chapter 14: Runtime ABI & Compiler Batching (`foil-abi.rvr` & `foil-publication.rvr`)
- **Narrative focus:**
  - Why Reaver never fabricates Foil type brands from path strings: `abi:box-pail` delegates to Foil's own `elab-pail-box` (with nominal-brand fallback for function-bearing records like `form` and `weep_op`).
  - How `foil-publication:prepare` freezes all source roots and expected predecessor `x`-cases *before* elaboration begins.
- **Inline Excerpts to Feature:**
  - `foil-abi.rvr:box-pail` (ground `elab-pail-box` + nominal brand fallback).
  - `foil-publication.rvr:prepare` & `definition-records` (source freeze, lore extraction, and `abi:box-pail` export).

#### Chapter 15: Host Startup, Control Wire & Atomic Live Core Reload (`eden.rvr`, `eden-wire.rvr`, `eden-reload.rvr`)
- **Narrative focus:**
  - How `eden.rvr` stages the Foil compiler, builds `bootstrap/compiler_port`, and produces a `PreparedWorld`.
  - Why admin actions (mount rescans & `@core` reloads) travel exclusively over the loopback `eden-wire.rvr` socket instead of HTTP.
  - Walking through `eden-reload.rvr:replace` step by step:
    1. Build an isolated candidate world against the live checkpoint (`ReloadBase`).
    2. Enforce ABI compatibility via `foil-reload:require-interface`.
    3. Pre-evaluate every enrolled foot's new binding and `/out` snapshot *inside `Try`* (returning only pure data — no actor handles cross Kelvin-8's `Try` boundary!).
    4. Atomically commit the new state and swap Helm + all running feet with fresh host credentials re-injected from launch config.
- **Inline Excerpts to Feature:**
  - `eden.rvr:MountSpec` / `CoreBuild` & `compiler_port` wiring.
  - `eden-wire.rvr:request` (loopback control envelope to Helm).
  - `eden-reload.rvr:replace` (interface gate, pure pre-evaluation inside `Try`, and atomic swap).

---

### End-to-End Traces (Interactive Cross-Module Walkthroughs)
Alongside the 6 Acts, a dedicated **Traces** section (or sub-view inside Reading Tour) lets you step through 3 full-stack flows with clickable jumps to every excerpt and live lab:
1. **Trace 1 — An External Event Round-Trip:** `http_foot` (TCP read) → `helm/commit_from` → `namespace` Phase 1 + Phase 2 `hear` → `/<self>/out/http_out` → `http_out_foot` (cred injection + HTTP call) → `foot_command/retire` → `http_foot` (HTTP response).
2. **Trace 2 — Anatomy of a Pure Reactive Hand:** `mount.json` (`hands`) → `source_mount/seat_hands` → `compiler.foil` (`/lib` `form` + `weep_op`) → `namespace` crew priming → `bowl.peek_x` + `/out` card → `hand_test` verification.
3. **Trace 3 — Boot, Persist, Resume & Live Reload:** `x/eden` → `eden.rvr` → `eden/converge` → `bootstrap/converge_mounts` → `eden/world_root` (`Save`) → `eden-wire.rvr` (`@core`) → `eden-reload.rvr:replace` → `helm/handle_reload`.

### Appendix — How This Lore Workbench Works (`lore.foil`, `lore_workbench.foil`, `lore-cli.rvr`)
- Kept cleanly separated at the bottom of the tour as an optional "Meta / How the Docs Verify Themselves" appendix, with its live `parse_live_foil_lore` playground.

---

## 3. Workbench UX Upgrades to Support This Depth

To make this comfortable to read *without* a separate editor open:
1. **Two-Column Tour Layout:**
   - **Left sticky Table of Contents (Acts I–VI + Traces + Appendix)** showing reading progress / checkmarks as you run labs.
   - **Main Reading Pane** focused on **one Chapter (or Act) at a time** (with Previous / Next chapter buttons), instead of dumping all 25 steps into one giant scroll wall!
2. **Richer Lab Cards:**
   - Each Lab displays a short **explanation**, a **code editor** (`Cmd/Ctrl+Enter`), a **"Try changing this:"** hint pill, and **human-friendly output** (clean Foil types without raw `/foil-module47/` internal prefixes — let's strip internal module-hash prefixes in `lore-cli.rvr` when formatting types so users see `[nat nat str]` instead of `[/foil-module47/nat /foil-module47/nat /foil-module47/str]`!!).
3. **Annotated Excerpt Callouts:**
   - Excerpts highlight key lines with subtle inline annotations explaining *why* that line is there, plus one-click **"Open Full File at L..."** in the slide-over viewer.
4. **CI-Verified Tour Examples:**
   - Add a test step (in `lore-cli.rvr` / Reaver test suite) that **evaluates every single `@example` in the codebase** and fails if any example fails to elaborate or throws at runtime — guaranteeing the interactive Reading Tour can never rot!

---

## 4. Minimal Code-Bound Lore Directive Additions

Everything stays 100% inside the `.foil` and `.rvr` source comments (no separate out-of-sync docs):

| Directive | Purpose |
|---|---|
| `@act <num> — <title>` | Groups components into Acts I–VI (or `appendix`) in the Reading Tour TOC |
| `@guide` (multi-line) | Deeper 1–2 paragraph walkthrough prose for the Reading Tour (while `@summary` stays crisp for the System Map & Agent Context) |
| `@example <id> — <description>` | Caption on the header line + indented multi-line Foil code below (optional `@try <hint>` line for "Try changing this:" prompts) |
| `@entry <label>` (existing) | Continues auto-extracting the real declaration excerpt + line numbers |

---

## 5. Open Questions Before We Build

1. **Pacing & Scope:** Does this 6-Act + 3-Trace + Appendix structure hit the right depth, or are there specific areas you want expanded (e.g., Grove/Goo/Explorer mounts, Mesa networking, or Bitcoin SPV internals) or trimmed?
2. **Chapter-by-Chapter vs. Continuous Scroll:** Would you prefer the Reading Tour to show **one Act/Chapter at a time** with a left sidebar TOC + Prev/Next navigation (book-style), or a collapsible accordion?
3. **Output Formatting:** In `lore-cli.rvr`, should we clean up `/foil-module47/nat` → `nat` and pretty-print Foil values (e.g. `(* 10 20 "keep")` / `./some(...)` / `./ok(...)`) so live lab outputs are immediately readable to newcomers?
4. **CI Gate on `@example`s:** Should `./x/test` automatically run and assert every `@example` succeeds (just like doctests) so examples never break on future refactors?
