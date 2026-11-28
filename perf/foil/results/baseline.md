# Foil Compiler Performance Metrics Report

- **Revision:** `782e5a533f93` (dirty: `True`)
- **Timestamp (UTC):** `2026-11-28T21:32:58.495794+00:00`
- **Runtime:** `/nix/store/iwnp4khp5a5p08hi8cyhjlynwbpz6q1z-enki-pgo-0.1.0/bin/wisp`
- **Platform:** `macOS-26.3-arm64-arm-64bit-Mach-O` (`18` CPUs)
- **Mode:** iterations=3, warmup=1, quick=False

## Instrumentation Overhead Verification

| Benchmark | Uninstrumented (ms) | Instrumented (ms) | Delta (ms) | Overhead |
| --- | ---: | ---: | ---: | ---: |
| `scale_monomorphic:100` | 212.2 | 211.5 | -0.65 | -0.31% |
| `poly_instantiations:30` | 362.9 | 346.6 | -16.28 | -4.49% |
| `corpus_bst` | 152.6 | 163.3 | 10.6 | +6.96% |

## Scaling Overview (How Compile Time Grows by Feature)

| Benchmark | Category | Axis | Range | Max Total (ms) | Marginal (ms/unit) | Upper α | Growth / Superlinear Hotspot | Dominant Phase |
| --- | --- | --- | --- | ---: | ---: | ---: | --- | --- |
| `scale_monomorphic` | baseline | decls | 10 → 200 | 416.8 | 1.95 | 0.96 | sublinear | `parse` (28.6%) |
| `poly_instantiations` | polymorphism | instantiations | 5 → 60 | 717.6 | 11.25 | 1.06 | sublinear | `elaborate` (47.7%) |
| `poly_nesting_depth` | polymorphism | depth | 1 → 12 | 154.3 | 10.22 | 0.99 | sublinear | `elaborate` (47.6%) |
| `poly_infer_flat` | polymorphism | calls | 10 → 100 | 345.5 | 2.89 | 0.90 | sublinear | `elaborate` (33.0%) |
| `poly_explicit_flat` | polymorphism | calls | 10 → 100 | 385.5 | 3.51 | 0.92 | sublinear | `elaborate` (32.9%) |
| `poly_infer_nested` | polymorphism | depth | 2 → 12 | 516.1 | 48.25 | 5.33 | EXPONENTIAL in elab (~1.83^N, R²=0.984) | `elaborate` (94.3%) |
| `poly_explicit_nested` | polymorphism | depth | 2 → 12 | 31.8 | -0.15 | 0.08 | ~O(1) | `imports_head` (71.2%) |
| `poly_const_generics` | polymorphism | instantiations | 2 → 24 | 370.0 | 12.90 | 0.78 | sublinear | `lower` (27.7%) |
| `feature_record_fields` | features | fields | 4 → 64 | 105.9 | 1.12 | 0.44 | sublinear | `elaborate` (35.1%) |
| `feature_record_count` | features | records | 10 → 100 | 1,156.3 | 11.57 | 1.11 | ~O(N) | `elaborate` (35.3%) |
| `feature_sums_matching` | features | variants | 4 → 64 | 541.1 | 8.05 | 0.99 | ~O(N) | `lower` (34.4%) |
| `feature_ufcs_chains` | features | chain_len | 10 → 100 | 94.3 | 0.53 | 0.41 | sublinear | `elaborate` (37.4%) |
| `feature_alias_depth` | features | depth | 1 → 6 | 34.7 | -0.21 | 0.14 | ~O(1) | `imports_head` (67.2%) |
| `feature_subtyping_joins` | features | types | 4 → 32 | 235.3 | 6.58 | 1.02 | sublinear; `elab.e-elab-decls` α=1.53 | `elaborate` (42.9%) |
| `feature_closures_locals` | features | bindings | 10 → 100 | 203.6 | 1.69 | 0.86 | sublinear | `parse` (35.2%) |
| `feature_import_surface` | imports | visible_marks | none → vanes | 209.4 | 0.05 | -3.04 | sublinear | `imports_head` (91.2%) |
| `feature_syntax_legacy` | frontend | decls | 10 → 100 | 709.1 | 6.94 | 1.08 | ~O(N) | `elaborate` (30.7%) |
| `feature_syntax_next` | frontend | decls | 10 → 100 | 698.9 | 6.77 | 1.07 | ~O(N); `elab.e-wf` α=1.45 | `elaborate` (31.5%) |

### Polymorphic Inference Overhead (Flat Calls)

