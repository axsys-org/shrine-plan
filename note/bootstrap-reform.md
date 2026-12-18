# Bootstrap Reform: One Unified, Typed Lifecycle for Eden

## 1. Motivation: Why Bootstrap Keeps Generating Bugs

Eden's bootstrap pipeline grew organically as Shrine gained saved worlds (`--world`), shared system libraries (`staged_library`), mount hot-reload (`source_mount`), Grove drafts (`grove_draft`), live core reload (`--wire-port`), terminal/REPL modes, and dumb-pipe core feet (`http_out_foot`, `timer_foot`).

Today, starting or updating a world crosses **four implementation layers** and **four distinct codepaths**:

- **Layer 1 — Python supervisor** ([x/eden](../x/eden), [x/eden_mounts.py](../x/eden_mounts.py), [x/eden_world.py](../x/eden_world.py), [x/eden_runtime.py](../x/eden_runtime.py)): Nix re-exec, snapshot staging, `world.json` + `.eden-checkpoint` recovery, `ScanBridge` HTTP server, `MountSpec` positional wire serialization, Reaver REPL script codegen (`runtime_literal`), `out.log` regex scraping, MCP `/agent/launcher/world` announcement, and external `--hand` processes.
- **Layer 2 — Untyped Reaver orchestrator** ([foil-bootstrap.rvr](../src/reaver/foil-bootstrap.rvr), [eden.rvr](../src/reaver/eden.rvr), [eden-reload.rvr](../src/reaver/eden-reload.rvr), [foil-publication.rvr](../src/reaver/foil-publication.rvr)): compiles `/sys` and core Foil, crosses the Reaver↔Foil ABI boundary with dozens of dynamic `abi:constructor` / `driver:get-perc` calls, loops over `MountSpec` rows, installs the compiler hand twice, runs mount hooks, builds HTTP route tables, and dispatches live core reloads.
- **Layer 3 — Data-only seeds** (`namespace/eden.seed.rex`, `namespace/stdlib.seed.rex`, `namespace/graph.seed.rex`): static seed records loaded only on fresh boot.
- **Layer 4 — Foil runtime** ([eden.foil](../src/foil/stdlib/runtime/eden.foil), [source_mount.foil](../src/foil/stdlib/runtime/source_mount.foil), [helm.foil](../src/foil/stdlib/runtime/helm.foil), [compiler.foil](../src/foil/stdlib/runtime/compiler.foil)): `eden/boot`, `eden/refresh`, `eden/serve_saved`, `eden/resume`, Helm actor loop, and core feet.

### The Current 3-Lifecycle (+ 2-Topology) Matrix

| Behavior | Fresh Boot (`prior = 0`) | Saved-World Resume (`eden/resume`) | Live Core Reload (`prior = ReloadBase`) |
| --- | --- | --- | --- |
| Runs Reaver `eden:prepare`? | Yes | **No** (skipped completely) | Yes |
| Core setup function | `eden/boot` (loads `.seed.rex`) | None (uses saved state & closures) | `eden/refresh` (pokes `/kook/*`, backfills `/io/*`) |
| Publication topology | `staged_library` (`/sys/lib/*`) by default | Frozen from initial boot | Forced `build-system` (`library = False`, `/<self>/lib/*`) |
| Compiler hand during mount scan | Installed at line 331, **re-installed** at line 398 | Already in saved namespace | Culled, dummy `""` snapshot written, manual `reconcile_one`, installed at line 398 |
| Mount `activate` hooks | Runs | Skipped | Skipped |
| Mount `seat_hands` + `install` | Runs | Only if `scan_mounts` sees disk edits | Runs |
| Foot startup / hot-swap | `serve_keeping_creds` (`fs`, `http`, `http_out`, `timer`) | Saved `serve_keeping_creds` closure | `eden-reload.rvr` hardcodes `foot-reload` for **`fs` and `http` only** |

### Seven Recurring Bug Magnets

