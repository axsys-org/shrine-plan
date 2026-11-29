# Foil Compiler Performance Metrics Report

- **Revision:** `87517c69e2a9` (dirty: `True`)
- **Timestamp (UTC):** `2026-11-28T22:34:35.224565+00:00`
- **Runtime:** `/nix/store/iwnp4khp5a5p08hi8cyhjlynwbpz6q1z-enki-pgo-0.1.0/bin/wisp`
- **Platform:** `macOS-26.3-arm64-arm-64bit-Mach-O` (`18` CPUs)
- **Mode:** iterations=3, warmup=1, quick=False

## Scaling Overview (How Compile Time Grows by Feature)

| Benchmark | Category | Axis | Range | Max Total (ms) | Marginal (ms/unit) | Upper α | Growth / Superlinear Hotspot | Dominant Phase |
| --- | --- | --- | --- | ---: | ---: | ---: | --- | --- |
| `scale_monomorphic` | baseline | decls | 10 → 200 | 272.5 | 1.24 | 0.89 | sublinear | `parse` (36.6%) |
| `poly_instantiations` | polymorphism | instantiations | 5 → 60 | 402.0 | 6.01 | 0.88 | sublinear | `elaborate` (50.8%) |
| `poly_nesting_depth` | polymorphism | depth | 1 → 12 | 109.0 | 6.69 | 1.17 | sublinear | `elaborate` (40.3%) |
| `poly_infer_flat` | polymorphism | calls | 10 → 100 | 213.8 | 1.85 | 0.88 | sublinear | `parse` (36.4%) |
| `poly_explicit_flat` | polymorphism | calls | 10 → 100 | 247.4 | 2.21 | 0.91 | sublinear | `parse` (36.4%) |
| `poly_infer_nested` | polymorphism | depth | 2 → 12 | 25.5 | -0.18 | 0.23 | ~O(1) | `imports_head` (82.6%) |
| `poly_explicit_nested` | polymorphism | depth | 2 → 12 | 25.1 | -0.29 | 0.03 | ~O(1) | `imports_head` (79.8%) |
| `poly_const_generics` | polymorphism | instantiations | 2 → 24 | 206.6 | 6.95 | 0.68 | sublinear | `elaborate` (32.6%) |
| `feature_record_fields` | features | fields | 4 → 64 | 73.2 | 0.70 | 0.59 | sublinear | `elaborate` (29.4%) |
| `feature_record_count` | features | records | 10 → 100 | 605.3 | 5.82 | 1.08 | ~O(N) | `elaborate` (48.7%) |
| `feature_sums_matching` | features | variants | 4 → 64 | 254.3 | 3.60 | 0.86 | sublinear | `elaborate` (54.2%) |
| `feature_ufcs_chains` | features | chain_len | 10 → 100 | 63.2 | 0.31 | 0.61 | ~O(1) | `imports_head` (49.5%) |
| `feature_alias_depth` | features | depth | 1 → 6 | 28.0 | -0.15 | 0.02 | ~O(1) | `imports_head` (72.1%) |
| `feature_subtyping_joins` | features | types | 4 → 32 | 159.5 | 4.34 | 1.05 | sublinear; `elab.e-elab-decls` α=1.63 | `elaborate` (60.9%) |
| `feature_closures_locals` | features | bindings | 10 → 100 | 129.2 | 0.98 | 0.63 | sublinear | `elaborate` (37.1%) |
| `feature_import_surface` | imports | visible_marks | none → vanes | 143.8 | 0.04 | 0.82 | sublinear | `imports_head` (93.9%) |
| `feature_syntax_legacy` | frontend | decls | 10 → 100 | 414.9 | 4.00 | 1.03 | ~O(N) | `elaborate` (44.4%) |
| `feature_syntax_next` | frontend | decls | 10 → 100 | 420.9 | 3.86 | 0.74 | sublinear | `elaborate` (41.1%) |

### Polymorphic Inference Overhead (Flat Calls)

| Calls | Explicit (ms) | Inferred (ms) | Ratio | Elab Explicit (ms) | Elab Inferred (ms) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | 49.0 | 47.1 | 0.96x | 10.4 | 8.89 |
| 25 | 83.7 | 74.3 | 0.89x | 20.7 | 17.3 |
| 50 | 132.0 | 116.1 | 0.88x | 53.1 | 46.3 |
| 100 | 247.4 | 213.8 | 0.86x | 87.8 | 64.3 |

