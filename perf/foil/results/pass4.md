# Foil Compiler Performance Metrics Report

- **Revision:** `2fb8261a1a9c` (dirty: `True`)
- **Timestamp (UTC):** `2026-11-29T02:14:05.617771+00:00`
- **Runtime:** `/nix/store/iwnp4khp5a5p08hi8cyhjlynwbpz6q1z-enki-pgo-0.1.0/bin/wisp`
- **Platform:** `macOS-26.3-arm64-arm-64bit-Mach-O` (`18` CPUs)
- **Mode:** iterations=3, warmup=1, quick=False

## Scaling Overview (How Compile Time Grows by Feature)

| Benchmark | Category | Axis | Range | Max Total (ms) | Marginal (ms/unit) | Upper α | Growth / Superlinear Hotspot | Dominant Phase |
| --- | --- | --- | --- | ---: | ---: | ---: | --- | --- |
| `scale_monomorphic` | baseline | decls | 10 → 200 | 217.9 | 0.99 | 0.81 | sublinear | `parse` (39.4%) |
| `poly_instantiations` | polymorphism | instantiations | 5 → 60 | 330.0 | 4.98 | 0.89 | sublinear | `elaborate` (48.4%) |
| `poly_nesting_depth` | polymorphism | depth | 1 → 12 | 90.2 | 5.73 | 1.16 | sublinear | `elaborate` (37.6%) |
| `poly_infer_flat` | polymorphism | calls | 10 → 100 | 187.5 | 1.64 | 0.85 | sublinear | `parse` (40.1%) |
| `poly_explicit_flat` | polymorphism | calls | 10 → 100 | 214.1 | 1.78 | 0.83 | sublinear | `parse` (40.5%) |
| `poly_infer_nested` | polymorphism | depth | 2 → 12 | 22.2 | -0.26 | 0.17 | ~O(1) | `imports_head` (78.5%) |
| `poly_explicit_nested` | polymorphism | depth | 2 → 12 | 29.2 | 0.39 | 0.82 | ~O(1) | `imports_head` (80.6%) |
| `poly_const_generics` | polymorphism | instantiations | 2 → 24 | 184.8 | 6.22 | 0.71 | sublinear | `elaborate` (31.2%) |
| `feature_record_fields` | features | fields | 4 → 64 | 49.2 | 0.38 | 0.34 | ~O(1) | `imports_head` (34.3%) |
| `feature_record_count` | features | records | 10 → 100 | 497.7 | 4.84 | 1.07 | ~O(N) | `elaborate` (45.9%) |
| `feature_sums_matching` | features | variants | 4 → 64 | 214.2 | 3.00 | 0.80 | sublinear | `elaborate` (50.6%) |
| `feature_ufcs_chains` | features | chain_len | 10 → 100 | 42.6 | 0.15 | 0.00 | ~O(1) | `imports_head` (41.0%) |
| `feature_alias_depth` | features | depth | 1 → 6 | 23.1 | -0.58 | 0.05 | ~O(1) | `imports_head` (72.9%) |
| `feature_subtyping_joins` | features | types | 4 → 32 | 125.1 | 3.33 | 0.89 | sublinear; `elab.e-elab-decls` α=1.78 | `elaborate` (63.5%) |
| `feature_closures_locals` | features | bindings | 10 → 100 | 119.9 | 0.93 | 0.68 | sublinear | `parse` (43.9%) |
| `feature_import_surface` | imports | visible_marks | none → vanes | 134.5 | 0.03 | 1.26 | sublinear | `imports_head` (94.6%) |
| `feature_syntax_legacy` | frontend | decls | 10 → 100 | 343.9 | 3.24 | 1.07 | ~O(N) | `elaborate` (41.2%) |
| `feature_syntax_next` | frontend | decls | 10 → 100 | 349.6 | 3.31 | 1.12 | ~O(N); `lower.l-keys` α=1.40 | `elaborate` (41.7%) |

### Polymorphic Inference Overhead (Flat Calls)

| Calls | Explicit (ms) | Inferred (ms) | Ratio | Elab Explicit (ms) | Elab Inferred (ms) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | 53.8 | 40.2 | 0.75x | 8.93 | 6.90 |
| 25 | 80.3 | 63.3 | 0.79x | 17.5 | 13.5 |
| 50 | 120.2 | 103.9 | 0.86x | 31.1 | 25.4 |
| 100 | 214.1 | 187.5 | 0.88x | 61.0 | 63.0 |

