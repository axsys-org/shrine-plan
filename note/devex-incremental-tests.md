# Incremental Foil fixtures and doctests — 2026-11-25

The test CLI now reuses compiled Foil artifacts across invocations. Native tests
and doctests share a preparation cache, while each invocation executes its
selected cases in fresh disposable workers. Reaver suites retain their existing
behavior.

## Results

Cycle medians in seconds, three serial samples per cell. The before figures
are the preserved phase-profile baseline; these are controlled small suites
using the real `stdlib/base`, not a full-suite timing claim.

| Workload | Unchanged before → after | Test edit before → after | Dependency edit before → after |
|---|---:|---:|---:|
| Native Foil | 18.674 → **0.243** | 18.228 → **3.694** | 18.576 → **3.926** |
| Doctest | 18.339 → **0.249** | 18.565 → **3.933** | 19.273 → **4.098** |

Unchanged invocations compiled zero modules; test edits compiled one, and
dependency edits compiled two. All retained nine artifacts, including system
imports. Every selected case still ran and its edited value matched the
independent host oracle. All **24** benchmark invocations validated successfully:
18 scenario samples, two initial preparations, and four control invocations.

The remaining edited-run cost is predominantly publication plan preparation:
its median is 2.96–3.26 s. Compilation is 0.18–0.20 s for a test edit and
0.58–0.60 s for a dependency edit. Dependency invalidation is about 4.5–4.8 ms.
Unchanged runs skip the preparation process entirely.

The first cold artifact preparation cycle was **18.756 s** (18.502 s of
preparation), with **3.980 s** of cold compiler staging recorded separately.
The doctest's initial preparation reused the native module graph after reverting
its edits and took 4.026 s; it was not another cold cache. The uninstrumented
native cache's cold cycle was 19.274 s. Warm uninstrumented controls were
**0.160 s native** and **0.179 s doctest**. These single controls are spot checks,
not a precise correction for instrumentation overhead.

- [Full timing and rebuild-count tables](devex-incremental-tests-2026-11-25/summary.md)
- [Raw samples, input hashes, and environment](devex-incremental-tests-2026-11-25/profile.json)
- [Preparation/execution comparison trace](devex-incremental-tests-2026-11-25/runtime.trace.json)

That directory also preserves compact worker/preparation logs and validation
output. Cycle times include compiler-key checking, frozen source copying,
instrumentation, cache validation/preparation, arena copying, execution, and
result parsing. Full inventory/preflight and one-time checkout creation are
outside the measurement. The observed three-sample ranges are in the tables;
these are not tail-latency estimates.

## Validation

- Two host cache-key tests and a real-runtime regression sequence passed. They
  cover content changes with preserved timestamps, deleted sources, unchanged
  reuse, test/dependency edits, incompatible fixture type edits, a second root,
  native/doctest sharing, failed-build atomicity, disposable execution state,
  repeated assertion failures, and concurrent writers retaining both roots.
- Seven phase-probe/parser tests passed, as did all four existing real-runtime
  runner probes and ten compiler-layer tests.
- The real `tests/testing` native suite and `stdlib/rex` doctests passed through
  CLI orchestration twice, with a shared cache. The second invocation compiled
  zero modules for both groups. An isolated explicit inventory selection was
  used because of the preexisting inventory drift below.
- `foil-cache-tests`, `foil-context-tests`, and `foil-context-compile-tests`
  completed without uncaught failures. `foil-publication-tests` fails its
  existing empty-constructor `show-value` rendering assertion. The same failure
  was reproduced with both modified Reaver files restored from `HEAD`; compact
  current/baseline logs are preserved. This rendering failure was not changed.
- The host runner suite has 18 passing tests and six errors caused by the
  existing unclassified `crypto-tests` and `foil-crypto-tests`; its four runtime
  probes were run separately as above. The full gate is therefore not green.
- Python compilation and `git diff --check` passed.