### Polymorphic Inference Overhead (Nested Calls — Exponential Check)

| Depth | Explicit (ms) | Inferred (ms) | Ratio | Inferred Elab-Decls (ms) | Step Ratio (T_d / T_{d-2}) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | 28.0 | 27.2 | 0.97x | 0.40 | — |
| 4 | 23.5 | 22.8 | 0.97x | 0.40 | 0.84x |
| 6 | 24.0 | 22.8 | 0.95x | 0.43 | 1.00x |
| 8 | 24.8 | 23.1 | 0.93x | 0.53 | 1.01x |
| 10 | 24.4 | 23.0 | 0.94x | 0.58 | 1.00x |
| 12 | 25.1 | 25.5 | 1.01x | 0.65 | 1.11x |

### Import Surface Breakdown (Artifact Reload vs Head/World Scaling)

| Tier | Visible Marks | TypeWorld NS | `head.builtins` (ms) | `imports.resolve` (ms) | `head.build` (ms) | `elab.init` (ms) | Total (ms) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `none` | 207 | 33 | 7.48 | 0.00 | 14.5 | 1.37 | **28.8** |
| `sys_types` | 561 | 64 | 6.27 | 0.43 | 19.2 | 6.11 | **37.4** |
| `types` | 1393 | 179 | 6.12 | 0.19 | 43.3 | 14.3 | **69.6** |
| `stdlib_base` | 2592 | 228 | 6.12 | 1.13 | 60.8 | 40.4 | **116.8** |
| `namespace` | 3174 | 250 | 6.46 | 0.73 | 92.5 | 31.5 | **143.6** |
| `vanes` | 3401 | 267 | 6.31 | 0.30 | 81.9 | 49.2 | **143.8** |

### Syntax Frontend Comparison (Standard Rex vs Foil 1.0 `~~ next`)

| Decls | Legacy Total (ms) | `~~ next` Total (ms) | Legacy Rex+SAST (ms) | `~~ next` Rex+SAST (ms) | Parse Ratio |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | 54.9 | 73.5 | 11.3 | 12.7 | 1.13x |
| 25 | 105.9 | 115.6 | 37.0 | 41.8 | 1.13x |
| 50 | 203.4 | 252.5 | 50.3 | 65.2 | 1.30x |
| 100 | 414.9 | 420.9 | 119.5 | 124.7 | 1.04x |

## Real Corpus Module Phase Breakdown (Exclusive, Dependencies Pre-Cached)

| Module | LOC | Decls | Own Keys | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Unacct |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `sys/types` | 1850 | 206 | 391 | **886.0** | 258.2 (29%) | 24.2 (3%) | 429.1 (48%) | 19.1 (2%) | 110.1 (12%) | 36.7 (4%) | +2.3% |
| `sys/shrine` | 465 | 68 | 398 | **242.7** | 38.5 (16%) | 30.7 (13%) | 113.9 (47%) | 14.7 (6%) | 47.8 (20%) | 9.98 (4%) | +6.0% |
| `types` | 332 | 67 | 460 | **274.4** | 39.7 (14%) | 42.9 (16%) | 166.2 (61%) | 2.78 (1%) | 13.1 (5%) | 6.39 (2%) | +1.4% |
| `stdlib/json` | 339 | 27 | 97 | **228.1** | 46.2 (20%) | 70.1 (31%) | 70.2 (31%) | 1.88 (1%) | 29.1 (13%) | 7.37 (3%) | +1.1% |
| `stdlib/rex` | 232 | 38 | 38 | **166.4** | 48.5 (29%) | 55.6 (33%) | 30.3 (18%) | 1.01 (1%) | 11.6 (7%) | 4.78 (3%) | +9.0% |
| `stdlib/lint` | 1569 | 164 | 258 | **877.3** | 267.5 (30%) | 59.1 (7%) | 408.1 (47%) | 6.70 (1%) | 103.7 (12%) | 21.9 (2%) | +0.4% |
| `stdlib/base` | 5142 | 554 | 836 | **3,916.3** | 830.7 (21%) | 84.6 (2%) | 2,290.2 (58%) | 70.2 (2%) | 531.5 (14%) | 88.3 (2%) | +0.3% |
| `namespace` | 4960 | 362 | 612 | **3,522.3** | 725.3 (21%) | 141.3 (4%) | 2,060.6 (58%) | 73.2 (2%) | 424.4 (12%) | 91.5 (3%) | +0.1% |
| `vanes` | 1226 | 109 | 232 | **961.3** | 140.4 (15%) | 135.2 (14%) | 527.9 (55%) | 33.4 (3%) | 99.3 (10%) | 20.9 (2%) | +0.4% |
| `test_fixtures/perfbench` | 94 | 20 | 31 | **167.5** | 14.2 (8%) | 111.4 (66%) | 21.0 (13%) | 0.31 (0%) | 3.34 (2%) | 3.95 (2%) | +8.2% |
| `test_fixtures/bst` | 160 | 23 | 58 | **103.4** | 22.6 (22%) | 19.9 (19%) | 44.0 (43%) | 0.87 (1%) | 7.24 (7%) | 7.37 (7%) | +1.4% |
| `test_fixtures/map` | 52 | 8 | 29 | **65.3** | 7.58 (12%) | 37.8 (58%) | 11.8 (18%) | 1.77 (3%) | 3.23 (5%) | 2.84 (4%) | +0.3% |