| Calls | Explicit (ms) | Inferred (ms) | Ratio | Elab Explicit (ms) | Elab Inferred (ms) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | 69.3 | 85.5 | 1.23x | 14.2 | 12.6 |
| 25 | 124.2 | 121.7 | 0.98x | 30.8 | 29.0 |
| 50 | 203.5 | 185.7 | 0.91x | 57.6 | 51.9 |
| 100 | 385.5 | 345.5 | 0.90x | 126.8 | 114.0 |

### Polymorphic Inference Overhead (Nested Calls — Exponential Check)

| Depth | Explicit (ms) | Inferred (ms) | Ratio | Inferred Elab-Decls (ms) | Step Ratio (T_d / T_{d-2}) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | 33.3 | 33.6 | 1.01x | 0.86 | — |
| 4 | 29.5 | 34.2 | 1.16x | 1.99 | 1.02x |
| 6 | 30.0 | 36.2 | 1.21x | 6.95 | 1.06x |
| 8 | 30.8 | 58.4 | 1.90x | 27.8 | 1.61x |
| 10 | 30.7 | 154.3 | 5.03x | 122.9 | 2.64x |
| 12 | 31.8 | 516.1 | 16.22x | 486.0 | 3.34x |

### Import Surface Breakdown (Artifact Reload vs Head/World Scaling)

| Tier | Visible Marks | TypeWorld NS | `head.builtins` (ms) | `imports.resolve` (ms) | `head.build` (ms) | `elab.init` (ms) | Total (ms) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `none` | 207 | 33 | 9.28 | 0.00 | 13.7 | 1.79 | **34.1** |
| `sys_types` | 561 | 64 | 8.45 | 80.0 | 20.4 | 7.51 | **124.7** |
| `types` | 1393 | 179 | 8.26 | 15.2 | 49.9 | 18.0 | **100.5** |
| `stdlib_base` | 2592 | 228 | 9.85 | 338.1 | 90.5 | 33.9 | **499.1** |
| `namespace` | 3174 | 250 | 8.34 | 137.7 | 98.6 | 39.1 | **300.0** |
| `vanes` | 3401 | 267 | 9.65 | 29.2 | 97.6 | 39.1 | **209.4** |

### Syntax Frontend Comparison (Standard Rex vs Foil 1.0 `~~ next`)

| Decls | Legacy Total (ms) | `~~ next` Total (ms) | Legacy Rex+SAST (ms) | `~~ next` Rex+SAST (ms) | Parse Ratio |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | 84.3 | 89.3 | 15.4 | 16.6 | 1.08x |
| 25 | 162.8 | 176.6 | 32.9 | 34.3 | 1.04x |
| 50 | 334.8 | 333.0 | 80.5 | 83.3 | 1.04x |
| 100 | 709.1 | 698.9 | 170.0 | 156.9 | 0.92x |

## Real Corpus Module Phase Breakdown (Exclusive, Dependencies Pre-Cached)

| Module | LOC | Decls | Own Keys | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Unacct |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `sys/types` | 1850 | 206 | 391 | **1,609.0** | 381.8 (24%) | 93.2 (6%) | 689.0 (43%) | 160.9 (10%) | 233.3 (14%) | 43.7 (3%) | +0.4% |
| `sys/shrine` | 465 | 68 | 398 | **429.1** | 39.7 (9%) | 61.7 (14%) | 125.6 (29%) | 93.4 (22%) | 106.3 (25%) | 5.49 (1%) | +2.4% |
| `types` | 332 | 67 | 460 | **390.5** | 52.7 (14%) | 78.9 (20%) | 175.4 (45%) | 13.6 (3%) | 80.4 (21%) | 3.35 (1%) | +0.2% |
| `stdlib/json` | 339 | 27 | 97 | **400.3** | 81.0 (20%) | 69.0 (17%) | 184.6 (46%) | 17.1 (4%) | 36.3 (9%) | 4.72 (1%) | +1.8% |
| `stdlib/rex` | 232 | 38 | 38 | **237.1** | 63.6 (27%) | 87.1 (37%) | 50.9 (21%) | 10.0 (4%) | 19.0 (8%) | 2.70 (1%) | +1.8% |
| `stdlib/lint` | 1569 | 164 | 258 | **1,793.8** | 460.7 (26%) | 147.8 (8%) | 816.8 (46%) | 61.4 (3%) | 195.5 (11%) | 16.5 (1%) | +5.3% |
| `stdlib/base` | 5142 | 554 | 836 | **8,026.9** | 1,958.0 (24%) | 453.3 (6%) | 3,969.5 (49%) | 482.3 (6%) | 1,099.0 (14%) | 82.7 (1%) | -0.2% |
| `namespace` | 4960 | 362 | 612 | **7,269.9** | 1,774.1 (24%) | 297.7 (4%) | 3,658.1 (50%) | 495.9 (7%) | 935.8 (13%) | 44.1 (1%) | +1.0% |
| `vanes` | 1226 | 109 | 232 | **1,750.5** | 261.7 (15%) | 231.2 (13%) | 844.0 (48%) | 137.5 (8%) | 189.5 (11%) | 35.2 (2%) | +2.9% |
| `test_fixtures/perfbench` | 94 | 20 | 31 | **554.4** | 11.4 (2%) | 476.5 (86%) | 25.7 (5%) | 13.4 (2%) | 6.40 (1%) | 0.53 (0%) | -0.0% |
| `test_fixtures/bst` | 160 | 23 | 58 | **201.0** | 57.8 (29%) | 33.6 (17%) | 46.1 (23%) | 20.0 (10%) | 38.3 (19%) | 6.42 (3%) | -0.5% |
| `test_fixtures/map` | 52 | 8 | 29 | **104.2** | 20.9 (20%) | 26.0 (25%) | 15.7 (15%) | 26.0 (25%) | 8.73 (8%) | 0.66 (1%) | +6.4% |

