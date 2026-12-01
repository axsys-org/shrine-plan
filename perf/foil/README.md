# Foil Compiler Performance Metric Suite

Self-contained compiler performance profiling, feature-scaling, and regression-tracking suite for the Foil compiler (`foil-new-env` + `foil-sast`/`foil-sast-next` + `foil-new-elab` + `foil-lower`).

Everything lives in `./perf/foil/` and never modifies `src/`. Instrumentation is applied dynamically to a hash-keyed staging copy under `.check/perf-foil/` and cached in a pre-warmed Wisp snapshot.

## Quick Start

```bash
# List all scaling suites and real corpus benchmarks
./perf/foil/run.py list

# Fast check (~30-45s after initial ~7s snapshot stage)
./perf/foil/run.py run --quick

# Run specific suites or categories (baseline, polymorphism, features, imports, frontend, corpus)
./perf/foil/run.py run --only polymorphism
./perf/foil/run.py run --only poly_infer_nested poly_explicit_nested
./perf/foil/run.py run --corpus-only --iterations 3

# Full baseline run with instrumentation-overhead verification
./perf/foil/run.py run --check-overhead --iterations 3 --warmup 1 --out perf/foil/results/latest.json

# Compare a new run against the checked-in baseline (exits 1 on regression if --fail-on-regression)
./perf/foil/run.py compare perf/foil/results/baseline.json perf/foil/results/latest.json --threshold 10

# Re-render Markdown from a saved JSON run
./perf/foil/run.py report perf/foil/results/baseline.json

# Run unit tests for the metric suite itself
python3 -m unittest discover -s perf/foil -p 'test_*.py' -v
```

`run.py` automatically finds `wisp` via `--wisp`, `$WISP`, `PATH`, or `nix develop .#eden`.

## Architecture

| File | Purpose |
| --- | --- |
| `run.py` | CLI entrypoint (`list`, `run`, `report`, `compare`). Writes `.json`, `.md`, and `.csv`. |
| `instrument.py` | Non-invasive Reaver compiler instrumentation (`perf-probe.rvr`) + cached Wisp snapshot staging under `.check/perf-foil/`. |
| `benchmarks.py` | 18 parameterized synthetic Foil scaling generators + 13 real repository corpus benchmarks. |
| `runner.py` | Isolated Wisp batch driver, multi-line S-expression telemetry parser, phase accounting, and overhead verifier. |
| `analysis.py` | Power-law ($T \propto N^\alpha$) and exponential ($T \propto b^N$) growth fitting, paired comparisons, regression diffing, and Markdown/CSV reporting. |
| `test_suite.py` | Unit tests for generators, instrumentation anchors, cord/log decoding, growth fits, and diffing. |
| `results/baseline.{json,md,csv}` | Checked-in full baseline measurement (`iterations=3`, `warmup=1`, overhead-verified). |

## Measured Compiler Phases (Strictly Exclusive)

Every phase forces its prior input before starting its microsecond `(Now 0)` timer and forces its output before stopping, so lazy evaluation never smears time across phase boundaries. Accounting accuracy (`unaccounted_pct`) is checked on every measurement and stays within **~0–3%** on corpus modules.

### Top-Level Pipeline Phases

| Coarse Bucket | Fine Phases | What It Measures |
| --- | --- | --- |
| `parse` | `parse.read`, `parse.rex`, `parse.normalize`, `parse.sast`, `parse.check_decls` | File read, Rex parse (`ParseRexNormFile` or Haskell mode for `~~ next`), legacy import-order stripping, SAST parse (`foil-sast` / `foil-sast-next`), duplicate decl check. |
| `imports_head` | `head.builtins`, `imports.resolve`, `head.build`, `elab.init` | Context builtin substrate (`foil-builtins:for-context`), import cache/artifact loading (`construct-subject`), mount ranking & head visibility marking (`make-head-mounts`), and `TypeWorld` + `mount-aliases` construction (`compiler-for-mounts`). |
| `elaborate` | `phase.elaborate` → `elab.e-crefs`, `elab.e-seed-types`, `elab.e-refine-types`, `elab.e-derive-sums`, `elab.e-seed-values`, `elab.e-elab-decls`, `elab.e-wf`, `elab.e-extend`, `elab.e-retain` | All 9 sub-passes of `foil-new-elab:elab-mod`. |
| `materialize` | `phase.materialize` → `lower.mc-walk` | Const-generic instantiation discovery and `TC_CPARAM` substitution (`foil-lower:materialize-consts`). |
| `lower` | `phase.delta`, `phase.lower` → `lower.l-keys`, `lower.l-ir`, `lower.l-foldapp`, `lower.l-codegen`, `lower.l-pin`, `lower.l-insert` | Own-key delta computation, lowerable key filtering/sorting, TC→IR lowering, member-row folding, PLAN codegen (`cgen:compile-expr`), pinning, and `IR_ENTRY` insertion. |
| `finalize` | `lore.capture`, `finalize` | Doc/doctest lore extraction (`foil-lore:capture-lore`) and `$Perc` packaging. |

### White-Box Counters

Collected outside the timed phases (with counter-collection time measured as `perf.counters` and subtracted from `phase.elaborate` / `compile.total`):

- `source_bytes`, `source_lines`, `sast_decls`, `sast_imports`
- `own_keys`, `derived_entries` (`own_keys - sast_decls`), `lowerable_keys`
- `visible_marks` (entries in head visibility AX trie)
- `type_world_ns`, `type_world_overlays` (materialized `/ty-ap` generic applications), `unfold_cache_entries`, `subtype_cache_entries`, `world_revision`, `resolutions_count`
- `materialized_consts` (const-generic instantiations created by `materialize-consts`)