### Polymorphic Inference Overhead (Nested Calls — Exponential Check)

| Depth | Explicit (ms) | Inferred (ms) | Ratio | Inferred Elab-Decls (ms) | Step Ratio (T_d / T_{d-2}) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | 25.3 | 24.8 | 0.98x | 0.34 | — |
| 4 | 23.4 | 20.5 | 0.87x | 0.36 | 0.83x |
| 6 | 21.0 | 22.3 | 1.06x | 0.53 | 1.09x |
| 8 | 20.7 | 20.7 | 1.00x | 0.47 | 0.93x |
| 10 | 21.0 | 21.9 | 1.04x | 0.57 | 1.06x |
| 12 | 29.2 | 22.2 | 0.76x | 0.63 | 1.01x |

### Import Surface Breakdown (Artifact Reload vs Head/World Scaling)

| Tier | Visible Marks | TypeWorld NS | `head.builtins` (ms) | `imports.resolve` (ms) | `head.build` (ms) | `elab.init` (ms) | Total (ms) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `none` | 207 | 33 | 6.22 | 0.00 | 11.6 | 1.28 | **24.0** |
| `sys_types` | 563 | 64 | 5.48 | 0.47 | 15.3 | 5.26 | **31.0** |
| `types` | 1395 | 179 | 5.37 | 0.26 | 38.5 | 12.2 | **61.3** |
| `stdlib_base` | 2647 | 231 | 5.45 | 1.29 | 61.1 | 19.7 | **93.8** |
| `namespace` | 3231 | 253 | 5.44 | 0.79 | 75.9 | 24.5 | **113.6** |
| `vanes` | 3461 | 270 | 5.42 | 0.37 | 72.1 | 48.7 | **134.5** |

### Syntax Frontend Comparison (Standard Rex vs Foil 1.0 `~~ next`)

| Decls | Legacy Total (ms) | `~~ next` Total (ms) | Legacy Rex+SAST (ms) | `~~ next` Rex+SAST (ms) | Parse Ratio |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | 52.8 | 51.4 | 11.1 | 11.3 | 1.01x |
| 25 | 92.7 | 89.9 | 23.4 | 22.3 | 0.95x |
| 50 | 163.6 | 161.3 | 47.8 | 46.2 | 0.97x |
| 100 | 343.9 | 349.6 | 113.7 | 113.8 | 1.00x |

## Real Corpus Module Phase Breakdown (Exclusive, Dependencies Pre-Cached)

| Module | LOC | Decls | Own Keys | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Unacct |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `sys/types` | 1753 | 208 | 393 | **741.7** | 243.9 (33%) | 19.9 (3%) | 332.6 (45%) | 15.4 (2%) | 91.0 (12%) | 35.8 (5%) | +0.6% |
| `sys/shrine` | 458 | 68 | 398 | **196.3** | 26.0 (13%) | 27.9 (14%) | 87.0 (44%) | 10.4 (5%) | 30.1 (15%) | 10.4 (5%) | +4.1% |
| `types` | 332 | 67 | 460 | **214.6** | 33.0 (15%) | 37.0 (17%) | 118.6 (55%) | 2.32 (1%) | 12.7 (6%) | 6.56 (3%) | +2.1% |
| `stdlib/json` | 339 | 27 | 97 | **193.5** | 64.3 (33%) | 52.7 (27%) | 39.4 (20%) | 2.16 (1%) | 14.2 (7%) | 8.50 (4%) | +11.8% |
| `stdlib/rex` | 232 | 38 | 38 | **151.0** | 47.0 (31%) | 46.2 (31%) | 18.5 (12%) | 0.91 (1%) | 10.4 (7%) | 4.77 (3%) | +17.0% |
| `stdlib/lint` | 1569 | 164 | 258 | **612.5** | 237.9 (39%) | 66.2 (11%) | 208.6 (34%) | 5.70 (1%) | 79.6 (13%) | 21.9 (4%) | +0.1% |
| `stdlib/base` | 6192 | 607 | 889 | **2,850.7** | 911.7 (32%) | 86.7 (3%) | 1,335.1 (47%) | 40.1 (1%) | 363.2 (13%) | 109.3 (4%) | -0.0% |
| `namespace` | 5023 | 364 | 614 | **2,215.1** | 743.2 (34%) | 91.6 (4%) | 966.4 (44%) | 34.1 (2%) | 265.9 (12%) | 92.5 (4%) | +2.7% |
| `vanes` | 1233 | 112 | 235 | **681.4** | 160.7 (24%) | 112.2 (16%) | 222.0 (33%) | 9.89 (1%) | 59.8 (9%) | 21.8 (3%) | +12.3% |
| `test_fixtures/perfbench` | 117 | 20 | 31 | **120.9** | 7.88 (7%) | 97.1 (80%) | 8.05 (7%) | 0.26 (0%) | 2.82 (2%) | 4.29 (4%) | +0.5% |
| `test_fixtures/bst` | 190 | 23 | 58 | **91.1** | 37.0 (41%) | 17.8 (20%) | 21.2 (23%) | 0.78 (1%) | 6.82 (7%) | 6.50 (7%) | +1.4% |
| `test_fixtures/map` | 60 | 8 | 29 | **58.2** | 7.37 (13%) | 18.7 (32%) | 9.37 (16%) | 1.34 (2%) | 2.90 (5%) | 2.86 (5%) | +27.0% |