### Corpus Fine-Grained Elaboration & Lowering Sub-Phases (ms)

| Module | rex | sast | head | e-init | refine | derive | elab-decls | wf | extend | mc-walk | l-keys | l-ir | l-cgen | overlays | sub-cache |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `sys/types` | 338.4 | 33.7 | 83.3 | 1.61 | 14.2 | 6.44 | 595.6 | 11.1 | 0.00 | 160.9 | 154.9 | 12.6 | 27.8 | 22 | 299 |
| `sys/shrine` | 34.3 | 3.91 | 34.4 | 5.87 | 47.3 | 6.89 | 25.4 | 25.7 | 0.00 | 93.4 | 82.8 | 3.04 | 6.33 | 14 | 42 |
| `types` | 46.1 | 5.09 | 44.2 | 11.7 | 91.3 | 9.23 | 11.4 | 56.2 | 0.00 | 13.6 | 70.0 | 0.31 | 0.61 | 8 | 21 |
| `stdlib/json` | 69.9 | 9.48 | 42.7 | 17.5 | 5.84 | 3.15 | 151.5 | 2.16 | 0.00 | 17.1 | 21.7 | 5.64 | 5.58 | 9 | 109 |
| `stdlib/rex` | 54.6 | 7.45 | 46.0 | 32.6 | 0.07 | 0.08 | 39.8 | 1.71 | 0.00 | 10.0 | 10.5 | 1.72 | 4.69 | 6 | 45 |
| `stdlib/lint` | 380.1 | 69.4 | 119.2 | 19.5 | 9.91 | 1.61 | 730.3 | 12.6 | 0.00 | 61.4 | 101.9 | 34.8 | 42.6 | 23 | 163 |
| `stdlib/base` | 1,806.1 | 100.1 | 415.4 | 28.6 | 33.7 | 16.3 | 3,530.8 | 65.8 | 0.00 | 482.3 | 477.9 | 306.9 | 158.7 | 210 | 749 |
| `namespace` | 1,625.0 | 113.4 | 250.2 | 37.6 | 91.2 | 8.04 | 3,224.6 | 43.8 | 0.00 | 495.9 | 428.5 | 277.4 | 130.9 | 261 | 566 |
| `vanes` | 235.3 | 21.0 | 150.8 | 69.9 | 16.0 | 4.38 | 761.0 | 10.6 | 0.00 | 137.5 | 99.4 | 57.1 | 19.5 | 99 | 221 |
| `test_fixtures/perfbench` | 9.34 | 1.57 | 99.9 | 57.9 | 1.04 | 0.35 | 17.1 | 1.17 | 0.00 | 13.4 | 3.79 | 0.64 | 0.66 | 4 | 27 |
| `test_fixtures/bst` | 53.0 | 3.49 | 22.3 | 1.80 | 2.75 | 1.16 | 36.8 | 1.03 | 0.00 | 20.0 | 32.1 | 0.95 | 3.43 | 0 | 21 |
| `test_fixtures/map` | 18.7 | 1.22 | 15.6 | 1.86 | 1.37 | 0.51 | 12.0 | 0.32 | 0.00 | 26.0 | 6.20 | 0.49 | 0.98 | 4 | 20 |