## Scaling Axes Covered

- **Baseline:** `scale_monomorphic` (10 → 200 chained monomorphic functions)
- **Parametric & Const Polymorphism:**
  - `poly_instantiations` (5 → 60 distinct nominal types instantiated across `box`, `pair`, `outcome`, and generic functions)
  - `poly_nesting_depth` (`box[box[...box[nat]...]]` depth 1 → 12)
  - `poly_infer_flat` vs `poly_explicit_flat` (10 → 100 flat generic calls)
  - `poly_infer_nested` vs `poly_explicit_nested` (nested generic call depth 2 → 12)
  - `poly_const_generics` (2 → 24 distinct comparator instantiations `ctree[nat cmp_i]`)
- **Language Features:**
  - `feature_record_fields` (4 → 64 fields on one record) & `feature_record_count` (10 → 100 4-field records)
  - `feature_sums_matching` (4 → 64 sum & enum variants with exhaustive matches)
  - `feature_ufcs_chains` (chain length 10 → 100) & `feature_alias_depth` (depth 1 → 6)
  - `feature_subtyping_joins` (unannotated branch joins & union/pail/HOF subtyping over 4 → 32 types)
  - `feature_closures_locals` (10 → 100 sequential lets, inline lambdas, bare-face lookup, `%` loop)
- **Import Surface:** `feature_import_surface` (fixed 3-decl leaf module over progressively larger cached closures: none → `sys/types` → `types` → `stdlib/base` → `namespace` → `vanes`)
- **Frontend Dialect:** `feature_syntax_legacy` vs `feature_syntax_next` (`~~ next` Foil 1.0 frontend, 10 → 100 decls)
- **Real Corpus:** 12 standard modules (`sys/types`, `sys/shrine`, `types`, `stdlib/json`, `stdlib/rex`, `stdlib/lint`, `stdlib/base`, `namespace`, `vanes`, `test_fixtures/perfbench`, `test_fixtures/bst`, `test_fixtures/map`) + optional heavy `stdlib/runtime` (`--include-heavy`), all measured exclusively with dependencies pre-cached.

## Baseline Highlights (rev `782e5a533f93`)

See [`results/baseline.md`](results/baseline.md) for the complete tables. Key takeaways:

1. **Real production phase split** (`stdlib/base`: 8.03s / 5,142 LOC; `namespace`: 7.27s / 4,960 LOC):
   - **~49–50% Elaboration** (`elab.e-elab-decls` alone is 3.53s / 3.22s)
   - **~24% Parsing** (`parse.rex` is 1.81s / 1.63s; `parse.sast` is only ~100–113ms)
   - **~13–14% Lowering** (led by `lower.l-keys` at 478ms / 429ms — larger than `lower.l-ir` or `lower.l-codegen`!)
   - **~6–7% Const Materialization** (`mc-walk` at 482ms / 496ms)
   - **~4–6% Head/Imports Setup**, **~1% Lore/Finalize**
2. **Exponential blowup on nested inferred generic calls (`poly_infer_nested`)**:
   - Inferred `(id (id (... x)))` scales as **$O(1.83^D)$** in `elab.e-elab-decls` (depth 12: **486 ms** vs **2.35 ms** explicit — **207× slower in elaboration**), because `infer-generic` elaborates non-lambda arguments once for `match-template` and `elab-checked-apply` elaborates them again.
   - For *flat* generic calls (`poly_infer_flat`), inference is slightly faster than explicit specialization (`345ms` vs `385ms` at 100 calls).
   - Generic instantiation breadth (`poly_instantiations`, 300 overlays) and generic type nesting depth (`poly_nesting_depth`, depth 12) both scale linearly (~11 ms/instantiation, ~10 ms/level).
3. **Const-generic polymorphism shifts bottlenecks to materialization & lowering**:
   - At 24 instantiations (`poly_const_generics`), `materialize` (22%) + `lower` (28%) account for **50%** of total compile time (`materialized_consts = 48`).
4. **High cost of derived entries & `lower.l-keys`**:
   - Each 4-field record generates 13 derived entries (`1,500 own_keys` for 100 records, 1.16s total); 64 sum/enum variants generate `645 own_keys`. In both cases `lower.l-keys` scales superlinearly ($\alpha \approx 1.19\text{--}1.26$) because `unit-own-lowerable-keys` scans/filters all `own_keys` including derived FFI accessors.
5. **Superlinear sub-phases to watch**:
   - Unannotated branch joins (`feature_subtyping_joins`): `elab.e-elab-decls` scales at **$\alpha = 1.53$**.
   - Deep local bindings & inline lambdas (`feature_closures_locals`): `lower.l-codegen` scales at **$\alpha = 1.36$**.
6. **Pinned-artifact reload cost on imports (`feature_import_surface` & `test_fixtures/perfbench`)**:
   - Directly importing `stdlib/base` adds **~330–338 ms** inside `imports.resolve` (on top of ~90–100 ms in `head.build` and ~34–58 ms in `elab.init`) because `load-artifact` in `foil-new-env.rvr` runs `(DeepSeq perc ...)` over the already-pinned artifact on a new compilation context.
7. **Foil 1.0 `~~ next` frontend parity**:
   - At 100 generic decls, `~~ next` (`foil-sast-next` + Haskell-mode Rex) is on par with / slightly faster than standard Rex (`699 ms` vs `709 ms`, parse `0.92×`).