1. **Three-way drift between `eden/boot`, `eden/refresh`, and `eden/resume`.**
   Every change to core setup (like adding `/io/http_out` and `/io/timer`) must be mirrored across `eden/boot` ([eden.foil:36-72](../src/foil/stdlib/runtime/eden.foil#L36-L72)) and `eden/refresh` ([eden.foil:74-96](../src/foil/stdlib/runtime/eden.foil#L74-L96)), while resumed worlds bypass both completely and continue running the old `serve_keeping_creds` and `compiler` hand closures baked into their `Save`d continuation.
2. **Untyped Reaver ↔ Foil ABI surface.**
   [eden.rvr](../src/reaver/eden.rvr) constructs Foil values and invokes Foil entrypoints dynamically across ~40 string-keyed `driver:get-perc` / `abi:constructor` calls, while [x/eden_mounts.py](../x/eden_mounts.py) serializes `MountSpec` as an unbranded 16-field positional row. Subtle mismatches—like boxing standalone nominal records with `nt:pail-key` instead of Foil 1.0's content-addressed pail brand (`fc:compile-runtime-brand`) in [foil-publication.rvr](../src/reaver/foil-publication.rvr)—fail silently or only at runtime.
3. **Two-pass compiler hand & `library` vs `world` topology split.**
   Fresh boot installs the compiler hand before mount scan and re-installs it after activation/drafts ([eden.rvr:331,398](../src/reaver/eden.rvr#L331-L398)); reload culls it and fakes an empty snapshot (`[""]`) at [eden.rvr:339-344](../src/reaver/eden.rvr#L339-L344) to defeat snapshot reuse. Meanwhile, `--wire-port` forces `library = False` ([x/eden:182](../x/eden#L182)), causing dev/wire sessions and normal/CI boots to compile into different namespace layouts (`/sys/lib/*` vs `/<self>/lib/*`).
4. **Incomplete foot lifecycle on live core reload.**
   [eden-reload.rvr:67-74](../src/reaver/eden-reload.rvr#L67-L74) hardcodes a two-branch `cond` that only sends `foot-reload` to `/io/fs` and `/io/http`. Other enrolled feet (`http_out_foot`, `timer_foot`, mount feet) keep running stale actor closures across core reloads, and a newly added core foot backfilled by `eden/refresh` is never spawned.
5. **Ephemeral host wiring & credentials near the `Save` boundary.**
   Because `eden:prepare` constructs closures that survive into `Save`, it must manually strip `host-arguments` at [eden.rvr:149](../src/reaver/eden.rvr#L149) and re-attach them at [eden.rvr:419](../src/reaver/eden.rvr#L419), pin/ice every compiler artifact to avoid gigabyte snapshots, and use `SeqHost` at [eden.rvr:428](../src/reaver/eden.rvr#L428) around the `helm` actor capability wormhole. `eden/resume` also bakes `http_foot`'s route closure and `eden/startup` into the saved root, so `--port` passed on resume ([x/eden:274](../x/eden#L274)) is silently ignored.
6. **Kernel index schema migrations.**
   Resumed worlds carry persisted `sov` + `idx` structures without re-running `eden/boot`. Any change to observer filing rules requires remembering to bump `idx/deps/edition` so saved worlds automatically refile.
7. **Fragile launcher IPC.**
   [x/eden](../x/eden) passes boot config by code-generating a Reaver REPL script onto `stdin`, determines readiness by regex-matching `out.log` for `"HTTP foot listening"` and `("EDEN-LAUNCH-RETURNED" (0 1))` ([x/eden_runtime.py:35-46](../x/eden_runtime.py#L35-L46)), and coordinates first-boot promotion via `.eden-checkpoint` polling ([x/eden_world.py:47-55](../x/eden_world.py#L47-L55)).

---

### Non-Negotiable Invariants

Any replacement bootstrap architecture MUST preserve Shrine's core invariants:

1. **Reaver remains the Foil/Grove compiler host** until Foil self-hosts.
2. **Zero host secrets or OS handles in `Save`.** Credentials, scanner tokens, TCP ports, and actor handles are process-local and injected fresh on every launch.
3. **Authority boundaries stay strict.** `/sys` is immutable and trusted; `/<self>/lib` and `/<self>/compiler` are writable only by trusted publication capabilities; feet communicate exclusively via data-only Helm gateways (`feet/literal`).
4. **One-time application data vs. idempotent code/wiring.** Seed data and user records are never clobbered on restart or reload; executable bindings (`/lib/*`, `/kook/*`, `/hands/*`, routes, core feet) converge idempotently to the current release.
5. **Atomic candidate validation on reload.** No running foot or committed snapshot observes a partially compiled or failing core/mount reload.

---

## 2. Target Architecture: 4 Clean Layers, 1 Lifecycle

The core simplification is to **separate persistent namespace convergence from ephemeral host startup**, move all orchestration into **typed Foil**, and make **Fresh Boot**, **Saved-World Resume**, and **Live Core Reload** execute the **same convergence and host-startup pipelines**.

```
┌──────────────────────────────────────────────────────────────────────────┐
│ Layer 1 — Host Supervisor (x/eden, thin Python)                          │
│   Nix env · world.lock · ScanBridge · .eden-launch.json · status stream  │
└───────────────────────────────────┬──────────────────────────────────────┘
                                    │ spawns Wisp with (snap, launch.json)
┌───────────────────────────────────▼──────────────────────────────────────┐
│ Layer 2 — Compiler Bridge (minimal Reaver, ~150 LOC)                     │
│   Builds/loads /sys + core Foil; constructs a tiny typed CompilerPort    │
│   (compile_core, compile_mount, compile_draft, inspector, evaluator).    │
│   Zero mount orchestration, zero hook dispatch, zero Save calls.         │
└───────────────────────────────────┬──────────────────────────────────────┘
                                    │ invokes ONE Foil entrypoint:
                                    │   bootstrap/launch(compiler, prior, env)
┌───────────────────────────────────▼──────────────────────────────────────┐
│ Layer 3 — Pure Namespace Convergence (Foil: stdlib/runtime/bootstrap)    │
│   1. ensure_core(system, prior_ns, seeds) -> ns                          │
│        [apply seeds iff prior = none] + core/converge(ns)                │
│   2. converge_mounts(manifests, scan_reader, force?, ns) -> ns           │
│        register -> scan -> compile/publish -> seat_hands                 │
│        -> activate (iff status/activated != true) -> install             │
│        -> bind compiler hand ONCE (dynamic watch-inputs)                 │
└───────────────────────────────────┬──────────────────────────────────────┘
                                    │ yields pure Namespace (zero host refs)
┌───────────────────────────────────▼──────────────────────────────────────┐
│ Layer 4 — Host Runtime Startup (Foil: stdlib/runtime/host)               │
│   1. Save(world/resume(core_pin, compiler_port, ns)) -> emit checkpoint  │
│   2. Derive HTTP routes & mount services live from ns                    │
│   3. Spawn Helm; enroll core_feet[] from ONE declarative table           │
│   4. Start any legacy mount feet with fresh host_env.creds               │
│   5. Emit "ready" on status channel; wait on stdin EOF                   │
└──────────────────────────────────────────────────────────────────────────┘
```

### How All 3 Paths Collapse Into One

| Path | Layer 3 (Convergence) | Layer 4 (Host Runtime) |
| --- | --- | --- |
| **Fresh Boot** | `ensure_core(none)` (applies seeds + `core/converge`) -> `converge_mounts(force=false)` | `Save` -> `start_host(ns, env)` |
| **Saved-World Resume** | *Skipped* (state already converged in `snap`) | Saved `world/resume` parses fresh `env` -> calls **exact same `start_host(ns, env)`** -> pushes async `scan_mounts` through Helm |
| **Live Core Reload** | `ensure_core(some(ns))` (`core/converge` only) -> `converge_mounts(force=true)` | Validates candidate -> `Save` -> reconciles running actors against **exact same `core_feet[]` table** (reloads existing + spawns new) |

---

## 3. Pillar 1: Clean `Save` Boundary — Separate *World State* from *Host Env*

### The Problem Today

[`eden/keeper`](file:///Users/test/.gemini/antigravity/worktrees/reaver/prefer_feet_over_hands/src/foil/stdlib/runtime/eden.foil#L287-L295) currently saves:

```foil
Save (pin (eden/resume ports entry setup boot state))
```

Because `entry` (`http_foot/run_with config`), `boot` (`eden/startup`), and `eden/resume` itself are captured in the saved root:
- A resumed world cannot pick up an updated HTTP port, updated route wiring, or newly added core feet.
- `eden.rvr` must manually scrub `host-arguments` before preparing closures so credentials never leak into `snap/`.

### The Reform

1. **Minimal saved root.**
   `Save` captures **only** persistent, host-independent values:
   ```foil
   + world_root
     @ core=pin[compiled_core]
       compiler=pin[compiler_port]
       state=namespace
   ```
   The saved continuation is simply:
   ```foil
   Save (pin (host/resume core compiler state))
   ```
   where `host/resume` takes a single argument: the path/text of the fresh launch JSON (or `[launch_json]`).

2. **Typed `host_env` parsed fresh on every launch.**
   Every launch—fresh or resumed—parses a single typed record from `.eden-launch.json`:
   ```foil
   + host_env
     @ scan_port=nat
       scan_token=str
       http_port=nat
       compiler_tier=str
       checkpoint_token=str
       status_path=str
       host_args=row[{* name=str args=row[str]}]
       terminal=maybe[terminal_env]
   ```
   `host_env` is **never** passed into Layer 3 (`bootstrap/converge`) or stored in `namespace` or `Save`. Layer 3 only receives a pure `scan_reader` function for the initial scan and never sees credentials, ports, or status files.

3. **Derive runtime wiring from `namespace` in `start_host`.**
   - `http_foot` reads its listen port from `host_env.http_port` (falling back to `/<self>/io/http` if `0`), and builds its route table from the live mount manifests/snapshots in `namespace` (allowing route updates on mount rescan without restarting Eden).
   - `core_feet` are discovered by inspecting `/<self>/io/*` in `namespace` against the current core's `core_feet[]` table.
   - `mount` services are resolved from each mount's stored manifest + `/<self>/lib/*` (or image pins) in `namespace`, receiving their fresh `host_env.host_args` only at actor spawn time.

---

## 4. Pillar 2: Idempotent Convergence (`core/converge` & `converge_mounts`)

Now that `writ/weep` (idempotent upsert) and declarative `seat_hands` are in place from [hand-reform.md](hand-reform.md), fresh boot and reload do not need separate namespace-mutation codepaths.

### 4.1 Collapse `eden/boot` and `eden/refresh` into `core/converge`

```foil
+ ensure_core
  \ self=iota system=pin[system_publication] local=sov
    seeds=row[{* path myth}] prior=maybe[namespace]
  ^ either[bootstrap_err namespace]
  = base
    ? prior
      > {./some ns=_} (./ok ns)
      > ./none        (apply_seeds self system local seeds)
  base.bind(\ ns=_ core/converge ns)
```

`core/converge(ns)` runs identically on fresh boot and live core reload in **one admitted `namespace/step`**:
1. Upserts every core `/<self>/kook/<name>` behavior (`pact`, `hserve`, `fs`, `ward`, `fresh`, `command`) using `weep` (creates if absent, updates `bond/form` in place if present, preserves all other slots).
2. Ensures core `/<self>/io/{fs, http, http_out, timer}` bindings exist using create-if-absent `weep` (never clobbering existing state or config).
3. Installs/refreshes `compiler_services` (`inspector`, `evaluator`).

There is no longer an `eden/refresh` function that can drift from `eden/boot`.

### 4.2 Unify Mount Preparation (`converge_mounts`)

Eliminate the three reload hacks currently in [eden.rvr:322-398](../src/reaver/eden.rvr#L322-L398):
- **Kill the fake `""` snapshot hack** ([eden.rvr:339-344](../src/reaver/eden.rvr#L339-L344)): give `source_mount/reconcile_one` an explicit `force_republish: bool` parameter (`false` on fresh/hot-reload, `true` on core reload).
- **Kill the `If (Nil prior)` activation check** ([eden.rvr:366](../src/reaver/eden.rvr#L366)): record an explicit `status/activated = true` slot on `/<self>/io/fs/<mount>` after a mount's `activate` hook succeeds.
  - Fresh boot activates every mount once.
  - Core reload skips already-activated mounts automatically.
  - Adding a new mount to an existing `--world` activates that new mount cleanly on boot without re-activating existing ones.
- **Kill the two-pass compiler hand install** ([eden.rvr:331,398](../src/reaver/eden.rvr#L331-L398)):
  - During `converge_mounts`, run `source_mount/register` -> `source_mount/scan` -> `source_mount/reconcile_one(force)` -> `source_mount/seat_hands` -> `activate` (if unactivated) -> `install` directly as one deterministic pipeline (reusing the exact same `reconcile_one` function the compiler hand calls at runtime).
  - Make `grove_draft`'s `watch-inputs` resolve registered draft roots dynamically from the namespace instead of baking them in at install time.
  - Install the `compiler` publication hand **once**, cleanly at the end of `converge_mounts` (automatically replacing any prior compiler hand via `publication_hand/install` without a separate pre-cull step).

---

## 5. Pillar 3: Invert Control — Foil Orchestrates Foil Behind `CompilerPort`

### The Problem Today

[eden.rvr](../src/reaver/eden.rvr) is 442 lines of untyped Reaver performing high-level application orchestration (parsing `MountSpec`, validating routes, running `seat_hands`, calling `activate`/`install`/`http`/`start` hooks, reconciling drafts). Every Foil type it touches must be manually looked up by string path via `abi:constructor` / `driver:get-perc`, bypassing Foil's type checker.

### The Reform

Shrink Reaver's bootstrap role to a **pure, narrow `CompilerPort` record** passed into Foil:

```foil
+ compiler_port
  @ compile_core={\ namespace row[image_pin] ^ either[str core_bundle]}
    compile_mount={\ mount_compile_req ^ either[str mount_bundle]}
    compile_draft={\ draft_compile_req ^ either[str draft_bundle]}
    inspector=compiler_services/inspector
    evaluator=compiler_services/evaluator
```

Everything above compilation moves into typed Foil (`src/foil/stdlib/runtime/bootstrap.foil`):
- **Manifest parsing in Foil:** `bootstrap.foil` parses each mount's `mount.json` directly using `stdlib/json` (which `source_mount.foil` already does for `hands` and `assets`!). This completely eliminates the 16-field positional `MountSpec` wire contract between `x/eden_mounts.py` and `eden.rvr`.
- **Typed hook dispatch & route validation:** Hook resolution, `seat_hands`, `activate`, `install`, `http` route validation, and `eden-reload` candidate assembly are all type-checked by Foil at compile time.
- **Single audited ABI seam:** The entire Reaver↔Foil ABI boundary is isolated to [foil-publication.rvr](../src/reaver/foil-publication.rvr) + [foil-abi.rvr](../src/reaver/foil-abi.rvr) + the 5 fields of `compiler_port`, covered directly by end-to-end Reaver→Foil publication tests (like the ones added in `foil-publication-tests.rvr`).

---

## 6. Pillar 4: One Publication Topology (`staged_library` + Local Shadowing)

### The Problem Today

Today, `x/eden` switches between two fundamentally different publication topologies ([x/eden:182](../x/eden#L182)):
- **Default (`library = True`):** `foil-bootstrap:build-library` compiles all world-independent modules (including `stdlib/runtime`) into `/sys/lib/*`.
- **Wire / dev mode (`--wire-port` or `EDEN_LIBRARY=world`):** `foil-bootstrap:build-system` publishes only `sys/{slots,types,shrine}` into `/sys/*` and compiles `stdlib/runtime` locally into `/<self>/lib/*`, because `/sys` is immutable and live core reload needs to republish core modules.

Having two topologies means tests running under `library = True` do not exercise the `--wire-port` layout and vice versa, and `foil-bootstrap.rvr` carries conditional branches (`If (library? build) ...`) throughout `build-local`.

### The Reform

Keep the staging and precedence model uniform while respecting Foil 1.0's nominal type identity invariant (a type's identity is tied to its canonical authority path, so a `/sys/lib` type cannot silently change authority to `/<self>/lib` across a live reload):

1. **Both modes use pre-staged, content-addressed cached templates:**
   - Default worlds (`staged_library`) stage `/sys/lib/*` once via `stage_library`.
   - Reloadable worlds (`--wire-port` / `EDEN_LIBRARY=world`) stage `build-system` (`staged_system`) once via `stage_system` into `.check/template-system-<hash>`, so `--wire-port` starts from a pre-staged binding identically to `staged_library` without recompiling `build-system` from scratch.
2. **Consistent local-over-library precedence:** `core-images` in `eden.rvr` always merges `local-images` *ahead* of `bootstrap:system-images`, matching mount resolution (`eden.rvr:179`).
3. **Fail closed on immutable library edits:** If `@core` live reload is ever invoked against a `staged_library` world whose `/sys/lib/*` source changed on disk, `rebuild-core` explicitly errors (`core-reload-immutable-library`) instead of silently skipping recompilation.

---

## 7. Pillar 5: Declarative `core_feet[]` Table & Structured Launcher Protocol

### 7.1 One Declarative `core_feet[]` Table for Boot, Resume, and Reload

Replace the duplicated foot-enrollment logic in [`eden/serve_keeping_creds`](file:///Users/test/.gemini/antigravity/worktrees/reaver/prefer_feet_over_hands/src/foil/stdlib/runtime/eden.foil#L124-L163) and the hardcoded two-foot `cond` in [`eden-reload.rvr:67-74`](file:///Users/test/.gemini/antigravity/worktrees/reaver/prefer_feet_over_hands/src/reaver/eden-reload.rvr#L67-L74) with a single table in Foil:

```foil
+ core_foot_spec
  @ name=iota
    pax={\ iota ^ path}
    scanner=bool
    start={\ host_env namespace ^ {\ feet/init nat ^ nat}}
    reload=maybe[{\ host_env namespace ^ {\ any ^ nat}}]

+ core_feet
  ^ row[core_foot_spec]
  [ core_foot_spec('fs       (\ s [s 'io 'fs])       ./true  fs_start       ./some(fs_reload))
    core_foot_spec('http     (\ s [s 'io 'http])     ./false http_start     ./some(http_reload))
    core_foot_spec('http_out (\ s [s 'io 'http_out]) ./false http_out_start ./some(http_out_reload))
    core_foot_spec('timer    (\ s [s 'io 'timer])    ./false timer_start    ./some(timer_reload)) ]
```

- **`start_host` (Fresh & Resume):** iterates `core_feet`; for every entry whose `/<self>/io/<name>` binding exists in `namespace`, enrolls it via `helm/startup/register` (or `register_scan`).
- **Live Core Reload:** iterates the **exact same `core_feet` table** against Helm's live `roster`:
  - Already enrolled -> sends `foot-reload` with the candidate's `reload` continuation.
  - Newly present in `namespace` (e.g., a new core dumb-pipe foot added in a reload) -> enrolls and spawns it automatically!
  - Also passes updated `out` snapshots alongside `binding` snapshots (fixing the fact that [eden-reload.rvr:54-58](../src/reaver/eden-reload.rvr#L54-L58) currently only recomputes `binding` and not `out`!).

### 7.2 Thin `x/eden` & Structured Lifecycle Protocol

Replace `runtime_literal` Reaver codegen, `out.log` regex scraping, and `.eden-checkpoint` file polling with two clean contracts:

1. **Launch config file (`.eden-launch.json`)**:
   `x/eden` writes one JSON file containing `{node, port, scan_port, scan_token, compiler, checkpoint_token, status_path, mounts: [{name, folder, host_args}], terminal}` and invokes Wisp with a static 5-line boot script (fresh) or `wisp snap root _ .eden-launch.json` (resume). No string-interpolated Reaver codegen.
2. **NDJSON status channel (`status_path`)**:
   Wisp appends explicit structured events as it crosses each milestone:
   - `{"event": "compiled"}`
   - `{"event": "checkpointed", "attempt": "<token>"}` (replaces `.eden-checkpoint` polling)
   - `{"event": "listening", "port": 8130}`
   - `{"event": "ready"}` (after all core feet + mount services + resume scan are wired)
   - `{"event": "error", "stage": "...", "message": "..."}`
   `x/eden` tails `status_path` instead of regex-matching `out.log`, giving instant, unambiguous failure diagnostics and removing brittle startup timeouts.

---

## 8. Invariants & Compatibility Checklist

| Invariant | How the new architecture guarantees it |
| --- | --- |
| **No secrets in `Save`** | `host_env` (credentials, `scan_token`, `checkpoint_token`) is never passed to Layer 3 (`bootstrap/converge`) and never captured by `world_root` or `compiler_port`. |
| **Atomic live reload** | Candidate `ensure_core` + `converge_mounts` + `core_feet` binding/outbox pre-reads all run inside `Try` + `DeepSeq` before `commit` sends a single message or calls `Save`. |
| **No stale-code leaks on resume** | Saved `world_root` stores only `(core, compiler, state)`; routes, `core_feet`, and `host_env` are re-derived on every launch. |
| **Fail-closed HTTP routes** | Route validation against each mount's declared `routes` in `mount.json` stays enforced inside Foil `host/build_http_config` before `http_foot` binds. |
| **Backward compatibility with existing `--world` dirs** | Existing saved worlds carrying old `eden/resume` closures continue to boot untouched because `x/eden` still invokes `wisp snap root _`; only worlds saved after Pillar 1 adopt the new `world_root` format (or an explicit one-shot reload migrates them). |
| **Pin / `Ice` hygiene** | `core` and `compiler_port` remain `Pin`ned and `Ice`d once at creation so `Save` only writes hashes, never copies compiler caches. |

---

## 9. Incremental Migration Plan

Each phase is self-contained, testable on its own, and retires a specific bug class without requiring a flag-day rewrite:

### Phase 1 — Unify `core/converge`, `core_feet[]`, and `converge_mounts` *(highest immediate payoff)*
- **Files:** [eden.foil](../src/foil/stdlib/runtime/eden.foil), [source_mount.foil](../src/foil/stdlib/runtime/source_mount.foil), [eden.rvr](../src/reaver/eden.rvr), [eden-reload.rvr](../src/reaver/eden-reload.rvr), [http_out_foot.foil](../src/foil/stdlib/runtime/http_out_foot.foil), [timer_foot.foil](../src/foil/stdlib/runtime/timer_foot.foil).
- **Changes:**
  - Collapse `eden/boot` + `eden/refresh` into `apply_seeds` + idempotent `core/converge` (using `weep`).
  - Add `status/activated` marker on `/<self>/io/fs/<mount>` and `force_republish: bool` to `source_mount/reconcile_one`; remove the fake `""` snapshot hack and two-pass compiler-hand install (make `grove_draft/dependencies` dynamic).
  - Introduce the shared `core_feet[]` table and add `continue` entrypoints to `http_out_foot` and `timer_foot`; update `eden-reload.rvr` to iterate `core_feet[]` (reloading existing feet, spawning new ones, and computing updated `out` snapshots).
- **Verification:** Fresh boot, `--world` resume, live `--wire-port` core reload with `http_out_foot` + `timer_foot` active, and adding a new mount to an existing world.

### Phase 2 — Clean `Save` Boundary (`world_root` + fresh `host_env`)
- **Files:** [eden.foil](../src/foil/stdlib/runtime/eden.foil), [http_foot.foil](../src/foil/stdlib/runtime/http_foot.foil), [eden.rvr](../src/reaver/eden.rvr).
- **Changes:**
  - Stop baking `http_foot` route config and `eden/startup` into `Save`; derive them from `namespace` in `start_host(ns, host_env)`.
  - Pass `host_env` cleanly to `start_host` on both fresh boot and `world/resume`, allowing `--port` overrides and hot route updates on mount rescan.
  - Verify snapshot size and confirm zero `host_args` appear in saved closures.

### Phase 3 — Unify `staged_library` with `--wire-port` Live Core Reload
- **Files:** [x/eden](../x/eden), [foil-bootstrap.rvr](../src/reaver/foil-bootstrap.rvr), [eden.rvr](../src/reaver/eden.rvr), [foil-incremental.rvr](../src/reaver/foil-incremental.rvr).
- **Changes:**
  - Allow `rebuild-core` to compile dirty core modules into `/<self>/lib/*` shadowing `/sys/lib/*` while keeping `/sys` immutable.
  - Remove the `args.wire_port is None` switch in [x/eden:182](../x/eden#L182) so `--wire-port` uses `staged_library` identically to normal boots.
- **Verification:** Run live core-reload integration tests against a `staged_library`-booted world.

### Phase 4 — Move Orchestration into Foil (`bootstrap.foil`) Behind `CompilerPort`
- **Files:** new `src/foil/stdlib/runtime/bootstrap.foil`, [eden.rvr](../src/reaver/eden.rvr), [x/eden_mounts.py](../x/eden_mounts.py).
- **Changes:**
  - Define `CompilerPort` in Foil and expose the 5-method bridge from a minimal `eden.rvr` (~150 LOC).
  - Move mount manifest parsing, dependency ordering, `converge_mounts`, hook dispatch, and route validation into typed Foil.
  - Retire the positional `MountSpec` wire row in `x/eden_mounts.py`.

### Phase 5 — `.eden-launch.json` & Structured Readiness Stream
- **Files:** [x/eden](../x/eden), [x/eden_runtime.py](../x/eden_runtime.py), [x/eden_world.py](../x/eden_world.py), `src/foil/stdlib/runtime/host.foil`.
- **Changes:**
  - Replace `runtime_literal` Reaver script codegen with `.eden-launch.json`.
  - Emit NDJSON lifecycle events (`checkpointed`, `listening`, `ready`, `error`) from Foil and replace `out.log` regex scraping and `.eden-checkpoint` polling in Python.
