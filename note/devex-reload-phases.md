# Core reload phase timings — 2026-11-25

Follow-up to [the cycle-time baseline](devex-cycle-profile.md), on the same
`e34c1f14` revision and locked Enki PGO runtime, using P6. No caching strategy or
production runtime source was changed. The probes modify only frozen benchmark
copies through [devex_reload_profile.py](../x/devex_reload_profile.py).

## Where the edited reload time goes

Three successful core edits averaged **32.219 s** (median
**32.194 s**). These edits
successively set `read_fuel` to 32769, 32770, and 32771. The table uses means so
the disjoint phase contributions add to the total; nested parents are excluded.

| Phase | Mean seconds | Share of request | Observed range (s) |
|---|---:|---:|---:|
| Module compilation | 16.583 | 51.5% | 16.389–16.810 |
| Plan preparation | 6.168 | 19.1% | 5.813–6.424 |
| Core publication | 5.983 | 18.6% | 5.611–6.279 |
| Reload type retention/preparation/schema checks | 0.844 | 2.6% | 0.837–0.859 |
| Pin/ice compiled result | 0.868 | 2.7% | 0.831–0.899 |
| Remaining candidate work, persistence, dispatch, and client overhead | 1.772 | 5.5% | 1.638–1.871 |
| **Total client request** | **32.219** | **100%** | 32.087–32.377 |

Module compilation includes ordinary elaboration/typechecking and lowering.
The separately listed type work is reload-specific retention, preparation, and
schema compatibility, not all compiler typechecking.

Core publication comprises **0.541 s** building definition descriptors and
**5.442 s** applying the publication policy to produce the candidate namespace.
The latter includes predecessor validation and journal/record construction; it
is not a measurement of filesystem persistence alone.

Within the remaining **1.772 s**, selected-mount preparation averages **0.690 s**,
forcing bindings/continuations **0.380 s**, candidate-state persistence **0.314 s**,
entrypoint compatibility **0.0135 s**, and namespace validation **0.0087 s**.
Dispatching reload messages takes about **0.049 ms**; this times sends, not
completion of every foot's continuation. The live HTTP read after each edited
reload succeeded in approximately 1 ms and retained the preceding write.

These results support investigating compiler work and publication-plan reuse,
but caching compiled code alone would leave roughly twelve seconds of plan
preparation and publication in this workload. The probes do not yet separate
source reading, declaration discovery, and predecessor lookup within plan
preparation, or individual policy operations within publication.

## Unchanged-core comparison and control

The three instrumented reloads without core edits averaged
**34.984 s** (median
**35.050 s**). As in the
baseline, each follows a completed mount comment reload; they are not completely
unchanged-source-tree operations. Their mean module compilation was 18.130 s,
plan preparation 7.159 s, and publication 6.052 s.

A subsequent uninstrumented control sequence measured:

- Unchanged core: **34.589 s**.
- Core edit: **31.207 s**.

The instrumented edited mean is about
**3.2%** above that single
control edit; the earlier uninstrumented baseline edit was 32.305 s. This is a
spot check for large profiling perturbation, not an isolated overhead estimate:
the host is shared, samples run in order, and the control has fewer preceding
reloads. No overhead correction has been applied.

## Measurement boundaries and validation

Timers use `Now` nanoseconds and force phase results with `Seq`/`DeepSeq`.
Dependencies are forced before starting their dependent phase. This prevents
lazy compilation from being attributed to publication, but forcing boundaries
and logging can affect execution cost/order. All existing compilation,
compatibility, publication, and atomic-commit operations remain in place.

The outer runtime span covers sending the supervisor reload request through
receiving its response. The client timer also includes source copying, wire
transport, and any edit. Runtime spans are collected only from the log slice for
that request. Their trace uses the runtime clock; it is not artificially aligned
with the separate client trace.

All six instrumented requests and both control requests succeeded. All three
instrumented edited reloads and the control edit passed the follow-up retained
record check. Each parsed phase tree has one exchange root, non-overlapping
siblings, and exclusive durations that sum to the exchange. Five parser/trace
tests passed, including malformed/missing records, crossing spans, multiline
records, and cord-encoded timestamps. The existing baseline inventory failure
was not changed; these runs used only the live section.

## Run again

```sh
nix develop .#eden --command python3 x/profile-devex --sections live --reload-phases --samples 3
```

Or set `WISP` to the runtime in the saved metadata and use host Python, as these
runs did. `--reload-phases` is opt-in, requires `live`, and repeats actual core
edits as well as unchanged-core reloads. Each run saves the client summary plus
`reload-phases.md`, `reload-phases.json`, `reload-phases.trace.json`, and a raw
runtime log excerpt per request. A malformed or incomplete timing tree fails
validation instead of silently contributing to the report.

## Evidence

- [Detailed nested phase tables](devex-reload-phases-2026-11-25/reload-phases.md)
- [Raw phase samples](devex-reload-phases-2026-11-25/reload-phases.json)
- [Runtime timeline](devex-reload-phases-2026-11-25/reload-phases.trace.json)
- [Instrumented client events and environment](devex-reload-phases-2026-11-25/profile.json)
- [Uninstrumented control events and environment](devex-reload-phases-2026-11-25/control.json)
- [Original versus instrumented source hashes](devex-reload-phases-2026-11-25/instrumented-sources.json)
