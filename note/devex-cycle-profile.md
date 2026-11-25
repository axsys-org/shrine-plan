# Devex cycle profile — 2026-11-25

Phase-level follow-up: [core reload timings](devex-reload-phases.md).

Measured on `lf/perf-2` commit `e34c1f14a9e5e342aa3f32470a907d244df6d43a`,
in the separate `codex/devex-cycle-profile` worktree. The source checkout's
uncommitted changes were not copied. The only implementation added here is
[x/profile-devex](../x/profile-devex); runtime code is unchanged.

## Findings

Core replacement is the largest repeated wait: **32.6 s median** with unchanged
core sources, and **32.3 s** for a core value edit. A mount comment reload is
**1.38 s median**. These are different operations: core reload republishes the
kernel and selected mounts; mount reload targets the selected mount and consumers.
The unchanged-core samples follow mount comment reloads, so they are not a
measurement of a completely unchanged source tree.

Cold HTTP startup is **35.4 s**, of which the launcher's library stage is
**32.44 s**, module staging **1.65 s**, and the remaining work approximately
**1.32 s**. With that library cached, a fresh HTTP world starts in **1.25 s**.
A saved world resumes in **0.435 s**; a write made before shutdown was verified
after resume. Live editor mode uses its local-kernel path instead of the shared
library: **29.95 s** to HTTP readiness, then **1.47 s** to editor readiness.

For the small editor fixture, a leaf edit takes **2.735 s**: median compile
execution **1.279 s**, lint execution **1.461 s**, and source scanning **4.8 ms**.
An unchanged compile still takes **0.673 s**. Error feedback takes **3.362 s**,
including **2.093 s** of lint execution. Child medians need not sum to the parent
median. Scanning is a small fraction of these waits.

## Measurements

All durations are wall time. The table shows actual sample counts and observed
ranges, not tail-latency estimates. One-shot cold starts and core edits have n=1.

| Event | n | Median | Range |
|---|---:|---:|---:|
| Compiler staging, empty checkout cache | 2 | 4.021 s | 3.870 s–4.172 s |
| Compiler cache check | 6 | 4.53 ms | 4.38 ms–5.09 ms |
| Editor process ready | 1 | 1.305 s | 1.305 s–1.305 s |
| First compile + lint, small fixture | 1 | 3.563 s | 3.563 s–3.563 s |
| Unchanged compile + lint | 3 | 0.673 s | 0.630 s–0.746 s |
| Leaf edit → compile + lint | 3 | 2.735 s | 2.705 s–2.908 s |
| Dependency edit → evaluated new value | 3 | 1.329 s | 1.313 s–1.360 s |
| Broken edit → diagnostics | 3 | 3.362 s | 3.335 s–3.537 s |
| Repair → compile + lint | 3 | 2.735 s | 2.664 s–2.885 s |
| Completion | 3 | 0.079 s | 0.073 s–0.110 s |
| Describe symbol | 3 | 0.252 s | 0.245 s–0.268 s |
| Evaluate expression, warm | 3 | 0.078 s | 0.077 s–0.111 s |
| Doctest, warm | 3 | 0.080 s | 0.076 s–0.119 s |
| New HTTP world, cold library | 1 | 35.409 s | 35.409 s–35.409 s |
| New HTTP world, cached library | 3 | 1.249 s | 1.245 s–1.250 s |
| Kept-world initial launch, cached library | 1 | 0.978 s | 0.978 s–0.978 s |
| Kept-world resume | 1 | 0.435 s | 0.435 s–0.435 s |
| Live development world → HTTP ready | 1 | 29.954 s | 29.954 s–29.954 s |
| HTTP ready → live editor ready | 1 | 1.467 s | 1.467 s–1.467 s |
| Mount comment edit → reload acknowledged | 3 | 1.378 s | 1.366 s–1.839 s |
| Core reload, core unchanged (see scope) | 3 | 32.597 s | 31.832 s–34.264 s |
| Core value edit → reload acknowledged | 1 | 32.305 s | 32.305 s–32.305 s |
| HTTP write → acknowledgment | 3 | 0.024 s | 0.023 s–0.228 s |
| HTTP snapshot read | 3 | 1.09 ms | 0.97 ms–1.24 ms |
| Focused pe-tests execution | 3 | 0.191 s | 0.189 s–0.193 s |

## Test-gate failure

`x/check --jobs 1 pe-tests` fails before suite execution with:

```text
inventory drift: unclassified=['crypto-tests', 'foil-crypto-tests', 'foil-reload-tests'], missing=[]
```

Those files are tracked at the measured revision and absent from the inventory.
The failure was reproduced twice (0.235 s and 0.239 s); it is not a successful
test-cycle timing. The harness subsequently ran the selected `pe-tests` group
through `test_runner.run_group`: all three runs passed, median **0.191 s**.
That focused measurement excludes inventory/preflight and source-copy time.
The harness exits nonzero when the gate fails, even if later measurements succeed.
See [the gate log](devex-profile-2026-11-25/test-gate.log).

## Scope and method

- macOS 26.3, arm64, 18 logical CPUs; host Python 3.14.6; locked Enki PGO runtime,
  P6 compiler. Exact executable path and SHA-256 are in each raw JSON file.
- Two sequential runs: editor/tests, then boot/live/tests. Each starts with its
  own empty checkout-local cache; Nix packages and OS caches already exist.
  The host was not reserved exclusively for benchmarking.
- Sources are copied into a disposable checkout. Edited compiler fixtures,
  world snapshots, test logs, and generated launchers stay under `.check/devex-*`
  or their owned temporary directories. No existing world is contacted.
- Editor timing uses the real loopback wire service. The fixture has a dependent
  `twice` function and an `answer` value. Changed values, diagnostics, and a doctest
  are checked. This is not a large application's editor benchmark.
- HTTP and live tests use the repository's `probe` mount. Mount edits append
  comments; the core edit changes `read_fuel` from 32768 to 32769. Reload responses
  must report success. Snapshot reads verify the preceding HTTP writes.
- Startup ends at launcher readiness, with a 50 ms observer polling interval
  (the launcher itself also polls). Nix environment entry is bypassed after
  resolving the locked runtime. Dependency downloads/builds, browser rendering,
  UI bundles, remote services, and the full test gate are not measured here.
- Event timers are inclusive. Nested events overlap; do not add parent and child
  durations. JSON/log-writing overhead is not subtracted. Each section is serial.

## Reproduce and inspect

```sh
nix develop .#eden --command python3 x/profile-devex
# Narrow a repeat to selected loops:
nix develop .#eden --command python3 x/profile-devex --sections editor --samples 3
nix develop .#eden --command python3 x/profile-devex --sections boot live tests --samples 3
```

Alternatively set `WISP` to the executable recorded in the JSON and run the
script with host Python, as these measurements did. The Nix shell may supply a
different Python version. Every run prints its artifact directory and saves
`summary.md`, `profile.json`, and `trace.json`. The traces use Chrome Trace Event
format and can be loaded into a compatible timeline viewer.

Saved evidence:

- [Editor events and metadata](devex-profile-2026-11-25/editor.json)
- [Editor timeline](devex-profile-2026-11-25/editor.trace.json)
- [Startup, reload, and test events](devex-profile-2026-11-25/system.json)
- [Startup/reload timeline](devex-profile-2026-11-25/system.trace.json)

The next investigations suggested by these measurements are core-publication
reuse, reducing repeated compiler/lint work after edits, and repairing the test
inventory so full gate latency can be measured. No performance optimization was
applied as part of this baseline.