## Detailed Scaling Suite Breakdowns

### `scale_monomorphic` — N chained monomorphic nat->nat functions (baseline per-decl scaling)

- **Growth:** sublinear (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=1.05 (max 102.7ms), `head.build`: α=0.61 (max 91.7ms), `elab.e-elab-decls`: α=1.06 (max 80.9ms), `lower.l-keys`: α=1.17 (max 41.8ms), `phase.materialize`: α=0.50 (max 15.2ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **46.2** | 5.38 | 27.8 | 5.37 | 3.51 | 2.56 | 0.18 | 10 | 10 | 0 | 4 | 0 |
| 25 | **71.1** | 11.2 | 26.8 | 11.0 | 3.96 | 5.72 | 0.39 | 25 | 25 | 0 | 4 | 0 |
| 50 | **109.9** | 22.8 | 35.3 | 21.7 | 5.49 | 25.2 | 0.69 | 50 | 50 | 0 | 4 | 0 |
| 100 | **204.7** | 50.4 | 64.3 | 48.2 | 8.84 | 30.3 | 1.34 | 100 | 100 | 0 | 4 | 0 |
| 200 | **416.8** | 119.2 | 101.9 | 106.1 | 15.2 | 76.2 | 2.74 | 200 | 200 | 0 | 4 | 0 |

### `poly_instantiations` — N distinct nominal types instantiated across generic box/pair/outcome + generic fns

- **Growth:** sublinear (axis: `instantiations`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.10 (max 272.3ms), `parse.rex`: α=0.95 (max 140.8ms), `lower.l-keys`: α=1.00 (max 76.1ms), `head.build`: α=0.45 (max 53.5ms), `elab.e-refine-types`: α=0.91 (max 40.0ms)

| instantiations | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 5 | **98.7** | 15.3 | 27.2 | 25.0 | 5.82 | 9.96 | 0.55 | 18 | 61 | 25 | 31 | 0 |
| 15 | **199.7** | 38.2 | 34.2 | 81.5 | 9.37 | 23.6 | 1.33 | 38 | 121 | 75 | 81 | 0 |
| 30 | **344.1** | 70.9 | 53.3 | 143.4 | 14.6 | 57.6 | 2.83 | 68 | 211 | 150 | 156 | 0 |
| 60 | **717.6** | 173.4 | 71.0 | 342.5 | 27.1 | 109.4 | 4.93 | 128 | 391 | 300 | 306 | 0 |

### `poly_nesting_depth` — Nested generic type applications box[box[...box[nat]...]] of depth D

- **Growth:** sublinear (axis: `depth`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.18 (max 41.7ms), `parse.rex`: α=0.86 (max 23.7ms), `head.build`: α=0.07 (max 19.3ms), `phase.materialize`: α=0.31 (max 7.3ms), `lower.l-keys`: α=0.84 (max 7.3ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | **41.9** | 3.56 | 28.4 | 3.99 | 3.26 | 1.72 | 0.14 | 6 | 10 | 1 | 4 | 0 |
| 2 | **40.0** | 4.02 | 24.6 | 5.01 | 3.19 | 2.04 | 0.17 | 8 | 12 | 2 | 5 | 0 |
| 4 | **64.7** | 7.53 | 25.0 | 10.6 | 3.77 | 3.37 | 0.31 | 12 | 16 | 4 | 7 | 0 |
| 6 | **78.6** | 10.4 | 39.6 | 18.6 | 4.50 | 4.90 | 0.47 | 16 | 20 | 6 | 9 | 0 |
| 8 | **94.5** | 15.4 | 26.9 | 27.1 | 4.99 | 6.66 | 0.72 | 20 | 24 | 8 | 11 | 0 |
| 12 | **154.3** | 27.8 | 29.7 | 73.5 | 7.33 | 10.7 | 1.35 | 28 | 32 | 12 | 15 | 0 |

### `poly_infer_flat` — N flat calls to generic functions using type inference (no [...] brackets)

- **Growth:** sublinear (axis: `calls`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=0.98 (max 99.1ms), `parse.rex`: α=0.84 (max 87.5ms), `head.build`: α=0.29 (max 43.2ms), `lower.l-keys`: α=1.06 (max 33.9ms), `phase.materialize`: α=0.53 (max 15.7ms)

| calls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **85.5** | 14.9 | 39.2 | 12.6 | 4.57 | 5.11 | 0.39 | 14 | 18 | 1 | 14 | 0 |
| 25 | **121.7** | 26.2 | 47.7 | 29.0 | 6.17 | 12.2 | 0.79 | 29 | 33 | 1 | 29 | 0 |
| 50 | **185.7** | 49.0 | 52.1 | 51.9 | 9.14 | 21.3 | 1.48 | 54 | 58 | 1 | 54 | 0 |
| 100 | **345.5** | 101.2 | 53.3 | 114.0 | 15.7 | 56.5 | 2.83 | 104 | 108 | 1 | 104 | 0 |

### `poly_explicit_flat` — Control for poly_infer_flat: same N flat generic calls with explicit [T]

- **Growth:** sublinear (axis: `calls`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=0.97 (max 111.3ms), `parse.rex`: α=0.90 (max 100.9ms), `head.build`: α=0.51 (max 59.8ms), `lower.l-keys`: α=0.97 (max 27.7ms), `phase.materialize`: α=0.55 (max 15.7ms)

| calls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **69.3** | 14.6 | 28.8 | 14.2 | 4.35 | 5.50 | 0.49 | 14 | 18 | 1 | 14 | 0 |
| 25 | **124.2** | 45.1 | 30.2 | 30.8 | 6.45 | 10.9 | 1.05 | 29 | 33 | 1 | 29 | 0 |
| 50 | **203.5** | 64.8 | 36.3 | 57.6 | 9.33 | 21.2 | 1.87 | 54 | 58 | 1 | 54 | 0 |
| 100 | **385.5** | 115.6 | 69.5 | 126.8 | 15.7 | 51.5 | 3.69 | 104 | 108 | 1 | 104 | 0 |

### `poly_infer_nested` — Nested inferred generic calls (id (id (... x))) of depth D (tests 2^D re-elaboration)

- **Growth:** EXPONENTIAL in elab (~1.83^N, R²=0.984) (axis: `depth`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=3.47 (max 486.0ms), `head.build`: α=-0.07 (max 14.6ms), `phase.materialize`: α=-0.07 (max 3.2ms), `elab.init`: α=-0.10 (max 2.0ms), `parse.rex`: α=0.16 (max 1.2ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **33.6** | 1.31 | 26.1 | 1.43 | 3.20 | 0.70 | 0.06 | 2 | 2 | 0 | 2 | 0 |
| 4 | **34.2** | 1.32 | 24.0 | 2.53 | 2.75 | 0.70 | 0.06 | 2 | 2 | 0 | 2 | 0 |
| 6 | **36.2** | 1.38 | 23.0 | 7.53 | 2.76 | 0.72 | 0.06 | 2 | 2 | 0 | 2 | 0 |
| 8 | **58.4** | 1.45 | 23.2 | 28.6 | 2.83 | 0.82 | 0.07 | 2 | 2 | 0 | 2 | 0 |
| 10 | **154.3** | 1.62 | 23.5 | 123.8 | 2.80 | 0.82 | 0.07 | 2 | 2 | 0 | 2 | 0 |
| 12 | **516.1** | 1.63 | 22.2 | 486.6 | 2.72 | 0.84 | 0.07 | 2 | 2 | 0 | 2 | 0 |

### `poly_explicit_nested` — Control for poly_infer_nested: nested explicit (id[nat] ...) of depth D

- **Growth:** ~O(1) (axis: `depth`)
- **Top sub-phase scaling:** `head.build`: α=-0.07 (max 14.8ms), `phase.materialize`: α=-0.01 (max 2.9ms), `elab.init`: α=-0.05 (max 1.9ms), `elab.e-elab-decls`: α=0.55 (max 1.8ms), `parse.rex`: α=0.30 (max 1.7ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **33.3** | 1.39 | 26.4 | 1.19 | 2.89 | 0.63 | 0.06 | 2 | 2 | 0 | 2 | 0 |
| 4 | **29.5** | 1.43 | 22.6 | 1.31 | 2.72 | 0.67 | 0.08 | 2 | 2 | 0 | 2 | 0 |
| 6 | **30.0** | 1.57 | 22.9 | 1.51 | 2.76 | 0.72 | 0.08 | 2 | 2 | 0 | 2 | 0 |
| 8 | **30.8** | 1.73 | 23.1 | 1.89 | 2.78 | 0.78 | 0.09 | 2 | 2 | 0 | 2 | 0 |
| 10 | **30.7** | 1.86 | 22.5 | 2.10 | 2.79 | 0.85 | 0.10 | 2 | 2 | 0 | 2 | 0 |
| 12 | **31.8** | 2.12 | 22.7 | 2.35 | 2.81 | 0.88 | 0.11 | 2 | 2 | 0 | 2 | 0 |

### `poly_const_generics` — N distinct const-generic instantiations ctree[nat cmp_i] (stresses materialize-consts)

- **Growth:** sublinear (axis: `instantiations`)
- **Top sub-phase scaling:** `phase.materialize`: α=0.87 (max 80.1ms), `lower.l-keys`: α=0.98 (max 69.8ms), `elab.e-elab-decls`: α=0.69 (max 66.4ms), `parse.rex`: α=0.73 (max 50.1ms), `head.build`: α=0.32 (max 39.9ms)

| instantiations | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **86.2** | 11.4 | 28.9 | 16.5 | 9.82 | 8.73 | 0.45 | 9 | 30 | 4 | 18 | 4 |
| 4 | **110.9** | 15.1 | 25.4 | 22.2 | 15.8 | 16.3 | 0.64 | 13 | 38 | 8 | 24 | 8 |
| 8 | **156.8** | 23.9 | 28.2 | 33.1 | 26.7 | 29.5 | 0.90 | 21 | 54 | 16 | 36 | 16 |
| 16 | **265.6** | 55.1 | 33.2 | 55.5 | 60.7 | 60.2 | 1.53 | 37 | 86 | 32 | 60 | 32 |
| 24 | **370.0** | 58.0 | 49.8 | 77.2 | 80.1 | 102.6 | 2.07 | 53 | 118 | 48 | 84 | 48 |

### `feature_record_fields` — Single nominal record with N named fields (generates 3N+1 derived entries)

- **Growth:** sublinear (axis: `fields`)
- **Top sub-phase scaling:** `elab.e-refine-types`: α=1.18 (max 24.7ms), `lower.l-keys`: α=1.00 (max 20.2ms), `head.build`: α=-0.03 (max 14.3ms), `parse.rex`: α=0.62 (max 11.4ms), `elab.e-elab-decls`: α=0.52 (max 10.6ms)

| fields | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **38.9** | 2.70 | 25.7 | 4.55 | 3.53 | 2.20 | 0.12 | 3 | 16 | 0 | 11 | 0 |
| 8 | **39.2** | 3.08 | 23.1 | 4.91 | 3.41 | 3.11 | 0.14 | 3 | 28 | 0 | 15 | 0 |
| 16 | **57.8** | 4.38 | 22.4 | 7.42 | 4.18 | 6.18 | 0.20 | 3 | 52 | 0 | 23 | 0 |
| 32 | **73.2** | 7.17 | 22.8 | 13.1 | 5.16 | 12.3 | 0.31 | 3 | 100 | 0 | 39 | 0 |
| 64 | **105.9** | 12.9 | 22.8 | 37.2 | 7.49 | 25.2 | 0.53 | 3 | 196 | 0 | 71 | 0 |

### `feature_record_count` — N distinct 4-field nominal records with construction and field updates

- **Growth:** ~O(N) (axis: `records`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.17 (max 267.8ms), `lower.l-keys`: α=1.19 (max 265.2ms), `parse.rex`: α=0.86 (max 196.1ms), `elab.e-refine-types`: α=1.11 (max 95.2ms), `head.build`: α=0.73 (max 93.3ms)

| records | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **115.1** | 31.0 | 27.1 | 28.0 | 7.08 | 20.4 | 0.65 | 20 | 150 | 0 | 16 | 0 |
| 25 | **280.3** | 48.1 | 37.4 | 93.9 | 15.2 | 77.2 | 1.50 | 50 | 375 | 0 | 31 | 0 |
| 50 | **536.5** | 105.0 | 52.2 | 183.3 | 26.2 | 158.6 | 3.00 | 100 | 750 | 0 | 56 | 0 |
| 100 | **1,156.3** | 220.8 | 103.7 | 407.8 | 62.8 | 355.0 | 6.62 | 200 | 1500 | 0 | 106 | 0 |

### `feature_sums_matching` — Payload sum + nullary enum with N variants and exhaustive pattern match

- **Growth:** ~O(N) (axis: `variants`)
- **Top sub-phase scaling:** `lower.l-keys`: α=1.26 (max 151.2ms), `head.build`: α=0.56 (max 71.2ms), `elab.e-refine-types`: α=1.10 (max 65.0ms), `parse.rex`: α=0.95 (max 64.0ms), `elab.e-elab-decls`: α=1.11 (max 42.4ms)

| variants | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **58.4** | 5.56 | 30.1 | 8.67 | 4.32 | 6.38 | 0.19 | 12 | 45 | 0 | 11 | 0 |
| 8 | **82.7** | 8.50 | 28.3 | 14.5 | 4.60 | 11.8 | 0.29 | 20 | 85 | 0 | 19 | 0 |
| 16 | **137.0** | 16.3 | 49.8 | 29.6 | 7.00 | 31.4 | 0.53 | 36 | 165 | 0 | 35 | 0 |
| 32 | **253.4** | 30.5 | 65.3 | 64.4 | 12.3 | 66.7 | 0.94 | 68 | 325 | 0 | 67 | 0 |
| 64 | **541.1** | 75.9 | 90.3 | 172.7 | 20.3 | 185.9 | 1.74 | 132 | 645 | 0 | 131 | 0 |

### `feature_ufcs_chains` — Monomorphic and generic UFCS method chains of length N

- **Growth:** sublinear (axis: `chain_len`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=0.72 (max 33.2ms), `head.build`: α=-0.04 (max 15.0ms), `parse.rex`: α=0.40 (max 8.5ms), `phase.materialize`: α=0.25 (max 6.7ms), `lower.l-keys`: α=0.46 (max 4.8ms)

| chain_len | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **46.9** | 4.22 | 26.5 | 8.35 | 3.74 | 2.88 | 0.20 | 6 | 14 | 1 | 7 | 0 |
| 25 | **49.8** | 4.89 | 22.9 | 11.9 | 4.14 | 3.77 | 0.19 | 6 | 14 | 1 | 7 | 0 |
| 50 | **71.1** | 6.42 | 23.2 | 19.1 | 4.82 | 5.32 | 0.23 | 6 | 14 | 1 | 7 | 0 |
| 100 | **94.3** | 9.75 | 23.4 | 35.3 | 6.73 | 8.70 | 0.33 | 6 | 14 | 1 | 7 | 0 |

### `feature_alias_depth` — Transparent type alias chain of depth D with UFCS method resolution

- **Growth:** ~O(1) (axis: `depth`)
- **Top sub-phase scaling:** `head.build`: α=-0.04 (max 14.5ms), `phase.materialize`: α=-0.05 (max 3.1ms), `elab.e-elab-decls`: α=0.18 (max 2.1ms), `elab.init`: α=-0.06 (max 1.8ms), `parse.rex`: α=0.10 (max 1.7ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | **35.8** | 1.82 | 25.5 | 2.91 | 3.13 | 1.20 | 0.09 | 4 | 8 | 0 | 7 | 0 |
| 2 | **32.5** | 1.76 | 23.2 | 3.00 | 2.82 | 1.15 | 0.08 | 5 | 9 | 0 | 7 | 0 |
| 4 | **32.7** | 1.89 | 22.7 | 3.58 | 2.81 | 1.22 | 0.09 | 7 | 11 | 0 | 7 | 0 |
| 6 | **34.7** | 2.23 | 23.3 | 4.43 | 2.86 | 1.47 | 0.11 | 9 | 13 | 0 | 7 | 0 |

### `feature_subtyping_joins` — Unannotated branch joins + union/pail/HOF subtyping over N distinct row types

- **Growth:** sublinear (axis: `types`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.53 (max 70.0ms), `lower.l-keys`: α=1.22 (max 56.3ms), `parse.rex`: α=0.87 (max 20.9ms), `head.build`: α=0.13 (max 20.5ms), `phase.materialize`: α=0.72 (max 19.3ms)

| types | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **51.1** | 4.59 | 27.6 | 7.97 | 4.31 | 6.01 | 0.18 | 9 | 45 | 0 | 20 | 0 |
| 8 | **71.0** | 5.96 | 24.8 | 13.4 | 5.18 | 10.6 | 0.23 | 13 | 85 | 0 | 36 | 0 |
| 16 | **115.9** | 22.7 | 27.8 | 32.3 | 8.81 | 24.1 | 0.39 | 21 | 165 | 0 | 68 | 0 |
| 32 | **235.3** | 20.3 | 30.2 | 100.9 | 19.3 | 63.7 | 0.66 | 37 | 325 | 0 | 132 | 0 |

### `feature_closures_locals` — N sequential local bindings, N inline lambdas, bare-face lookup, and % loop

- **Growth:** sublinear (axis: `bindings`)
- **Top sub-phase scaling:** `parse.rex`: α=0.90 (max 63.7ms), `elab.e-elab-decls`: α=0.90 (max 57.4ms), `lower.l-codegen`: α=1.36 (max 15.2ms), `head.build`: α=-0.04 (max 14.2ms), `phase.materialize`: α=0.44 (max 11.4ms)

| bindings | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **51.6** | 9.04 | 25.0 | 9.08 | 4.03 | 3.11 | 0.33 | 5 | 12 | 0 | 21 | 0 |
| 25 | **77.0** | 18.0 | 23.7 | 17.3 | 5.21 | 5.38 | 0.66 | 5 | 12 | 0 | 36 | 0 |
| 50 | **111.9** | 30.4 | 22.1 | 29.8 | 6.82 | 21.2 | 1.11 | 5 | 12 | 0 | 61 | 0 |
| 100 | **203.6** | 71.6 | 23.2 | 61.5 | 11.4 | 20.1 | 2.11 | 5 | 12 | 0 | 111 | 0 |

### `feature_import_surface` — Fixed 3-decl leaf module compiled over progressively larger import closures

- **Growth:** sublinear (axis: `visible_marks`)
- **Top sub-phase scaling:** `head.build`: α=0.76 (max 98.6ms), `elab.init`: α=1.09 (max 39.1ms), `phase.materialize`: α=0.51 (max 10.6ms), `elab.e-elab-decls`: α=0.21 (max 1.9ms), `parse.rex`: α=0.01 (max 1.5ms)

| tier | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| none | **34.1** | 1.56 | 25.4 | 2.37 | 3.08 | 1.23 | 0.07 | 3 | 10 | 0 | 6 | 0 |
| sys_types | **124.7** | 1.52 | 116.0 | 2.52 | 2.85 | 1.16 | 0.07 | 3 | 10 | 0 | 6 | 0 |
| types | **100.5** | 1.46 | 91.2 | 2.97 | 3.27 | 1.12 | 0.07 | 3 | 10 | 0 | 6 | 0 |
| stdlib_base | **499.1** | 2.00 | 481.6 | 3.78 | 10.0 | 1.51 | 0.08 | 3 | 10 | 0 | 6 | 0 |
| namespace | **300.0** | 1.49 | 282.9 | 3.72 | 10.4 | 1.21 | 0.07 | 3 | 10 | 0 | 6 | 0 |
| vanes | **209.4** | 1.50 | 190.9 | 3.31 | 10.6 | 1.16 | 0.07 | 3 | 10 | 0 | 6 | 0 |

### `feature_syntax_legacy` — Standard Foil syntax with N generic records + functions (baseline for ~~ next)

- **Growth:** ~O(N) (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=1.09 (max 149.4ms), `lower.l-keys`: α=1.14 (max 132.8ms), `elab.e-elab-decls`: α=1.17 (max 115.4ms), `head.build`: α=0.73 (max 88.3ms), `elab.e-refine-types`: α=1.12 (max 57.8ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **84.3** | 15.4 | 25.4 | 15.6 | 5.53 | 12.3 | 0.46 | 20 | 90 | 0 | 14 | 0 |
| 25 | **162.8** | 32.9 | 45.1 | 39.8 | 10.1 | 32.3 | 1.05 | 50 | 225 | 0 | 29 | 0 |
| 50 | **334.8** | 80.5 | 62.6 | 84.3 | 31.8 | 71.9 | 2.08 | 100 | 450 | 0 | 54 | 0 |
| 100 | **709.1** | 170.0 | 97.7 | 218.0 | 33.8 | 185.5 | 4.11 | 200 | 900 | 0 | 104 | 0 |

### `feature_syntax_next` — Equivalent Foil 1.0 (~~ next) syntax with N generic records + functions

- **Growth:** ~O(N) (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=0.99 (max 129.4ms), `lower.l-keys`: α=1.12 (max 125.1ms), `elab.e-elab-decls`: α=1.16 (max 110.8ms), `head.build`: α=0.67 (max 89.0ms), `elab.e-refine-types`: α=1.01 (max 49.5ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **89.3** | 16.6 | 26.8 | 17.0 | 5.57 | 12.7 | 0.47 | 20 | 90 | 0 | 14 | 0 |
| 25 | **176.6** | 34.3 | 46.3 | 40.0 | 10.1 | 45.0 | 1.12 | 50 | 225 | 0 | 29 | 0 |
| 50 | **333.0** | 83.3 | 49.7 | 99.2 | 17.8 | 81.6 | 2.12 | 100 | 450 | 0 | 54 | 0 |
| 100 | **698.9** | 156.9 | 110.5 | 219.9 | 33.5 | 183.4 | 4.28 | 200 | 900 | 0 | 104 | 0 |