### Corpus Fine-Grained Elaboration & Lowering Sub-Phases (ms)

| Module | rex | sast | head | e-init | refine | derive | elab-decls | wf | extend | mc-walk | l-keys | l-ir | l-cgen | overlays | sub-cache |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `sys/types` | 184.0 | 49.6 | 13.3 | 1.15 | 11.9 | 4.84 | 269.0 | 7.20 | 0.00 | 15.4 | 20.2 | 13.4 | 27.6 | 25 | 110 |
| `sys/shrine` | 19.0 | 5.45 | 17.5 | 4.22 | 34.1 | 4.25 | 15.1 | 15.9 | 0.00 | 10.4 | 6.87 | 4.31 | 6.17 | 14 | 17 |
| `types` | 27.1 | 4.69 | 22.2 | 8.91 | 71.5 | 5.99 | 5.10 | 30.1 | 0.00 | 2.32 | 2.40 | 0.28 | 0.59 | 8 | 8 |
| `stdlib/json` | 42.6 | 9.86 | 32.6 | 14.2 | 4.04 | 1.71 | 28.9 | 0.67 | 0.00 | 2.16 | 2.04 | 2.59 | 6.13 | 9 | 41 |
| `stdlib/rex` | 35.8 | 7.07 | 27.8 | 12.9 | 0.08 | 0.07 | 12.3 | 0.68 | 0.00 | 0.91 | 2.38 | 1.82 | 4.47 | 6 | 19 |
| `stdlib/lint` | 178.4 | 47.7 | 33.6 | 13.9 | 6.03 | 1.95 | 165.6 | 4.06 | 0.00 | 5.70 | 14.5 | 15.2 | 24.5 | 23 | 55 |
| `stdlib/base` | 666.9 | 217.3 | 46.7 | 17.6 | 21.3 | 9.60 | 1,114.8 | 27.3 | 0.00 | 40.1 | 83.5 | 70.6 | 157.7 | 209 | 430 |
| `namespace` | 538.5 | 161.3 | 61.4 | 23.5 | 43.7 | 5.18 | 756.2 | 18.3 | 0.00 | 34.1 | 41.8 | 64.2 | 113.7 | 261 | 168 |
| `vanes` | 119.5 | 29.7 | 78.8 | 44.3 | 7.79 | 2.29 | 185.8 | 4.62 | 0.00 | 9.89 | 8.99 | 12.0 | 15.0 | 99 | 89 |
| `test_fixtures/perfbench` | 5.14 | 2.20 | 67.2 | 22.9 | 0.69 | 0.26 | 4.38 | 0.41 | 0.00 | 0.26 | 0.75 | 0.53 | 0.59 | 4 | 10 |
| `test_fixtures/bst` | 30.3 | 5.24 | 11.3 | 1.14 | 2.12 | 0.84 | 13.9 | 0.56 | 0.00 | 0.78 | 1.22 | 1.03 | 3.04 | 0 | 10 |
| `test_fixtures/map` | 5.04 | 1.88 | 12.1 | 1.13 | 1.09 | 0.42 | 5.86 | 0.18 | 0.00 | 1.34 | 0.65 | 0.52 | 0.87 | 4 | 14 |

## Detailed Scaling Suite Breakdowns

### `scale_monomorphic` — N chained monomorphic nat->nat functions (baseline per-decl scaling)