### Corpus Fine-Grained Elaboration & Lowering Sub-Phases (ms)

| Module | rex | sast | head | e-init | refine | derive | elab-decls | wf | extend | mc-walk | l-keys | l-ir | l-cgen | overlays | sub-cache |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `sys/types` | 200.8 | 36.3 | 16.2 | 1.25 | 16.5 | 6.56 | 339.8 | 9.49 | 0.00 | 19.1 | 25.2 | 14.5 | 27.2 | 22 | 148 |
| `sys/shrine` | 19.4 | 3.61 | 19.7 | 4.71 | 45.8 | 6.30 | 19.2 | 22.0 | 0.00 | 14.7 | 8.83 | 5.10 | 6.16 | 14 | 16 |
| `types` | 33.1 | 4.84 | 27.0 | 9.47 | 89.8 | 8.04 | 7.98 | 53.4 | 0.00 | 2.78 | 3.05 | 0.34 | 0.61 | 8 | 8 |
| `stdlib/json` | 35.4 | 9.06 | 34.1 | 30.2 | 5.53 | 2.96 | 53.4 | 2.01 | 0.00 | 1.88 | 2.21 | 19.3 | 5.14 | 9 | 51 |
| `stdlib/rex` | 39.4 | 7.40 | 34.9 | 14.2 | 0.07 | 0.07 | 20.0 | 1.32 | 0.00 | 1.01 | 2.84 | 2.04 | 4.53 | 6 | 19 |
| `stdlib/lint` | 202.0 | 63.0 | 37.7 | 15.2 | 9.50 | 2.75 | 318.7 | 9.22 | 0.00 | 6.70 | 17.0 | 29.3 | 24.9 | 23 | 66 |
| `stdlib/base` | 678.2 | 110.3 | 56.3 | 21.1 | 30.9 | 14.5 | 1,923.5 | 39.6 | 0.00 | 70.2 | 93.3 | 162.4 | 139.7 | 210 | 391 |
| `namespace` | 598.4 | 106.4 | 86.4 | 48.5 | 87.3 | 8.26 | 1,690.1 | 32.3 | 0.01 | 73.2 | 71.9 | 149.6 | 135.7 | 261 | 177 |
| `vanes` | 118.1 | 17.0 | 95.0 | 34.1 | 31.9 | 3.80 | 442.4 | 8.68 | 0.00 | 33.4 | 11.1 | 45.0 | 15.5 | 99 | 99 |
| `test_fixtures/perfbench` | 11.9 | 1.38 | 76.1 | 27.8 | 0.98 | 0.42 | 12.4 | 1.00 | 0.00 | 0.31 | 0.88 | 0.72 | 0.61 | 4 | 12 |
| `test_fixtures/bst` | 18.3 | 3.11 | 12.5 | 1.21 | 2.45 | 1.12 | 19.5 | 0.87 | 0.00 | 0.87 | 1.46 | 1.08 | 2.94 | 0 | 12 |
| `test_fixtures/map` | 6.01 | 1.11 | 30.2 | 1.25 | 1.31 | 0.54 | 8.11 | 0.30 | 0.00 | 1.77 | 0.74 | 0.62 | 0.91 | 4 | 14 |

## Detailed Scaling Suite Breakdowns

### `scale_monomorphic` — N chained monomorphic nat->nat functions (baseline per-decl scaling)

