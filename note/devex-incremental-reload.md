# Incremental core reload — 2026-11-25

Core reload now reuses installed module artifacts and publishes only rebuilt
modules. The installed artifact graph is the reuse manifest; there is no
separate mutable cache to advance during candidate preparation.

## Measured change

The original `namespace.read_fuel` edit now takes **23.292 s** median versus
**32.194 s** before: **27.7% less wall time** in these samples. Unchanged-core
reloads fall from **35.050 s** to **5.897 s** median, an **83.2% reduction**.

| Request | Before median (s) | After median (s) | After range (s) | Compiled / reused modules |
|---|---:|---:|---:|---:|
| Unchanged core, after mount comment reload | 35.050 | 5.897 | 5.886–7.219 | 0 / 50 |
| Change `namespace.read_fuel` | 32.194 | 23.292 | 23.224–23.315 | 43 / 7 |
| Small edit in `stdlib/runtime/task_helpers` | Not measured | 6.625 | 6.617–6.647 | 2 / 48 |

Both columns use three instrumented samples on the same locked Enki PGO runtime,
P6 compiler, fixture, and host. The edited samples set `read_fuel` to 32769,
32770, and 32771. Before and after are separate sequential runs on a shared host,
not randomized trials or tail-latency estimates. All edited requests passed a
follow-up HTTP read that retained the preceding write.

For the original edit workload, the disjoint mean contributions are:

| Phase | Before mean (s) | After mean (s) |
|---|---:|---:|
| Module compilation | 16.583 | 12.354 |
| Plan preparation | 6.168 | 5.386 |
| Core publication | 5.983 | 2.788 |
| Reload type retention/preparation/schema checks | 0.844 | 0.567 |
| Pin/ice compiled result | 0.868 | 0.673 |
| Remaining candidate work and client overhead | 1.772 | 1.508 |
| **Total client request** | **32.219** | **23.277** |

The namespace edit still rebuilds 43 modules, so module reuse cannot eliminate
most of its compilation. Delta publication cuts policy/store work from 5.442 s
to 2.432 s mean, with descriptor construction falling from 0.541 s to 0.355 s.
Unchanged-core requests compile no modules and publish no core records; their
remaining cost is dominated by graph/identity/version checks and plan building
(4.853 s mean). The full selected graph contains 50 modules, including trusted
system imports.

The small-edit fixture adds, then updates, a constant in
`stdlib/runtime/task_helpers`. Only that module and `stdlib/runtime` rebuild.
Across three edits, compilation plus reload type checks averages **0.543 s** and
core publication **0.0118 s**. Planning still averages **4.363 s**, so graph and
current-version validation are now the main small-edit bottleneck. There is no
pre-change leaf-edit sample; the 32-second baseline is the namespace workload.

Results and raw timings:

- [Original phase baseline](devex-reload-phases.md).
- [Namespace client summary](devex-incremental-reload-2026-11-25/namespace/summary.md)
  and [nested phases](devex-incremental-reload-2026-11-25/namespace/reload-phases.md).
- [Small-edit client summary](devex-incremental-reload-2026-11-25/runtime-leaf/summary.md)
  and [nested phases](devex-incremental-reload-2026-11-25/runtime-leaf/reload-phases.md).

Each results directory includes JSON samples with module counts, client and
runtime traces, raw per-request phase logs, and hashes of the frozen sources.

A subsequent [uninstrumented control](devex-incremental-reload-2026-11-25/control/summary.md)
took **7.261 s** for the first unchanged-core request and **22.258 s** for the
namespace edit. The instrumented edited mean is 4.6% higher than this single
control edit. This is a spot check, with fewer preceding reloads, not an isolated
probe-overhead estimate; no correction has been applied. All twelve instrumented
requests and both control requests succeeded.

## Reuse and publication

`foil-incremental:prepare` reads the reachable source graph and module inventory.
A local module is reusable only when normalized source, canonical publication
root, owner, system selection, compiler identity, current definition versions,
and exact direct dependency subject pins match its installed artifact. Source
changes invalidate the module and its transitive importers. Trusted system
artifacts retain their existing role as opaque imports.

Reusable artifacts become pinned imports of the publication plan. The compiler
therefore sees only the dirty module closure as source, and definition records
cover only that closure. An empty closure skips the core publication policy.
`compiled-images` reconstructs the complete selected graph for consumers and
the next reload, including reused artifacts. The existing compiler context
cache key remains unchanged.

Every reachable declaration participates in collision checks, including reused
files with a shared canonical owner. Retiring a module cannot bypass the type
removal guard. Moving declarations between files with the same canonical owner
remains supported.

## Identity and atomicity

The existing `foil-reload` logic still retains type moments, compares schemas,
and rejects removed or incompatible types. Changed values/functions receive new
versions, while reused modules keep their exact artifact pins and defining
moments. Publication predecessor checks remain in place.

Preparation builds an isolated candidate. The supervisor still validates
entrypoint signatures, dependent mounts, namespace state, and bindings before
persistence and dispatch. Only a successful reload installs the complete image
graph as the next manifest. Failed compilation, schema checks, or dependent
mount compilation leave the running state and reuse manifest intact.
Subject pins can be materialized during preparation for efficient identity
comparison; these staged blocks do not advance namespace records or the manifest.

The granularity is a source module plus its importers. An edit in a widely
imported module still rebuilds much of the graph. The planner still walks the
graph and checks current definition versions on every request; this is not a
zero-work unchanged reload or declaration-level incremental compilation.

## Validation

- The incremental and existing reload unit suites pass, including exact pin
  reuse, reverse dependency invalidation, predecessor rejection, retained type
  brands, incompatible shapes, removal, compiler/owner/version changes,
  dependency-pin changes, collisions, cycles, and relocation between files.
- Live tests pass for both the current source layout and reconstructing then
  splitting the runtime and base libraries. Stored typed values and history
  survive successful replacement; compilation, type-shape, and dependent-mount
  failures preserve active behavior. Recovery and subsequent zero-module reloads
  pass. Test timings are not used as performance samples.
- Context, context compilation, system-core, and bootstrap regression suites pass.
- The broader publication suite fails its existing `show-value empty-brand`
  assertion. The identical failure reproduces with the original
  `foil-publication.rvr` restored from `e34c1f14`; it is not counted as a pass.
- Six timing-parser/trace tests pass. The ordinary inventory gate remains
  blocked by preexisting unclassified `crypto-tests` and `foil-crypto-tests`.
  The reload suites and live command are now registered in the inventory.

Compact test evidence is saved in
[devex-incremental-reload-2026-11-25](devex-incremental-reload-2026-11-25/).

## Reproduce

```sh
nix develop .#eden --command python3 x/core-reload-test.py
nix develop .#eden --command python3 x/core-reload-test.py --split-runtime --split-stdlib
nix develop .#eden --command python3 x/profile-devex --sections live --reload-phases --samples 3
nix develop .#eden --command python3 x/profile-devex --sections live --reload-phases --samples 3 --core-edit runtime-leaf
```

Benchmark edits and phase probes touch only disposable checkout copies. Phase
samples include compiled/reused module counts; the reused count includes trusted
system imports. `core.publish` includes the empty-delta shortcut, whose duration
does not represent any publication records being written.
