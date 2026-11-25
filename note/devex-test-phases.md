# Test cycle phase timings — 2026-11-25

This is the pre-cache baseline. The subsequent implementation and comparison
are documented in [Incremental Foil test rebuilds](devex-incremental-tests.md).

Follow-up to the incremental reload commit `c609c429`. These changes add timing
probes and a benchmark harness; compiler keys, test artifact cache lifetime,
invalidation rules, and selected test execution remain unchanged.

## Results

Native tests and doctests remain approximately **18–19 seconds per small-suite
invocation**, whether unchanged or edited. Each invocation starts with an empty
Foil artifact cache; the compiler snapshot is already warm. Small Reaver-only
fixtures are much cheaper, at roughly **0.17–0.22 seconds**. These figures are
specific to the controlled workloads described below.

| Workload | Unchanged median (s) | Test edit median (s) | Dependency edit median (s) |
|---|---:|---:|---:|
| Native Foil, real stdlib/base dependency | 18.674 | 18.228 | 18.576 |
| Doctest, same library dependency | 18.339 | 18.565 | 19.273 |
| Small Reaver entrypoint + shared fixture | 0.217 | 0.214 | 0.219 |
| Small legacy Reaver top-level assertion | 0.186 | 0.168 | 0.169 |

Every cell contains three samples. Native cycle ranges are 18.578–18.898 s
unchanged, 17.894–18.501 s for test edits, and 18.304–19.478 s for dependency
edits. Doctest ranges are 18.324–18.390 s, 18.484–18.847 s, and 18.420–20.289 s
respectively. The small differences between scenarios are not evidence of
incremental reuse: all workers still use the same empty initial artifact cache.

For unchanged native/doctest runs, disjoint **mean** contributions are:

| Work | Native (s) | Doctest (s) |
|---|---:|---:|
| Adapter/dependency loading, including fixture-system initialization | 4.650 | 4.540 |
| Plan preparation | 6.217 | 6.106 |
| Prepared-batch compilation | 7.636 | 7.495 |
| Case setup, execution, and result reporting | 0.040 | 0.044 |
| Remaining process/host work, source/snapshot copy, and cache check | 0.174 | 0.167 |
| **Total cycle** | **18.717** | **18.351** |

The first three rows account for **98.9%** of the unchanged native cycle. Within
the execution row, the actual native case averages **0.275 ms** and the doctest
**1.565 ms**. Native test discovery/setup averages 39.4 ms; doctest bundle setup
averages 40.8 ms. These nested numbers must not be added again to the table.
The explicit Reaver fixture averages 0.097 ms to construct and its test entrypoint
0.747 ms to execute. Legacy assertions remain part of module loading.

The one-time cold compiler stage took **4.077 s**, outside these cycle samples.
The controls without probes took 18.483 s native, 20.868 s doctest, 0.219 s
Reaver entrypoint, and 0.171 s legacy Reaver. The later doctest control is slower
than the instrumented samples; these single controls do not establish probe
overhead. No timing correction is applied.

The measurements point to repeated library/system preparation and compilation
as the first targets for incremental test rebuilds. Caching test results or
skipping case execution is not needed to address the dominant cost.

- [Full tables and nested phases](devex-test-phases-2026-11-25/summary.md)
- [Raw samples, source/tool hashes, and environment](devex-test-phases-2026-11-25/profile.json)
- [Runtime comparison trace](devex-test-phases-2026-11-25/runtime.trace.json)

The evidence directory also contains a compact protocol/phase log for each of
the 40 invocations.

## Validation

- All **36 instrumented invocations and four controls** passed; the host verified
  the expected edited value in every run. Unchanged samples rewrote no source;
  test and dependency edits each changed exactly one relevant file.
- All runtime phase trees were complete, and exclusive times partitioned their
  measured root duration. Compiler cache identity remained constant throughout.
- **Seven** phase-parser/instrumentation tests passed, including incomplete
  recordings, malformed/mismatched boundaries, timestamp decoding, and retaining
  one shared fixture with explicit execution of both test entrypoints.
- The CLI timing path passed a `pe-tests` smoke run with an isolated suite
  selection; this deliberately bypasses the unrelated inventory failure.
- The existing runner protocol suite passed 16 tests; its six inventory-dependent
  tests still error on the preexisting crypto inventory drift described below.
- Python compilation checks and `git diff --check` passed.

## Workload and boundaries