- **Growth:** sublinear (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=1.12 (max 71.2ms), `elab.e-elab-decls`: α=1.09 (max 49.2ms), `head.build`: α=0.03 (max 13.4ms), `lower.l-keys`: α=1.15 (max 11.8ms), `parse.sast`: α=0.92 (max 11.1ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **30.4** | 3.94 | 20.2 | 3.15 | 0.15 | 1.69 | 0.84 | 10 | 10 | 0 | 2 | 0 |
| 25 | **37.6** | 8.00 | 17.6 | 6.18 | 0.26 | 3.56 | 1.18 | 25 | 25 | 0 | 2 | 0 |
| 50 | **70.8** | 16.3 | 17.8 | 12.2 | 0.48 | 8.11 | 1.77 | 50 | 50 | 0 | 2 | 0 |
| 100 | **109.8** | 45.6 | 18.5 | 24.7 | 0.97 | 16.6 | 3.10 | 100 | 100 | 0 | 2 | 0 |
| 200 | **217.9** | 85.8 | 20.1 | 66.6 | 1.83 | 37.3 | 5.72 | 200 | 200 | 0 | 2 | 0 |

### `poly_instantiations` — N distinct nominal types instantiated across generic box/pair/outcome + generic fns

- **Growth:** sublinear (axis: `instantiations`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.02 (max 114.0ms), `parse.rex`: α=0.93 (max 85.1ms), `elab.e-refine-types`: α=0.71 (max 17.7ms), `lower.l-codegen`: α=1.01 (max 13.1ms), `parse.sast`: α=0.81 (max 12.9ms)

| instantiations | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 5 | **55.9** | 11.5 | 19.5 | 15.9 | 0.53 | 4.11 | 1.53 | 18 | 61 | 25 | 0 | 0 |
| 15 | **101.0** | 24.1 | 17.4 | 34.5 | 0.92 | 8.16 | 2.92 | 38 | 121 | 75 | 0 | 0 |
| 30 | **178.4** | 58.5 | 17.9 | 80.0 | 1.69 | 16.0 | 5.05 | 68 | 211 | 150 | 0 | 0 |
| 60 | **330.0** | 102.4 | 18.9 | 159.8 | 3.30 | 32.3 | 9.24 | 128 | 391 | 300 | 0 | 0 |

### `poly_nesting_depth` — Nested generic type applications box[box[...box[nat]...]] of depth D

- **Growth:** sublinear (axis: `depth`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.19 (max 20.5ms), `parse.rex`: α=0.86 (max 15.4ms), `head.build`: α=-0.03 (max 11.9ms), `parse.sast`: α=0.62 (max 2.4ms), `elab.init`: α=-0.03 (max 1.3ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | **27.2** | 2.60 | 19.6 | 2.55 | 0.12 | 0.96 | 0.73 | 6 | 10 | 1 | 0 | 0 |
| 2 | **25.9** | 2.90 | 17.4 | 3.23 | 0.13 | 1.14 | 0.78 | 8 | 12 | 2 | 0 | 0 |
| 4 | **32.3** | 5.19 | 17.6 | 6.23 | 0.15 | 1.70 | 0.99 | 12 | 16 | 4 | 0 | 0 |
| 6 | **40.1** | 7.96 | 17.1 | 10.8 | 0.20 | 2.37 | 1.24 | 16 | 20 | 6 | 0 | 0 |
| 8 | **61.6** | 10.7 | 29.4 | 16.4 | 0.23 | 2.86 | 1.52 | 20 | 24 | 8 | 0 | 0 |
| 12 | **90.2** | 19.1 | 17.4 | 33.9 | 0.30 | 4.22 | 2.29 | 28 | 32 | 12 | 0 | 0 |

### `poly_infer_flat` — N flat calls to generic functions using type inference (no [...] brackets)

- **Growth:** sublinear (axis: `calls`)
- **Top sub-phase scaling:** `parse.rex`: α=0.98 (max 62.2ms), `elab.e-elab-decls`: α=1.02 (max 51.4ms), `head.build`: α=-0.03 (max 16.1ms), `parse.sast`: α=0.86 (max 10.2ms), `lower.l-codegen`: α=0.93 (max 8.9ms)

| calls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **40.2** | 8.13 | 19.1 | 6.90 | 0.27 | 2.79 | 1.14 | 14 | 18 | 1 | 0 | 0 |
| 25 | **63.3** | 15.9 | 22.8 | 13.5 | 0.51 | 6.41 | 2.07 | 29 | 33 | 1 | 0 | 0 |
| 50 | **103.9** | 30.7 | 32.5 | 25.4 | 0.86 | 11.3 | 2.95 | 54 | 58 | 1 | 0 | 0 |
| 100 | **187.5** | 75.2 | 19.1 | 63.0 | 1.70 | 23.5 | 5.04 | 104 | 108 | 1 | 0 | 0 |

### `poly_explicit_flat` — Control for poly_infer_flat: same N flat generic calls with explicit [T]

- **Growth:** sublinear (axis: `calls`)
- **Top sub-phase scaling:** `parse.rex`: α=0.90 (max 71.5ms), `elab.e-elab-decls`: α=0.88 (max 48.2ms), `head.build`: α=0.09 (max 26.7ms), `parse.sast`: α=0.84 (max 11.5ms), `lower.l-codegen`: α=0.96 (max 9.1ms)

| calls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **53.8** | 11.2 | 21.1 | 8.93 | 0.28 | 2.90 | 1.45 | 14 | 18 | 1 | 10 | 0 |
| 25 | **80.3** | 19.2 | 19.5 | 17.5 | 0.47 | 6.03 | 2.12 | 29 | 33 | 1 | 25 | 0 |
| 50 | **120.2** | 36.9 | 33.3 | 31.1 | 1.02 | 11.6 | 3.48 | 54 | 58 | 1 | 50 | 0 |
| 100 | **214.1** | 86.6 | 19.1 | 61.0 | 1.65 | 37.5 | 6.01 | 104 | 108 | 1 | 100 | 0 |

### `poly_infer_nested` — Nested inferred generic calls (id (id (... x))) of depth D (tests 2^D re-elaboration)

- **Growth:** ~O(1) (axis: `depth`)
- **Top sub-phase scaling:** `head.build`: α=-0.07 (max 12.4ms), `elab.init`: α=-0.10 (max 1.4ms), `parse.rex`: α=0.17 (max 0.9ms), `elab.e-elab-decls`: α=0.35 (max 0.6ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **24.8** | 0.99 | 20.2 | 0.87 | 0.07 | 0.48 | 0.59 | 2 | 2 | 0 | 0 | 0 |
| 4 | **20.5** | 0.98 | 17.2 | 0.88 | 0.07 | 0.46 | 0.54 | 2 | 2 | 0 | 0 | 0 |
| 6 | **22.3** | 1.06 | 18.6 | 1.04 | 0.07 | 0.56 | 0.62 | 2 | 2 | 0 | 0 | 0 |
| 8 | **20.7** | 1.06 | 17.1 | 0.94 | 0.07 | 0.52 | 0.57 | 2 | 2 | 0 | 0 | 0 |
| 10 | **21.9** | 1.20 | 17.9 | 1.06 | 0.08 | 0.56 | 0.70 | 2 | 2 | 0 | 0 | 0 |
| 12 | **22.2** | 1.24 | 17.4 | 1.13 | 0.08 | 0.68 | 0.65 | 2 | 2 | 0 | 0 | 0 |

### `poly_explicit_nested` — Control for poly_infer_nested: nested explicit (id[nat] ...) of depth D

- **Growth:** ~O(1) (axis: `depth`)
- **Top sub-phase scaling:** `head.build`: α=-0.12 (max 12.6ms), `elab.init`: α=-0.07 (max 1.3ms), `parse.rex`: α=0.24 (max 1.2ms), `elab.e-elab-decls`: α=0.40 (max 0.8ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **25.3** | 1.10 | 20.9 | 0.96 | 0.07 | 0.55 | 0.65 | 2 | 2 | 0 | 0 | 0 |
| 4 | **23.4** | 1.34 | 19.1 | 0.96 | 0.07 | 0.48 | 0.62 | 2 | 2 | 0 | 0 | 0 |
| 6 | **21.0** | 1.21 | 17.2 | 1.07 | 0.07 | 0.56 | 0.58 | 2 | 2 | 0 | 0 | 0 |
| 8 | **20.7** | 1.32 | 16.7 | 1.05 | 0.07 | 0.53 | 0.60 | 2 | 2 | 0 | 0 | 0 |
| 10 | **21.0** | 1.45 | 16.7 | 1.21 | 0.07 | 0.57 | 0.63 | 2 | 2 | 0 | 0 | 0 |
| 12 | **29.2** | 1.63 | 23.6 | 1.35 | 0.10 | 0.60 | 0.66 | 2 | 2 | 0 | 0 | 0 |

### `poly_const_generics` — N distinct const-generic instantiations ctree[nat cmp_i] (stresses materialize-consts)

- **Growth:** sublinear (axis: `instantiations`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=0.72 (max 40.4ms), `parse.rex`: α=0.63 (max 30.9ms), `lower.l-codegen`: α=0.98 (max 15.1ms), `phase.materialize`: α=0.89 (max 13.4ms), `head.build`: α=-0.03 (max 12.2ms)

| instantiations | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **48.0** | 8.82 | 20.4 | 10.8 | 1.52 | 3.86 | 1.73 | 9 | 30 | 4 | 9 | 4 |
| 4 | **50.2** | 10.0 | 17.5 | 11.8 | 2.34 | 6.08 | 2.02 | 13 | 38 | 8 | 11 | 8 |
| 8 | **83.3** | 15.1 | 17.2 | 18.0 | 4.35 | 12.1 | 2.97 | 21 | 54 | 16 | 15 | 16 |
| 16 | **129.2** | 27.8 | 17.8 | 31.2 | 8.99 | 26.1 | 5.31 | 37 | 86 | 32 | 23 | 32 |
| 24 | **184.8** | 38.3 | 17.6 | 57.6 | 13.4 | 40.1 | 6.75 | 53 | 118 | 48 | 31 | 48 |

### `feature_record_fields` — Single nominal record with N named fields (generates 3N+1 derived entries)

- **Growth:** ~O(1) (axis: `fields`)
- **Top sub-phase scaling:** `head.build`: α=-0.04 (max 12.1ms), `elab.e-refine-types`: α=0.90 (max 8.4ms), `parse.rex`: α=0.62 (max 7.3ms), `elab.e-elab-decls`: α=0.42 (max 3.9ms), `elab.init`: α=-0.07 (max 1.4ms)

| fields | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **26.7** | 1.92 | 20.0 | 2.74 | 0.16 | 0.91 | 0.71 | 3 | 16 | 0 | 5 | 0 |
| 8 | **24.0** | 2.02 | 16.5 | 2.99 | 0.20 | 1.09 | 0.77 | 3 | 28 | 0 | 5 | 0 |
| 16 | **30.7** | 3.50 | 18.5 | 4.46 | 0.35 | 1.70 | 1.03 | 3 | 52 | 0 | 5 | 0 |
| 32 | **33.9** | 4.71 | 17.0 | 7.30 | 0.62 | 3.10 | 1.23 | 3 | 100 | 0 | 5 | 0 |
| 64 | **49.2** | 8.73 | 16.9 | 13.7 | 1.19 | 5.63 | 1.90 | 3 | 196 | 0 | 5 | 0 |

### `feature_record_count` — N distinct 4-field nominal records with construction and field updates

- **Growth:** ~O(N) (axis: `records`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.23 (max 118.4ms), `parse.rex`: α=1.02 (max 113.7ms), `elab.e-refine-types`: α=1.13 (max 78.1ms), `parse.sast`: α=0.92 (max 17.9ms), `lower.l-keys`: α=1.02 (max 13.8ms)

| records | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **61.9** | 13.6 | 19.6 | 15.5 | 0.93 | 5.00 | 1.98 | 20 | 150 | 0 | 2 | 0 |
| 25 | **121.2** | 28.6 | 17.6 | 40.6 | 4.36 | 21.4 | 3.90 | 50 | 375 | 0 | 2 | 0 |
| 50 | **237.4** | 60.8 | 18.7 | 103.2 | 4.92 | 31.8 | 7.32 | 100 | 750 | 0 | 2 | 0 |
| 100 | **497.7** | 146.5 | 20.3 | 228.4 | 9.54 | 77.8 | 14.5 | 200 | 1500 | 0 | 2 | 0 |

### `feature_sums_matching` — Payload sum + nullary enum with N variants and exhaustive pattern match

- **Growth:** sublinear (axis: `variants`)
- **Top sub-phase scaling:** `elab.e-refine-types`: α=1.10 (max 58.6ms), `parse.rex`: α=0.91 (max 33.1ms), `elab.e-derive-sums`: α=1.01 (max 20.7ms), `elab.e-elab-decls`: α=0.98 (max 17.2ms), `head.build`: α=0.02 (max 12.8ms)

| variants | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **34.3** | 3.65 | 20.1 | 6.92 | 0.31 | 1.84 | 1.00 | 12 | 45 | 0 | 6 | 0 |
| 8 | **39.7** | 5.62 | 17.8 | 10.6 | 0.50 | 2.63 | 1.32 | 20 | 85 | 0 | 10 | 0 |
| 16 | **71.2** | 10.2 | 18.8 | 21.7 | 0.90 | 4.96 | 1.94 | 36 | 165 | 0 | 18 | 0 |
| 32 | **113.9** | 20.0 | 18.1 | 59.6 | 1.75 | 10.3 | 3.23 | 68 | 325 | 0 | 34 | 0 |
| 64 | **214.2** | 41.1 | 19.6 | 108.4 | 3.69 | 21.8 | 5.96 | 132 | 645 | 0 | 66 | 0 |

### `feature_ufcs_chains` — Monomorphic and generic UFCS method chains of length N

- **Growth:** ~O(1) (axis: `chain_len`)
- **Top sub-phase scaling:** `head.build`: α=-0.02 (max 11.5ms), `elab.e-elab-decls`: α=0.71 (max 10.9ms), `parse.rex`: α=0.36 (max 4.5ms), `lower.l-codegen`: α=0.74 (max 2.7ms), `elab.init`: α=-0.00 (max 1.5ms)

| chain_len | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **28.7** | 2.76 | 19.1 | 4.05 | 0.16 | 1.44 | 0.77 | 6 | 14 | 1 | 2 | 0 |
| 25 | **28.2** | 2.91 | 17.1 | 5.17 | 0.19 | 1.75 | 0.87 | 6 | 14 | 1 | 2 | 0 |
| 50 | **42.5** | 4.05 | 18.8 | 11.7 | 0.33 | 2.80 | 1.01 | 6 | 14 | 1 | 2 | 0 |
| 100 | **42.6** | 5.69 | 17.5 | 12.7 | 0.41 | 4.46 | 1.35 | 6 | 14 | 1 | 2 | 0 |

### `feature_alias_depth` — Transparent type alias chain of depth D with UFCS method resolution

- **Growth:** ~O(1) (axis: `depth`)
- **Top sub-phase scaling:** `head.build`: α=-0.10 (max 12.4ms), `elab.init`: α=-0.06 (max 1.3ms), `elab.e-elab-decls`: α=0.15 (max 1.1ms), `parse.rex`: α=0.04 (max 1.0ms), `elab.e-refine-types`: α=0.27 (max 0.7ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | **26.0** | 1.38 | 20.4 | 2.03 | 0.10 | 0.70 | 0.63 | 4 | 8 | 0 | 5 | 0 |
| 2 | **21.9** | 1.27 | 16.8 | 2.03 | 0.10 | 0.64 | 0.64 | 5 | 9 | 0 | 5 | 0 |
| 4 | **22.6** | 1.37 | 16.6 | 2.50 | 0.11 | 0.74 | 0.63 | 7 | 11 | 0 | 5 | 0 |
| 6 | **23.1** | 1.55 | 16.8 | 2.89 | 0.12 | 0.70 | 0.67 | 9 | 13 | 0 | 5 | 0 |

### `feature_subtyping_joins` — Unannotated branch joins + union/pail/HOF subtyping over N distinct row types

- **Growth:** sublinear (axis: `types`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.78 (max 56.0ms), `elab.e-refine-types`: α=0.97 (max 13.6ms), `head.build`: α=-0.04 (max 11.8ms), `parse.rex`: α=0.76 (max 11.0ms), `elab.e-derive-sums`: α=0.97 (max 5.2ms)

| types | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **31.9** | 3.16 | 19.5 | 5.56 | 0.31 | 1.86 | 0.91 | 9 | 45 | 0 | 12 | 0 |
| 8 | **35.2** | 4.10 | 16.9 | 9.58 | 0.45 | 2.43 | 1.21 | 13 | 85 | 0 | 24 | 0 |
| 16 | **67.4** | 7.19 | 17.0 | 35.6 | 0.85 | 4.43 | 1.81 | 21 | 165 | 0 | 48 | 0 |
| 32 | **125.1** | 14.0 | 17.4 | 79.4 | 1.69 | 9.10 | 3.02 | 37 | 325 | 0 | 96 | 0 |

### `feature_closures_locals` — N sequential local bindings, N inline lambdas, bare-face lookup, and % loop

- **Growth:** sublinear (axis: `bindings`)
- **Top sub-phase scaling:** `parse.rex`: α=0.89 (max 46.3ms), `elab.e-elab-decls`: α=0.87 (max 23.7ms), `head.build`: α=-0.05 (max 11.8ms), `lower.l-codegen`: α=1.11 (max 8.9ms), `parse.sast`: α=0.72 (max 4.9ms)

| bindings | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **36.1** | 7.14 | 20.5 | 5.00 | 0.23 | 1.79 | 1.03 | 5 | 12 | 0 | 3 | 0 |
| 25 | **53.4** | 11.7 | 17.2 | 7.72 | 0.36 | 2.78 | 1.39 | 5 | 12 | 0 | 3 | 0 |
| 50 | **75.0** | 22.1 | 17.5 | 14.9 | 0.56 | 5.84 | 2.15 | 5 | 12 | 0 | 3 | 0 |
| 100 | **119.9** | 52.6 | 17.0 | 27.5 | 1.00 | 12.0 | 3.39 | 5 | 12 | 0 | 3 | 0 |

### `feature_import_surface` — Fixed 3-decl leaf module compiled over progressively larger import closures

- **Growth:** sublinear (axis: `visible_marks`)
- **Top sub-phase scaling:** `head.build`: α=0.71 (max 75.9ms), `elab.init`: α=1.13 (max 48.7ms), `parse.rex`: α=-0.03 (max 0.7ms), `elab.e-elab-decls`: α=-0.09 (max 0.7ms)

| tier | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| none | **24.0** | 1.13 | 19.2 | 1.79 | 0.10 | 0.60 | 0.65 | 3 | 10 | 0 | 4 | 0 |
| sys_types | **31.0** | 1.07 | 26.6 | 1.42 | 0.09 | 0.54 | 0.87 | 3 | 10 | 0 | 4 | 0 |
| types | **61.3** | 1.03 | 56.4 | 1.44 | 0.10 | 0.52 | 1.38 | 3 | 10 | 0 | 4 | 0 |
| stdlib_base | **93.8** | 1.04 | 87.6 | 1.42 | 0.09 | 0.53 | 2.66 | 3 | 10 | 0 | 4 | 0 |
| namespace | **113.6** | 1.03 | 106.7 | 1.41 | 0.08 | 0.50 | 3.50 | 3 | 10 | 0 | 4 | 0 |
| vanes | **134.5** | 1.09 | 127.2 | 1.53 | 0.10 | 0.50 | 3.37 | 3 | 10 | 0 | 4 | 0 |

### `feature_syntax_legacy` — Standard Foil syntax with N generic records + functions (baseline for ~~ next)

- **Growth:** ~O(N) (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=1.02 (max 93.7ms), `elab.e-elab-decls`: α=1.05 (max 56.8ms), `elab.e-refine-types`: α=0.92 (max 39.5ms), `parse.sast`: α=0.91 (max 15.5ms), `head.build`: α=0.05 (max 14.1ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **52.8** | 11.1 | 21.4 | 13.2 | 0.57 | 3.56 | 1.79 | 20 | 90 | 0 | 2 | 0 |
| 25 | **92.7** | 23.4 | 17.8 | 28.1 | 1.19 | 7.69 | 3.10 | 50 | 225 | 0 | 2 | 0 |
| 50 | **163.6** | 47.8 | 18.8 | 69.2 | 2.49 | 16.7 | 5.47 | 100 | 450 | 0 | 2 | 0 |
| 100 | **343.9** | 113.7 | 20.9 | 141.8 | 4.95 | 51.5 | 10.1 | 200 | 900 | 0 | 2 | 0 |

### `feature_syntax_next` — Equivalent Foil 1.0 (~~ next) syntax with N generic records + functions

- **Growth:** ~O(N) (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=1.04 (max 84.8ms), `elab.e-elab-decls`: α=1.11 (max 58.4ms), `elab.e-refine-types`: α=1.00 (max 41.2ms), `lower.l-keys`: α=1.40 (max 23.4ms), `parse.sast`: α=0.91 (max 23.1ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **51.4** | 11.3 | 20.8 | 12.3 | 0.57 | 3.46 | 1.67 | 20 | 90 | 0 | 2 | 0 |
| 25 | **89.9** | 22.3 | 17.7 | 26.5 | 1.16 | 7.81 | 3.10 | 50 | 225 | 0 | 2 | 0 |
| 50 | **161.3** | 46.2 | 18.6 | 70.5 | 2.43 | 16.9 | 5.84 | 100 | 450 | 0 | 2 | 0 |
| 100 | **349.6** | 113.8 | 21.2 | 145.8 | 5.08 | 53.5 | 10.4 | 200 | 900 | 0 | 2 | 0 |