## Cache and execution boundaries

`x/test_artifact_cache.py` validates a frozen source tree against the staged
compiler. It hashes file contents, so an edit with a preserved modification time
still invalidates the right inputs. The namespace includes the runtime/compiler
identity, the test adapter's Reaver dependency closure, system Foil sources,
`foil/modules.tsv`, and external data such as `spec/openrouter.json`. Changes to
these inputs start a cold cache. Ordinary Foil sources have per-module hashes;
additions and deletions count as edits.

Under a namespace lock, `foil-test-cache:build` removes changed modules and
their transitive dependents, using the dependency graph recorded in the actual
compiled artifacts. It compiles missing requested roots against retained pinned
artifacts. Compaction keeps one exact artifact per module and rejects conflicting
duplicates; the compiler's context, root, system, and compiler identity checks
remain in force. Import changes are rediscovered when the edited importer is
rebuilt. Generated inputs conservatively invalidate the namespace.

Preparation loads the adapter and builds artifacts, without invoking native
cases or doctests. Only a successful preparation with valid completion and count
records can atomically replace `current.json`. A failed build leaves that pointer
and its arena intact. The runner uses its ordinary uncached adapter for detailed
per-suite failure reporting, and still marks the overall run failed.

Each execution copies the prepared arena and calls `runner:run-prepared`. Neither
successful nor failed test execution is written back to the cache. Consequently
assertion failures can reuse valid compilation products, but must execute and
fail again. Native/doctest execution never overlaps a partially published cache.
Concurrent preparations serialize publication and preserve each other's artifacts.

These are fresh test worlds: incompatible fixture type edits are allowed, with
all dependent modules rebuilt. The live core reload compatibility policy is
unchanged. Unchanged artifacts retain their original subjects and type identities.

The cache retains the latest arena per namespace, removes superseded arenas
under the lock, and keeps preparation logs for result links. Native arenas can
grow with successive commits; `--fresh` rebases preparation on the compiler
snapshot. Automatic arena compaction and cross-namespace cache eviction are not
part of this change.

## Timings and reproduction

`result.json` includes `artifact_cache` with cache-hit status, changed modules,
compiled/artifact counts, preparation duration, and its log. `seconds` remains
execution process time; `total_seconds` and the printed result include preparation.
`--phase-timings` adds preparation spans to `phases.json` and a separate trace lane,
alongside execution's artifact selection, setup, and case execution spans.
The lanes have independent origins and do not imply concurrency.

```sh
# Normal CLI: incremental by default; --fresh forces preparation from scratch.
nix develop .#eden --command x/check foil:tests/testing doc:stdlib/rex --phase-timings
# Debug or compare the old empty-artifact-cache path:
nix develop .#eden --command x/check foil:tests/testing --no-incremental
# Controlled unchanged/test-edit/dependency-edit comparison:
nix develop .#eden --command python3 x/profile-tests --samples 3 --kinds native docs
# Host validation and runtime edit/failure/concurrency regressions:
nix develop .#eden --command python3 -m unittest discover -s x -p test_artifact_cache_tests.py
python3 -m unittest discover -s x -p test_phase_profile_tests.py
```

The benchmark uses the same fixture family and ordinary compiler tier as the
[baseline](devex-test-phases.md). It records initial artifact preparation
separately, then measures warm unchanged runs and successive source edits. An
independent host oracle checks the edited numeric result on every run. It also
requires zero compiled modules for unchanged runs, one for test edits, and two
for dependency edits. Uninstrumented controls have their own preparation cache.
Cold compiler staging remains outside cycle measurements.

The repository's ordinary inventory still rejects the preexisting unclassified
`crypto-tests` and `foil-crypto-tests`; the benchmark uses the targeted worker
API. CLI orchestration is additionally exercised with an isolated explicit
selection of real native and doctest suites. These are not full `x/check` gate
measurements.