Each sample runs one selected suite in a fresh worker copied from the same warm
compiler snapshot, following the ordinary `test_runner.run_group` path. Native
tests and doctests start with `runner:run 0`, exactly as the current CLI does.
The harness adds no compiler-tier installation. It uses the locked Enki PGO
runtime and the normal test runner's staged compiler.

The controlled native/doctest fixtures import the real `stdlib/base` through a
small dependency implementing `bump(n) = n + increment`. Native tests check the
addition property; doctests evaluate the same property. Reaver fixtures use an
equivalent dependency, both with an explicit shared fixture/test entrypoint and
with a legacy top-level assertion.

- **Unchanged:** repeat input 40 and increment 1 without rewriting source.
- **Test edit:** change only the selected test source, using inputs 41, 42, 43.
- **Dependency edit:** keep the test source at input 40 and change only its
  dependency's increment to 2, 3, 4.
- **Control:** one unchanged run per kind without instrumentation.

The host separately verifies the observed result against the numeric input and
increment for every sample. This catches stale code even if the test's own
expected and actual expressions both used a stale dependency. All selected
cases must execute and report success; missing/incomplete timing records fail
the measurement.

These are controlled small suites, not a census of production test costs.
The native/doctest dependency graph exercises real library preparation and
compilation. The Reaver examples measure the runner's entrypoint/fixture and
top-level assertion paths with small arithmetic workloads. They do not stand
in for large Reaver suites that compile Foil internally.

Cycle wall time includes the edit, compiler cache check, frozen source copy,
instrumentation when enabled, snapshot copy, worker process, and result parsing.
One-time checkout creation is excluded; cold compiler staging is recorded separately.
Inventory/preflight, Nix startup, and full-suite execution are excluded.
Each kind/scenario has three sequential instrumented samples on a shared host;
ranges are observed ranges, not tail-latency estimates or randomized comparisons.

## Phase meanings

| Phase | Includes |
|---|---|
| Compiler cache check | Normal stage-key validation and template selection |
| Source copy | Freeze this invocation's complete source tree |
| Snapshot copy | Copy the immutable compiler arena into a fresh worker |
| `module.load` | Reaver module loading and initialization; loading the native adapter also initializes the fixture system |
| `prepare` | Discover/freeze test dependencies, generate needed sources, and prepare publication assignments |
| `compile` | Compile the prepared source batch with the existing cache |
| `artifact.select` | Select the compiled root module through the existing compiler entrypoint |
| `native.setup` | Resolve the unit constructor and test cases |
| `docs.setup` | Construct the doctest evaluation bundle/world |
| `fixture.setup` | Explicit shared Reaver fixture construction |
| `case.execute` | Native case or doctest evaluation |
| `entrypoint.execute` | Explicit Reaver test call and assertion |
| `execute` | Native/doctest setup, case execution, and result reporting |
| `runtime.group` | All measured worker work; contains the nested phases above |

Fixtures constructed inside native case bodies are included in `case.execute`.
Legacy Reaver assertions execute during module loading, so their compilation
and assertions remain combined in `module.load`. The fixture system's initial
compilation is also inside adapter loading, not the later `compile` span.
The process duration additionally includes runtime startup, timing-helper load,
snapshot commit/teardown and other work outside the runtime root span.

Timers use `Now` and force results at phase boundaries. This can change evaluation
order/cost; uninstrumented controls are spot checks, not an overhead correction.
Inclusive phases contain their children and must not be added together;
exclusive durations partition the measured runtime root. The comparison trace
uses one independently normalized lane per sample, not actual concurrent timing.

## Tools and reproduction

```sh
nix develop .#eden --command python3 x/profile-tests --samples 3 --no-incremental
# Select fewer test forms:
nix develop .#eden --command python3 x/profile-tests --samples 3 --kinds native docs --no-incremental
python3 -m unittest discover -s x -p test_phase_profile_tests.py
```

The ordinary test CLI also accepts `--phase-timings`, including through `x/check`.
For each worker it writes `phases.json` and `phases.trace.json` beside `result.json`.
Only frozen source copies receive the Reaver probes. Command suites receive
host timings only.

The ordinary inventory gate still rejects the preexisting unclassified
`crypto-tests` and `foil-crypto-tests`. The benchmark records that error and calls
the targeted worker API directly. Its timings are therefore not successful
end-to-end `x/check` gate measurements.