- **Growth:** sublinear (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=1.08 (max 83.1ms), `elab.e-elab-decls`: α=1.02 (max 50.0ms), `head.build`: α=0.04 (max 17.7ms), `lower.l-keys`: α=1.17 (max 15.3ms), `parse.sast`: α=0.95 (max 13.3ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **36.0** | 4.66 | 24.3 | 4.20 | 0.17 | 1.85 | 0.92 | 10 | 10 | 0 | 3 | 0 |
| 25 | **58.8** | 10.9 | 21.8 | 7.94 | 0.32 | 4.16 | 1.21 | 25 | 25 | 0 | 3 | 0 |
| 50 | **79.3** | 20.5 | 21.8 | 15.7 | 0.64 | 9.15 | 1.79 | 50 | 50 | 0 | 3 | 0 |
| 100 | **128.2** | 46.9 | 21.2 | 30.9 | 1.21 | 20.0 | 3.18 | 100 | 100 | 0 | 3 | 0 |
| 200 | **272.5** | 99.9 | 25.4 | 84.4 | 2.39 | 65.7 | 6.84 | 200 | 200 | 0 | 3 | 0 |

### `poly_instantiations` — N distinct nominal types instantiated across generic box/pair/outcome + generic fns

- **Growth:** sublinear (axis: `instantiations`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.04 (max 151.9ms), `parse.rex`: α=0.92 (max 95.7ms), `elab.e-refine-types`: α=0.75 (max 20.9ms), `head.build`: α=0.05 (max 14.3ms), `parse.sast`: α=0.85 (max 13.5ms)

| instantiations | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 5 | **71.5** | 13.5 | 20.3 | 18.1 | 0.52 | 3.83 | 1.59 | 18 | 61 | 25 | 0 | 0 |
| 15 | **121.2** | 27.4 | 20.3 | 59.7 | 1.11 | 9.47 | 2.94 | 38 | 121 | 75 | 0 | 0 |
| 30 | **218.5** | 64.4 | 21.6 | 100.9 | 2.30 | 18.9 | 5.33 | 68 | 211 | 150 | 0 | 0 |
| 60 | **402.0** | 114.1 | 21.9 | 204.3 | 4.15 | 52.8 | 9.11 | 128 | 391 | 300 | 0 | 0 |

### `poly_nesting_depth` — Nested generic type applications box[box[...box[nat]...]] of depth D

- **Growth:** sublinear (axis: `depth`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.18 (max 26.7ms), `parse.rex`: α=0.89 (max 17.4ms), `head.build`: α=-0.07 (max 16.4ms), `parse.sast`: α=0.67 (max 2.5ms), `elab.init`: α=-0.06 (max 1.4ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | **35.4** | 2.63 | 26.5 | 3.58 | 0.14 | 1.12 | 0.77 | 6 | 10 | 1 | 0 | 0 |
| 2 | **31.6** | 3.26 | 20.5 | 4.18 | 0.14 | 1.31 | 0.81 | 8 | 12 | 2 | 0 | 0 |
| 4 | **38.3** | 5.49 | 20.7 | 8.09 | 0.18 | 1.86 | 1.01 | 12 | 16 | 4 | 0 | 0 |
| 6 | **48.1** | 8.13 | 20.7 | 13.7 | 0.23 | 2.59 | 1.48 | 16 | 20 | 6 | 0 | 0 |
| 8 | **69.6** | 12.5 | 20.0 | 21.1 | 0.28 | 3.22 | 1.66 | 20 | 24 | 8 | 0 | 0 |
| 12 | **109.0** | 21.2 | 21.4 | 43.9 | 0.36 | 5.09 | 2.37 | 28 | 32 | 12 | 0 | 0 |

### `poly_infer_flat` — N flat calls to generic functions using type inference (no [...] brackets)

- **Growth:** sublinear (axis: `calls`)
- **Top sub-phase scaling:** `parse.rex`: α=0.85 (max 50.8ms), `elab.e-elab-decls`: α=0.97 (max 50.1ms), `head.build`: α=0.01 (max 14.6ms), `parse.sast`: α=0.84 (max 10.3ms), `lower.l-codegen`: α=0.97 (max 9.3ms)

| calls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **47.1** | 9.23 | 23.3 | 8.89 | 0.31 | 3.15 | 1.35 | 14 | 18 | 1 | 10 | 0 |
| 25 | **74.3** | 16.7 | 19.7 | 17.3 | 0.54 | 6.18 | 1.76 | 29 | 33 | 1 | 25 | 0 |
| 50 | **116.1** | 31.6 | 20.3 | 46.3 | 0.99 | 12.7 | 2.74 | 54 | 58 | 1 | 50 | 0 |
| 100 | **213.8** | 77.7 | 22.5 | 64.3 | 2.26 | 42.3 | 4.83 | 104 | 108 | 1 | 100 | 0 |

### `poly_explicit_flat` — Control for poly_infer_flat: same N flat generic calls with explicit [T]

- **Growth:** sublinear (axis: `calls`)
- **Top sub-phase scaling:** `parse.rex`: α=0.95 (max 75.2ms), `elab.e-elab-decls`: α=1.05 (max 72.5ms), `head.build`: α=-0.00 (max 13.8ms), `parse.sast`: α=0.86 (max 11.3ms), `lower.l-codegen`: α=1.00 (max 8.9ms)

| calls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **49.0** | 10.7 | 22.4 | 10.4 | 0.28 | 2.72 | 1.17 | 14 | 18 | 1 | 10 | 0 |
| 25 | **83.7** | 21.8 | 21.1 | 20.7 | 0.53 | 6.40 | 2.04 | 29 | 33 | 1 | 25 | 0 |
| 50 | **132.0** | 40.2 | 20.9 | 53.1 | 1.00 | 12.8 | 3.60 | 54 | 58 | 1 | 50 | 0 |
| 100 | **247.4** | 90.1 | 21.4 | 87.8 | 2.02 | 27.1 | 5.96 | 104 | 108 | 1 | 100 | 0 |

### `poly_infer_nested` — Nested inferred generic calls (id (id (... x))) of depth D (tests 2^D re-elaboration)

- **Growth:** ~O(1) (axis: `depth`)
- **Top sub-phase scaling:** `head.build`: α=-0.08 (max 14.5ms), `elab.init`: α=-0.09 (max 1.5ms), `parse.rex`: α=0.17 (max 1.0ms), `elab.e-elab-decls`: α=0.28 (max 0.7ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **27.2** | 1.11 | 23.7 | 0.98 | 0.07 | 0.55 | 0.59 | 2 | 2 | 0 | 0 | 0 |
| 4 | **22.8** | 0.97 | 19.1 | 0.92 | 0.07 | 0.51 | 0.59 | 2 | 2 | 0 | 0 | 0 |
| 6 | **22.8** | 1.04 | 19.3 | 0.89 | 0.08 | 0.50 | 0.57 | 2 | 2 | 0 | 0 | 0 |
| 8 | **23.1** | 1.07 | 19.2 | 1.03 | 0.08 | 0.52 | 0.56 | 2 | 2 | 0 | 0 | 0 |
| 10 | **23.0** | 1.14 | 19.1 | 1.06 | 0.08 | 0.60 | 0.60 | 2 | 2 | 0 | 0 | 0 |
| 12 | **25.5** | 1.44 | 21.0 | 1.14 | 0.09 | 0.61 | 0.57 | 2 | 2 | 0 | 0 | 0 |

### `poly_explicit_nested` — Control for poly_infer_nested: nested explicit (id[nat] ...) of depth D

- **Growth:** ~O(1) (axis: `depth`)
- **Top sub-phase scaling:** `head.build`: α=-0.11 (max 15.4ms), `elab.init`: α=-0.08 (max 1.4ms), `parse.rex`: α=0.28 (max 1.2ms), `elab.e-elab-decls`: α=0.46 (max 1.0ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **28.0** | 1.16 | 24.3 | 0.98 | 0.07 | 0.51 | 0.58 | 2 | 2 | 0 | 0 | 0 |
| 4 | **23.5** | 1.08 | 19.9 | 1.11 | 0.07 | 0.50 | 0.57 | 2 | 2 | 0 | 0 | 0 |
| 6 | **24.0** | 1.54 | 19.7 | 1.06 | 0.07 | 0.50 | 0.64 | 2 | 2 | 0 | 0 | 0 |
| 8 | **24.8** | 1.40 | 19.9 | 1.24 | 0.08 | 0.58 | 0.67 | 2 | 2 | 0 | 0 | 0 |
| 10 | **24.4** | 1.51 | 19.5 | 1.64 | 0.09 | 0.63 | 0.62 | 2 | 2 | 0 | 0 | 0 |
| 12 | **25.1** | 1.71 | 20.0 | 1.49 | 0.09 | 0.60 | 0.62 | 2 | 2 | 0 | 0 | 0 |

### `poly_const_generics` — N distinct const-generic instantiations ctree[nat cmp_i] (stresses materialize-consts)

- **Growth:** sublinear (axis: `instantiations`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=0.72 (max 57.1ms), `parse.rex`: α=0.61 (max 32.4ms), `lower.l-codegen`: α=1.19 (max 26.7ms), `phase.materialize`: α=0.95 (max 15.4ms), `head.build`: α=-0.02 (max 13.7ms)

| instantiations | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **53.7** | 9.20 | 22.2 | 13.6 | 1.42 | 3.56 | 1.53 | 9 | 30 | 4 | 11 | 4 |
| 4 | **70.3** | 10.8 | 19.4 | 15.2 | 2.71 | 6.75 | 2.12 | 13 | 38 | 8 | 15 | 8 |
| 8 | **96.4** | 16.5 | 19.5 | 22.5 | 5.10 | 13.6 | 2.96 | 21 | 54 | 16 | 23 | 16 |
| 16 | **143.8** | 28.2 | 20.0 | 38.3 | 9.97 | 28.4 | 4.95 | 37 | 86 | 32 | 39 | 32 |
| 24 | **206.6** | 39.8 | 19.9 | 67.4 | 15.4 | 56.2 | 6.44 | 53 | 118 | 48 | 55 | 48 |

### `feature_record_fields` — Single nominal record with N named fields (generates 3N+1 derived entries)

- **Growth:** sublinear (axis: `fields`)
- **Top sub-phase scaling:** `head.build`: α=-0.04 (max 14.2ms), `elab.e-refine-types`: α=0.98 (max 12.1ms), `parse.rex`: α=0.62 (max 7.8ms), `elab.e-elab-decls`: α=0.49 (max 7.6ms), `lower.l-keys`: α=0.76 (max 1.5ms)

| fields | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **31.2** | 2.06 | 22.9 | 3.82 | 0.17 | 1.00 | 0.76 | 3 | 16 | 0 | 9 | 0 |
| 8 | **28.9** | 2.14 | 19.9 | 4.17 | 0.24 | 1.18 | 0.83 | 3 | 28 | 0 | 13 | 0 |
| 16 | **32.4** | 3.03 | 19.5 | 6.04 | 0.40 | 1.94 | 0.92 | 3 | 52 | 0 | 21 | 0 |
| 32 | **42.4** | 5.24 | 20.1 | 11.1 | 0.75 | 3.11 | 1.29 | 3 | 100 | 0 | 37 | 0 |
| 64 | **73.2** | 9.29 | 20.1 | 21.5 | 1.50 | 6.18 | 1.97 | 3 | 196 | 0 | 69 | 0 |

### `feature_record_count` — N distinct 4-field nominal records with construction and field updates

- **Growth:** ~O(N) (axis: `records`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.19 (max 165.1ms), `parse.rex`: α=1.03 (max 121.5ms), `elab.e-refine-types`: α=1.05 (max 89.3ms), `parse.sast`: α=0.96 (max 17.5ms), `lower.l-keys`: α=1.09 (max 17.0ms)

| records | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **81.9** | 14.3 | 25.1 | 22.6 | 1.22 | 5.64 | 2.53 | 20 | 150 | 0 | 4 | 0 |
| 25 | **146.1** | 32.0 | 20.5 | 67.7 | 2.78 | 16.4 | 3.96 | 50 | 375 | 0 | 4 | 0 |
| 50 | **285.8** | 73.3 | 20.9 | 129.8 | 5.55 | 38.7 | 7.34 | 100 | 750 | 0 | 4 | 0 |
| 100 | **605.3** | 156.3 | 22.6 | 294.5 | 11.5 | 108.9 | 14.0 | 200 | 1500 | 0 | 4 | 0 |

### `feature_sums_matching` — Payload sum + nullary enum with N variants and exhaustive pattern match

- **Growth:** sublinear (axis: `variants`)
- **Top sub-phase scaling:** `elab.e-refine-types`: α=1.05 (max 53.1ms), `parse.rex`: α=0.93 (max 35.8ms), `elab.e-derive-sums`: α=1.01 (max 30.2ms), `elab.e-elab-decls`: α=0.98 (max 24.0ms), `head.build`: α=0.04 (max 14.8ms)

| variants | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **38.1** | 3.89 | 21.9 | 8.41 | 0.36 | 1.81 | 1.02 | 12 | 45 | 0 | 10 | 0 |
| 8 | **44.4** | 5.45 | 19.7 | 13.3 | 0.55 | 2.77 | 1.35 | 20 | 85 | 0 | 18 | 0 |
| 16 | **76.8** | 10.5 | 19.5 | 27.1 | 1.10 | 5.32 | 1.91 | 36 | 165 | 0 | 34 | 0 |
| 32 | **126.5** | 20.7 | 20.2 | 68.9 | 2.22 | 10.8 | 3.21 | 68 | 325 | 0 | 66 | 0 |
| 64 | **254.3** | 54.7 | 22.1 | 137.9 | 4.58 | 23.6 | 6.22 | 132 | 645 | 0 | 130 | 0 |

### `feature_ufcs_chains` — Monomorphic and generic UFCS method chains of length N

- **Growth:** ~O(1) (axis: `chain_len`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=0.67 (max 18.0ms), `head.build`: α=-0.08 (max 14.3ms), `parse.rex`: α=0.31 (max 4.4ms), `lower.l-codegen`: α=0.71 (max 2.6ms), `elab.init`: α=-0.10 (max 1.5ms)

| chain_len | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **35.2** | 3.00 | 23.0 | 5.92 | 0.21 | 1.53 | 0.99 | 6 | 14 | 1 | 2 | 0 |
| 25 | **34.1** | 2.97 | 19.6 | 7.74 | 0.30 | 1.90 | 0.92 | 6 | 14 | 1 | 2 | 0 |
| 50 | **41.3** | 4.40 | 19.7 | 12.0 | 0.39 | 2.80 | 1.10 | 6 | 14 | 1 | 2 | 0 |
| 100 | **63.2** | 5.50 | 31.3 | 20.0 | 0.64 | 4.57 | 1.29 | 6 | 14 | 1 | 2 | 0 |

### `feature_alias_depth` — Transparent type alias chain of depth D with UFCS method resolution

- **Growth:** ~O(1) (axis: `depth`)
- **Top sub-phase scaling:** `head.build`: α=-0.05 (max 14.0ms), `elab.e-elab-decls`: α=0.26 (max 1.8ms), `elab.init`: α=-0.11 (max 1.4ms), `parse.rex`: α=0.08 (max 1.1ms), `elab.e-refine-types`: α=0.30 (max 0.8ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | **28.7** | 1.49 | 22.8 | 2.68 | 0.11 | 0.73 | 0.76 | 4 | 8 | 0 | 5 | 0 |
| 2 | **25.2** | 1.28 | 19.3 | 2.59 | 0.10 | 0.62 | 0.65 | 5 | 9 | 0 | 5 | 0 |
| 4 | **27.7** | 1.53 | 19.8 | 3.85 | 0.12 | 0.66 | 0.65 | 7 | 11 | 0 | 5 | 0 |
| 6 | **28.0** | 1.59 | 20.2 | 4.45 | 0.12 | 0.72 | 0.74 | 9 | 13 | 0 | 5 | 0 |

### `feature_subtyping_joins` — Unannotated branch joins + union/pail/HOF subtyping over N distinct row types

- **Growth:** sublinear (axis: `types`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.63 (max 67.6ms), `elab.e-refine-types`: α=0.97 (max 16.4ms), `head.build`: α=-0.08 (max 14.5ms), `parse.rex`: α=0.73 (max 12.0ms), `elab.e-derive-sums`: α=0.97 (max 7.1ms)

| types | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **38.0** | 3.52 | 23.4 | 7.35 | 0.35 | 1.96 | 0.99 | 9 | 45 | 0 | 12 | 0 |
| 8 | **60.3** | 4.64 | 19.9 | 12.7 | 0.58 | 2.75 | 1.17 | 13 | 85 | 0 | 24 | 0 |
| 16 | **76.8** | 7.84 | 19.2 | 29.7 | 1.13 | 4.75 | 1.79 | 21 | 165 | 0 | 48 | 0 |
| 32 | **159.5** | 27.4 | 19.3 | 97.2 | 2.09 | 9.38 | 2.96 | 37 | 325 | 0 | 96 | 0 |

### `feature_closures_locals` — N sequential local bindings, N inline lambdas, bare-face lookup, and % loop

- **Growth:** sublinear (axis: `bindings`)
- **Top sub-phase scaling:** `parse.rex`: α=0.77 (max 37.5ms), `elab.e-elab-decls`: α=0.87 (max 31.6ms), `head.build`: α=-0.09 (max 13.9ms), `lower.l-codegen`: α=1.06 (max 8.7ms), `parse.sast`: α=0.66 (max 4.7ms)

| bindings | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **40.8** | 7.88 | 22.9 | 6.36 | 0.29 | 1.90 | 1.08 | 5 | 12 | 0 | 12 | 0 |
| 25 | **48.5** | 13.0 | 20.4 | 9.67 | 0.37 | 2.76 | 1.44 | 5 | 12 | 0 | 27 | 0 |
| 50 | **83.5** | 24.3 | 19.8 | 17.6 | 0.64 | 5.38 | 2.10 | 5 | 12 | 0 | 52 | 0 |
| 100 | **129.2** | 43.9 | 18.6 | 47.9 | 1.07 | 11.8 | 3.85 | 5 | 12 | 0 | 102 | 0 |

### `feature_import_surface` — Fixed 3-decl leaf module compiled over progressively larger import closures

- **Growth:** sublinear (axis: `visible_marks`)
- **Top sub-phase scaling:** `head.build`: α=0.67 (max 92.5ms), `elab.init`: α=1.21 (max 49.2ms), `elab.e-elab-decls`: α=0.21 (max 1.3ms), `parse.rex`: α=-0.06 (max 0.8ms), `elab.e-refine-types`: α=0.08 (max 0.7ms)

| tier | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| none | **28.8** | 1.24 | 23.4 | 1.98 | 0.13 | 0.68 | 0.70 | 3 | 10 | 0 | 4 | 0 |
| sys_types | **37.4** | 1.23 | 32.1 | 2.08 | 0.11 | 0.62 | 0.84 | 3 | 10 | 0 | 4 | 0 |
| types | **69.6** | 1.09 | 63.8 | 2.36 | 0.13 | 0.60 | 1.31 | 3 | 10 | 0 | 4 | 0 |
| stdlib_base | **116.8** | 1.13 | 109.1 | 2.82 | 0.11 | 0.57 | 2.37 | 3 | 10 | 0 | 4 | 0 |
| namespace | **143.6** | 1.06 | 130.6 | 2.75 | 0.12 | 0.60 | 3.71 | 3 | 10 | 0 | 4 | 0 |
| vanes | **143.8** | 1.09 | 135.0 | 2.89 | 0.11 | 0.56 | 3.19 | 3 | 10 | 0 | 4 | 0 |

### `feature_syntax_legacy` — Standard Foil syntax with N generic records + functions (baseline for ~~ next)

- **Growth:** ~O(N) (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=0.99 (max 98.6ms), `elab.e-elab-decls`: α=1.14 (max 87.2ms), `elab.e-refine-types`: α=1.10 (max 59.9ms), `head.build`: α=0.13 (max 20.8ms), `parse.sast`: α=0.94 (max 15.5ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **54.9** | 11.3 | 21.5 | 15.5 | 0.65 | 3.72 | 1.78 | 20 | 90 | 0 | 2 | 0 |
| 25 | **105.9** | 37.0 | 20.3 | 34.0 | 1.45 | 9.37 | 3.26 | 50 | 225 | 0 | 2 | 0 |
| 50 | **203.4** | 50.3 | 28.0 | 84.3 | 3.03 | 26.3 | 5.77 | 100 | 450 | 0 | 2 | 0 |
| 100 | **414.9** | 119.5 | 23.1 | 184.2 | 5.99 | 72.7 | 10.0 | 200 | 900 | 0 | 2 | 0 |

### `feature_syntax_next` — Equivalent Foil 1.0 (~~ next) syntax with N generic records + functions

- **Growth:** sublinear (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=0.99 (max 95.5ms), `elab.e-elab-decls`: α=1.15 (max 84.2ms), `elab.e-refine-types`: α=1.03 (max 46.6ms), `head.build`: α=-0.15 (max 24.3ms), `parse.sast`: α=0.82 (max 23.5ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **73.5** | 12.7 | 34.1 | 14.8 | 0.68 | 3.71 | 2.13 | 20 | 90 | 0 | 2 | 0 |
| 25 | **115.6** | 41.8 | 21.4 | 36.2 | 1.48 | 10.7 | 3.39 | 50 | 225 | 0 | 2 | 0 |
| 50 | **252.5** | 65.2 | 21.7 | 94.4 | 3.97 | 29.6 | 5.78 | 100 | 450 | 0 | 2 | 0 |
| 100 | **420.9** | 124.7 | 24.5 | 172.9 | 6.10 | 57.5 | 10.5 | 200 | 900 | 0 | 2 | 0 |

