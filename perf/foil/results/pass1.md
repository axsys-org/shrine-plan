# Foil Compiler Performance Metrics Report

- **Revision:** `14bc91eefd08` (dirty: `True`)
- **Timestamp (UTC):** `2026-11-28T22:12:07.864002+00:00`
- **Runtime:** `/nix/store/iwnp4khp5a5p08hi8cyhjlynwbpz6q1z-enki-pgo-0.1.0/bin/wisp`
- **Platform:** `macOS-26.3-arm64-arm-64bit-Mach-O` (`18` CPUs)
- **Mode:** iterations=3, warmup=1, quick=False

## Scaling Overview (How Compile Time Grows by Feature)

| Benchmark | Category | Axis | Range | Max Total (ms) | Marginal (ms/unit) | Upper α | Growth / Superlinear Hotspot | Dominant Phase |
| --- | --- | --- | --- | ---: | ---: | ---: | --- | --- |
| `scale_monomorphic` | baseline | decls | 10 → 200 | 323.9 | 1.50 | 0.89 | sublinear | `parse` (37.2%) |
| `poly_instantiations` | polymorphism | instantiations | 5 → 60 | 561.3 | 8.75 | 0.94 | sublinear | `elaborate` (53.4%) |
| `poly_nesting_depth` | polymorphism | depth | 1 → 12 | 152.6 | 10.71 | 1.17 | sublinear | `elaborate` (55.8%) |
| `poly_infer_flat` | polymorphism | calls | 10 → 100 | 329.3 | 3.00 | 0.92 | sublinear | `elaborate` (37.6%) |
| `poly_explicit_flat` | polymorphism | calls | 10 → 100 | 385.8 | 3.58 | 0.97 | sublinear | `elaborate` (39.5%) |
| `poly_infer_nested` | polymorphism | depth | 2 → 12 | 28.5 | -0.92 | 0.07 | ~O(1) | `imports_head` (79.8%) |
| `poly_explicit_nested` | polymorphism | depth | 2 → 12 | 32.1 | -1.28 | 0.25 | ~O(1) | `imports_head` (76.4%) |
| `poly_const_generics` | polymorphism | instantiations | 2 → 24 | 272.2 | 8.91 | 0.72 | sublinear | `elaborate` (34.5%) |
| `feature_record_fields` | features | fields | 4 → 64 | 93.0 | 0.93 | 0.62 | sublinear | `elaborate` (31.0%) |
| `feature_record_count` | features | records | 10 → 100 | 930.4 | 9.13 | 1.21 | ~O(N) | `elaborate` (47.0%) |
| `feature_sums_matching` | features | variants | 4 → 64 | 313.3 | 4.22 | 0.82 | sublinear | `elaborate` (54.1%) |
| `feature_ufcs_chains` | features | chain_len | 10 → 100 | 91.4 | 0.54 | 0.17 | sublinear | `elaborate` (42.1%) |
| `feature_alias_depth` | features | depth | 1 → 6 | 33.8 | -0.66 | 0.18 | ~O(1) | `imports_head` (68.2%) |
| `feature_subtyping_joins` | features | types | 4 → 32 | 176.4 | 4.71 | 0.98 | sublinear; `elab.e-elab-decls` α=1.53 | `elaborate` (61.9%) |
| `feature_closures_locals` | features | bindings | 10 → 100 | 204.2 | 1.71 | 0.92 | sublinear | `elaborate` (39.9%) |
| `feature_import_surface` | imports | visible_marks | none → vanes | 175.3 | 0.04 | 0.89 | sublinear | `imports_head` (94.1%) |
| `feature_syntax_legacy` | frontend | decls | 10 → 100 | 586.4 | 5.69 | 1.16 | ~O(N) | `elaborate` (41.3%) |
| `feature_syntax_next` | frontend | decls | 10 → 100 | 552.6 | 5.33 | 1.10 | ~O(N) | `elaborate` (42.8%) |

### Polymorphic Inference Overhead (Flat Calls)

| Calls | Explicit (ms) | Inferred (ms) | Ratio | Elab Explicit (ms) | Elab Inferred (ms) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | 64.0 | 58.9 | 0.92x | 15.4 | 13.7 |
| 25 | 123.6 | 97.7 | 0.79x | 36.2 | 30.4 |
| 50 | 197.2 | 173.5 | 0.88x | 76.7 | 70.1 |
| 100 | 385.8 | 329.3 | 0.85x | 152.2 | 123.7 |

### Polymorphic Inference Overhead (Nested Calls — Exponential Check)

| Depth | Explicit (ms) | Inferred (ms) | Ratio | Inferred Elab-Decls (ms) | Step Ratio (T_d / T_{d-2}) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | 44.9 | 37.7 | 0.84x | 0.73 | — |
| 4 | 27.3 | 28.2 | 1.03x | 0.72 | 0.75x |
| 6 | 29.4 | 30.1 | 1.02x | 0.87 | 1.07x |
| 8 | 29.0 | 27.7 | 0.96x | 1.10 | 0.92x |
| 10 | 29.6 | 27.0 | 0.91x | 1.24 | 0.98x |
| 12 | 32.1 | 28.5 | 0.89x | 1.58 | 1.05x |

### Import Surface Breakdown (Artifact Reload vs Head/World Scaling)

| Tier | Visible Marks | TypeWorld NS | `head.builtins` (ms) | `imports.resolve` (ms) | `head.build` (ms) | `elab.init` (ms) | Total (ms) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `none` | 207 | 33 | 7.93 | 0.00 | 15.7 | 2.24 | **35.9** |
| `sys_types` | 561 | 64 | 6.94 | 0.46 | 20.6 | 7.75 | **42.0** |
| `types` | 1393 | 179 | 6.95 | 0.21 | 37.1 | 18.9 | **83.4** |
| `stdlib_base` | 2592 | 228 | 6.57 | 1.25 | 85.6 | 32.4 | **136.4** |
| `namespace` | 3174 | 250 | 8.26 | 0.80 | 88.5 | 55.8 | **158.8** |
| `vanes` | 3401 | 267 | 6.62 | 0.34 | 112.2 | 59.1 | **175.3** |

### Syntax Frontend Comparison (Standard Rex vs Foil 1.0 `~~ next`)

| Decls | Legacy Total (ms) | `~~ next` Total (ms) | Legacy Rex+SAST (ms) | `~~ next` Rex+SAST (ms) | Parse Ratio |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | 73.9 | 73.1 | 16.7 | 18.8 | 1.12x |
| 25 | 138.9 | 178.6 | 38.4 | 45.9 | 1.19x |
| 50 | 263.3 | 256.8 | 79.1 | 92.8 | 1.17x |
| 100 | 586.4 | 552.6 | 198.4 | 181.2 | 0.91x |

## Real Corpus Module Phase Breakdown (Exclusive, Dependencies Pre-Cached)

| Module | LOC | Decls | Own Keys | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Unacct |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `sys/types` | 1850 | 206 | 391 | **1,460.9** | 411.8 (28%) | 26.4 (2%) | 731.5 (50%) | 25.7 (2%) | 158.4 (11%) | 56.4 (4%) | +4.3% |
| `sys/shrine` | 465 | 68 | 398 | **323.1** | 61.0 (19%) | 39.9 (12%) | 141.0 (44%) | 17.9 (6%) | 39.4 (12%) | 11.7 (4%) | +4.5% |
| `types` | 332 | 67 | 460 | **372.3** | 59.2 (16%) | 49.2 (13%) | 214.0 (57%) | 3.06 (1%) | 14.8 (4%) | 7.26 (2%) | +11.3% |
| `stdlib/json` | 339 | 27 | 97 | **377.5** | 83.8 (22%) | 61.1 (16%) | 186.8 (49%) | 1.85 (0%) | 16.6 (4%) | 8.31 (2%) | +5.4% |
| `stdlib/rex` | 232 | 38 | 38 | **225.5** | 54.4 (24%) | 80.5 (36%) | 57.5 (26%) | 1.05 (0%) | 13.1 (6%) | 5.19 (2%) | +6.2% |
| `stdlib/lint` | 1569 | 164 | 258 | **1,587.8** | 467.1 (29%) | 70.5 (4%) | 881.5 (56%) | 7.38 (0%) | 119.2 (8%) | 26.0 (2%) | +0.5% |
| `stdlib/base` | 5142 | 554 | 836 | **6,408.8** | 1,838.1 (29%) | 110.6 (2%) | 3,603.1 (56%) | 71.0 (1%) | 545.0 (8%) | 110.4 (2%) | +1.8% |
| `namespace` | 4960 | 362 | 612 | **5,393.6** | 1,445.2 (27%) | 129.3 (2%) | 3,209.3 (60%) | 69.2 (1%) | 433.5 (8%) | 79.4 (1%) | +0.5% |
| `vanes` | 1226 | 109 | 232 | **1,243.6** | 260.1 (21%) | 152.0 (12%) | 690.2 (56%) | 15.6 (1%) | 103.2 (8%) | 21.7 (2%) | +1.5% |
| `test_fixtures/perfbench` | 94 | 20 | 31 | **183.5** | 10.9 (6%) | 123.5 (67%) | 41.4 (23%) | 0.27 (0%) | 3.30 (2%) | 3.76 (2%) | +0.1% |
| `test_fixtures/bst` | 160 | 23 | 58 | **134.8** | 33.8 (25%) | 23.4 (17%) | 59.3 (44%) | 0.84 (1%) | 7.28 (5%) | 9.46 (7%) | +0.8% |
| `test_fixtures/map` | 52 | 8 | 29 | **70.7** | 10.3 (15%) | 20.6 (29%) | 32.1 (45%) | 1.57 (2%) | 3.17 (4%) | 2.87 (4%) | +0.3% |

### Corpus Fine-Grained Elaboration & Lowering Sub-Phases (ms)

| Module | rex | sast | head | e-init | refine | derive | elab-decls | wf | extend | mc-walk | l-keys | l-ir | l-cgen | overlays | sub-cache |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `sys/types` | 364.9 | 36.8 | 18.0 | 1.78 | 15.3 | 6.70 | 634.6 | 12.7 | 0.01 | 25.7 | 43.9 | 18.9 | 37.1 | 22 | 336 |
| `sys/shrine` | 54.6 | 4.38 | 23.6 | 6.60 | 58.5 | 7.71 | 30.5 | 26.4 | 0.00 | 17.9 | 11.2 | 5.59 | 6.85 | 14 | 42 |
| `types` | 35.3 | 5.61 | 29.1 | 12.6 | 116.0 | 10.5 | 13.4 | 60.1 | 0.01 | 3.06 | 3.36 | 0.43 | 0.82 | 8 | 21 |
| `stdlib/json` | 71.4 | 9.39 | 36.2 | 18.0 | 5.96 | 3.16 | 168.5 | 2.33 | 0.00 | 1.85 | 2.36 | 6.17 | 5.51 | 9 | 115 |
| `stdlib/rex` | 44.4 | 7.89 | 54.7 | 19.0 | 0.08 | 0.08 | 45.0 | 1.73 | 0.00 | 1.05 | 3.37 | 2.38 | 5.10 | 6 | 47 |
| `stdlib/lint` | 383.1 | 73.7 | 42.6 | 21.0 | 11.6 | 2.04 | 775.0 | 11.9 | 0.01 | 7.38 | 20.2 | 50.7 | 28.5 | 23 | 181 |
| `stdlib/base` | 1,696.7 | 111.4 | 76.7 | 25.9 | 49.4 | 14.4 | 3,221.5 | 45.4 | 0.01 | 71.0 | 98.9 | 157.5 | 145.0 | 210 | 821 |
| `namespace` | 1,321.9 | 99.7 | 88.7 | 34.2 | 85.0 | 7.03 | 2,824.0 | 37.9 | 0.00 | 69.2 | 70.8 | 173.5 | 118.2 | 261 | 639 |
| `vanes` | 218.9 | 17.3 | 81.2 | 59.3 | 13.3 | 3.57 | 616.2 | 9.45 | 0.01 | 15.6 | 11.5 | 63.8 | 16.5 | 99 | 231 |
| `test_fixtures/perfbench` | 9.06 | 1.37 | 82.7 | 33.3 | 0.97 | 0.32 | 33.7 | 1.12 | 0.00 | 0.27 | 0.93 | 0.73 | 0.62 | 4 | 28 |
| `test_fixtures/bst` | 29.2 | 3.25 | 15.3 | 1.64 | 2.58 | 1.03 | 51.0 | 0.93 | 0.00 | 0.84 | 1.50 | 1.12 | 2.97 | 0 | 21 |
| `test_fixtures/map` | 8.69 | 1.10 | 12.8 | 1.62 | 1.29 | 0.48 | 28.6 | 0.30 | 0.00 | 1.57 | 0.75 | 0.59 | 0.91 | 4 | 20 |

## Detailed Scaling Suite Breakdowns

### `scale_monomorphic` — N chained monomorphic nat->nat functions (baseline per-decl scaling)

- **Growth:** sublinear (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=1.03 (max 104.1ms), `elab.e-elab-decls`: α=1.05 (max 83.2ms), `head.build`: α=0.04 (max 17.3ms), `lower.l-keys`: α=1.17 (max 15.8ms), `parse.sast`: α=0.92 (max 11.8ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **39.5** | 5.63 | 25.2 | 5.31 | 0.18 | 1.93 | 0.90 | 10 | 10 | 0 | 4 | 0 |
| 25 | **54.4** | 12.9 | 22.0 | 11.1 | 0.34 | 4.29 | 1.26 | 25 | 25 | 0 | 4 | 0 |
| 50 | **94.2** | 25.3 | 22.1 | 21.9 | 0.63 | 9.68 | 1.89 | 50 | 50 | 0 | 4 | 0 |
| 100 | **159.9** | 49.9 | 24.0 | 46.5 | 1.18 | 21.6 | 3.22 | 100 | 100 | 0 | 4 | 0 |
| 200 | **323.9** | 120.4 | 25.5 | 107.8 | 2.35 | 53.6 | 5.75 | 200 | 200 | 0 | 4 | 0 |

### `poly_instantiations` — N distinct nominal types instantiated across generic box/pair/outcome + generic fns

- **Growth:** sublinear (axis: `instantiations`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.03 (max 252.1ms), `parse.rex`: α=1.00 (max 135.5ms), `elab.e-refine-types`: α=0.71 (max 22.1ms), `head.build`: α=0.08 (max 16.4ms), `parse.sast`: α=0.87 (max 14.9ms)

| instantiations | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 5 | **79.9** | 14.2 | 21.9 | 27.8 | 0.55 | 3.98 | 1.65 | 18 | 61 | 25 | 31 | 0 |
| 15 | **152.4** | 36.5 | 21.7 | 77.4 | 1.17 | 11.1 | 3.01 | 38 | 121 | 75 | 81 | 0 |
| 30 | **293.1** | 83.5 | 22.5 | 147.8 | 2.10 | 20.8 | 5.24 | 68 | 211 | 150 | 156 | 0 |
| 60 | **561.3** | 157.5 | 24.7 | 299.7 | 4.07 | 56.0 | 9.42 | 128 | 391 | 300 | 306 | 0 |

### `poly_nesting_depth` — Nested generic type applications box[box[...box[nat]...]] of depth D

- **Growth:** sublinear (axis: `depth`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.30 (max 63.5ms), `parse.rex`: α=0.90 (max 26.7ms), `head.build`: α=0.01 (max 16.3ms), `parse.sast`: α=0.63 (max 2.6ms), `elab.init`: α=0.01 (max 2.1ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | **34.8** | 3.65 | 24.8 | 3.97 | 0.13 | 1.10 | 0.79 | 6 | 10 | 1 | 4 | 0 |
| 2 | **34.6** | 4.10 | 22.4 | 5.22 | 0.14 | 1.23 | 0.82 | 8 | 12 | 2 | 5 | 0 |
| 4 | **44.0** | 7.16 | 22.2 | 10.5 | 0.19 | 1.99 | 1.05 | 12 | 16 | 4 | 7 | 0 |
| 6 | **69.0** | 11.2 | 35.1 | 18.8 | 0.23 | 2.71 | 1.36 | 16 | 20 | 6 | 9 | 0 |
| 8 | **84.0** | 15.3 | 22.6 | 29.0 | 0.30 | 3.63 | 1.59 | 20 | 24 | 8 | 11 | 0 |
| 12 | **152.6** | 32.0 | 25.7 | 85.1 | 0.44 | 6.50 | 2.67 | 28 | 32 | 12 | 15 | 0 |

### `poly_infer_flat` — N flat calls to generic functions using type inference (no [...] brackets)

- **Growth:** sublinear (axis: `calls`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.05 (max 108.8ms), `parse.rex`: α=0.93 (max 93.4ms), `head.build`: α=0.04 (max 18.4ms), `parse.sast`: α=0.87 (max 11.5ms), `lower.l-codegen`: α=0.97 (max 10.8ms)

| calls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **58.9** | 13.0 | 25.7 | 13.7 | 0.34 | 3.98 | 1.16 | 14 | 18 | 1 | 15 | 0 |
| 25 | **97.7** | 25.0 | 22.8 | 30.4 | 0.58 | 7.13 | 2.11 | 29 | 33 | 1 | 30 | 0 |
| 50 | **173.5** | 49.4 | 27.9 | 70.1 | 1.11 | 14.9 | 3.32 | 54 | 58 | 1 | 55 | 0 |
| 100 | **329.3** | 108.1 | 35.5 | 123.7 | 2.31 | 38.5 | 6.33 | 104 | 108 | 1 | 105 | 0 |

### `poly_explicit_flat` — Control for poly_infer_flat: same N flat generic calls with explicit [T]

- **Growth:** sublinear (axis: `calls`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.03 (max 132.4ms), `parse.rex`: α=1.04 (max 126.5ms), `head.build`: α=0.03 (max 18.1ms), `parse.sast`: α=0.95 (max 16.6ms), `lower.l-codegen`: α=1.01 (max 11.3ms)

| calls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **64.0** | 14.8 | 26.6 | 15.4 | 0.29 | 3.25 | 1.42 | 14 | 18 | 1 | 14 | 0 |
| 25 | **123.6** | 31.4 | 28.8 | 36.2 | 0.61 | 8.04 | 2.61 | 29 | 33 | 1 | 29 | 0 |
| 50 | **197.2** | 75.1 | 27.6 | 76.7 | 1.09 | 14.7 | 3.90 | 54 | 58 | 1 | 54 | 0 |
| 100 | **385.8** | 145.1 | 29.9 | 152.2 | 2.22 | 35.7 | 7.24 | 104 | 108 | 1 | 104 | 0 |

### `poly_infer_nested` — Nested inferred generic calls (id (id (... x))) of depth D (tests 2^D re-elaboration)

- **Growth:** ~O(1) (axis: `depth`)
- **Top sub-phase scaling:** `head.build`: α=-0.18 (max 18.9ms), `elab.init`: α=-0.16 (max 2.3ms), `elab.e-elab-decls`: α=0.42 (max 1.6ms), `parse.rex`: α=0.12 (max 1.3ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **37.7** | 1.48 | 29.8 | 1.41 | 0.07 | 0.74 | 0.71 | 2 | 2 | 0 | 3 | 0 |
| 4 | **28.2** | 1.38 | 23.2 | 1.27 | 0.16 | 0.63 | 0.65 | 2 | 2 | 0 | 3 | 0 |
| 6 | **30.1** | 1.49 | 24.6 | 1.41 | 0.09 | 0.74 | 0.68 | 2 | 2 | 0 | 3 | 0 |
| 8 | **27.7** | 1.63 | 22.3 | 1.64 | 0.09 | 0.59 | 0.63 | 2 | 2 | 0 | 3 | 0 |
| 10 | **27.0** | 1.55 | 21.6 | 1.76 | 0.09 | 0.73 | 0.65 | 2 | 2 | 0 | 3 | 0 |
| 12 | **28.5** | 1.65 | 22.7 | 2.14 | 0.09 | 0.64 | 0.63 | 2 | 2 | 0 | 3 | 0 |

### `poly_explicit_nested` — Control for poly_infer_nested: nested explicit (id[nat] ...) of depth D

- **Growth:** ~O(1) (axis: `depth`)
- **Top sub-phase scaling:** `head.build`: α=-0.20 (max 22.0ms), `elab.init`: α=-0.08 (max 2.4ms), `elab.e-elab-decls`: α=0.23 (max 2.1ms), `parse.rex`: α=0.28 (max 2.1ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **44.9** | 1.66 | 34.4 | 2.80 | 0.20 | 0.77 | 1.02 | 2 | 2 | 0 | 2 | 0 |
| 4 | **27.3** | 1.63 | 22.5 | 1.43 | 0.08 | 0.66 | 0.66 | 2 | 2 | 0 | 2 | 0 |
| 6 | **29.4** | 1.67 | 24.4 | 1.62 | 0.08 | 0.54 | 0.76 | 2 | 2 | 0 | 2 | 0 |
| 8 | **29.0** | 1.84 | 23.4 | 1.96 | 0.09 | 0.61 | 0.67 | 2 | 2 | 0 | 2 | 0 |
| 10 | **29.6** | 2.11 | 22.5 | 2.73 | 0.11 | 0.62 | 0.72 | 2 | 2 | 0 | 2 | 0 |
| 12 | **32.1** | 2.73 | 24.5 | 2.77 | 0.10 | 0.74 | 0.69 | 2 | 2 | 0 | 2 | 0 |

### `poly_const_generics` — N distinct const-generic instantiations ctree[nat cmp_i] (stresses materialize-consts)

- **Growth:** sublinear (axis: `instantiations`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=0.65 (max 73.4ms), `parse.rex`: α=0.76 (max 67.5ms), `phase.materialize`: α=0.89 (max 17.1ms), `lower.l-codegen`: α=1.00 (max 16.8ms), `head.build`: α=-0.03 (max 16.7ms)

| instantiations | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **76.1** | 13.5 | 27.8 | 19.5 | 2.05 | 4.26 | 1.73 | 9 | 30 | 4 | 18 | 4 |
| 4 | **95.2** | 16.1 | 27.1 | 25.7 | 3.00 | 8.36 | 2.25 | 13 | 38 | 8 | 24 | 8 |
| 8 | **123.0** | 36.5 | 23.7 | 36.4 | 6.13 | 16.0 | 3.57 | 21 | 54 | 16 | 36 | 16 |
| 16 | **202.1** | 55.9 | 24.0 | 58.9 | 12.3 | 32.7 | 5.70 | 37 | 86 | 32 | 60 | 32 |
| 24 | **272.2** | 75.7 | 24.2 | 93.9 | 17.1 | 51.9 | 7.46 | 53 | 118 | 48 | 84 | 48 |

### `feature_record_fields` — Single nominal record with N named fields (generates 3N+1 derived entries)

- **Growth:** sublinear (axis: `fields`)
- **Top sub-phase scaling:** `head.build`: α=-0.03 (max 16.2ms), `elab.e-refine-types`: α=1.00 (max 13.9ms), `parse.rex`: α=0.59 (max 12.4ms), `elab.e-elab-decls`: α=0.52 (max 12.3ms), `elab.init`: α=-0.06 (max 2.1ms)

| fields | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **37.0** | 3.01 | 26.1 | 5.14 | 0.20 | 1.10 | 0.84 | 3 | 16 | 0 | 11 | 0 |
| 8 | **34.0** | 3.37 | 22.0 | 5.47 | 0.26 | 1.29 | 0.92 | 3 | 28 | 0 | 15 | 0 |
| 16 | **39.5** | 4.84 | 22.5 | 8.14 | 0.46 | 2.10 | 1.03 | 3 | 52 | 0 | 23 | 0 |
| 32 | **51.7** | 7.63 | 22.3 | 14.6 | 0.83 | 3.51 | 1.40 | 3 | 100 | 0 | 39 | 0 |
| 64 | **93.0** | 14.3 | 22.9 | 28.8 | 1.66 | 7.27 | 2.14 | 3 | 196 | 0 | 71 | 0 |

### `feature_record_count` — N distinct 4-field nominal records with construction and field updates

- **Growth:** ~O(N) (axis: `records`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.17 (max 292.1ms), `parse.rex`: α=1.10 (max 231.7ms), `elab.e-refine-types`: α=1.09 (max 101.9ms), `parse.sast`: α=0.98 (max 22.7ms), `lower.l-keys`: α=1.10 (max 21.4ms)

| records | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **108.4** | 21.7 | 28.9 | 31.9 | 1.86 | 7.15 | 2.25 | 20 | 150 | 0 | 16 | 0 |
| 25 | **209.6** | 48.2 | 24.9 | 95.0 | 2.95 | 18.7 | 4.37 | 50 | 375 | 0 | 31 | 0 |
| 50 | **401.0** | 111.8 | 25.1 | 195.7 | 6.19 | 43.7 | 8.47 | 100 | 750 | 0 | 56 | 0 |
| 100 | **930.4** | 267.4 | 26.6 | 437.5 | 20.2 | 155.2 | 25.1 | 200 | 1500 | 0 | 106 | 0 |

### `feature_sums_matching` — Payload sum + nullary enum with N variants and exhaustive pattern match

- **Growth:** sublinear (axis: `variants`)
- **Top sub-phase scaling:** `elab.e-refine-types`: α=0.99 (max 73.9ms), `parse.rex`: α=0.83 (max 68.4ms), `elab.e-derive-sums`: α=0.94 (max 47.7ms), `elab.e-elab-decls`: α=0.88 (max 30.1ms), `head.build`: α=-0.10 (max 21.8ms)

| variants | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **60.1** | 8.27 | 33.8 | 13.3 | 0.42 | 2.75 | 1.29 | 12 | 45 | 0 | 11 | 0 |
| 8 | **70.9** | 11.8 | 28.5 | 19.2 | 0.85 | 3.65 | 1.72 | 20 | 85 | 0 | 19 | 0 |
| 16 | **100.9** | 17.2 | 25.1 | 35.5 | 1.28 | 6.73 | 2.15 | 36 | 165 | 0 | 35 | 0 |
| 32 | **171.6** | 35.9 | 26.1 | 84.8 | 2.63 | 14.2 | 3.81 | 68 | 325 | 0 | 67 | 0 |
| 64 | **313.3** | 80.6 | 24.8 | 169.5 | 5.07 | 25.7 | 6.38 | 132 | 645 | 0 | 131 | 0 |

### `feature_ufcs_chains` — Monomorphic and generic UFCS method chains of length N

- **Growth:** sublinear (axis: `chain_len`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=0.75 (max 35.8ms), `head.build`: α=-0.00 (max 21.2ms), `parse.rex`: α=0.42 (max 9.2ms), `lower.l-codegen`: α=0.75 (max 3.1ms), `elab.init`: α=0.00 (max 2.0ms)

| chain_len | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **42.5** | 4.60 | 25.5 | 9.26 | 0.23 | 1.67 | 1.00 | 6 | 14 | 1 | 7 | 0 |
| 25 | **45.0** | 5.09 | 22.0 | 14.5 | 0.28 | 1.98 | 0.94 | 6 | 14 | 1 | 7 | 0 |
| 50 | **81.4** | 8.29 | 42.6 | 27.1 | 0.44 | 3.94 | 1.50 | 6 | 14 | 1 | 7 | 0 |
| 100 | **91.4** | 10.5 | 22.7 | 38.5 | 0.72 | 5.31 | 1.45 | 6 | 14 | 1 | 7 | 0 |

### `feature_alias_depth` — Transparent type alias chain of depth D with UFCS method resolution

- **Growth:** ~O(1) (axis: `depth`)
- **Top sub-phase scaling:** `head.build`: α=-0.10 (max 17.4ms), `elab.init`: α=-0.14 (max 2.6ms), `elab.e-elab-decls`: α=0.13 (max 2.3ms), `parse.rex`: α=0.06 (max 1.8ms), `elab.e-refine-types`: α=0.25 (max 0.9ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | **37.1** | 2.17 | 28.8 | 3.59 | 0.12 | 0.90 | 0.81 | 4 | 8 | 0 | 7 | 0 |
| 2 | **29.4** | 1.81 | 21.8 | 3.53 | 0.12 | 0.70 | 0.68 | 5 | 9 | 0 | 7 | 0 |
| 4 | **31.4** | 2.05 | 22.4 | 4.35 | 0.14 | 0.73 | 0.73 | 7 | 11 | 0 | 7 | 0 |
| 6 | **33.8** | 2.44 | 23.1 | 5.03 | 0.14 | 0.82 | 0.71 | 9 | 13 | 0 | 7 | 0 |

### `feature_subtyping_joins` — Unannotated branch joins + union/pail/HOF subtyping over N distinct row types

- **Growth:** sublinear (axis: `types`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.53 (max 74.3ms), `parse.rex`: α=0.81 (max 19.3ms), `elab.e-refine-types`: α=1.00 (max 18.1ms), `head.build`: α=-0.01 (max 15.1ms), `elab.e-derive-sums`: α=1.03 (max 8.5ms)

| types | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **44.4** | 4.69 | 24.6 | 8.29 | 0.40 | 1.89 | 1.10 | 9 | 45 | 0 | 20 | 0 |
| 8 | **62.7** | 6.47 | 23.8 | 14.2 | 0.59 | 2.97 | 1.27 | 13 | 85 | 0 | 36 | 0 |
| 16 | **89.3** | 11.2 | 21.8 | 34.5 | 1.16 | 5.41 | 1.93 | 21 | 165 | 0 | 68 | 0 |
| 32 | **176.4** | 22.5 | 24.0 | 109.1 | 2.28 | 10.1 | 3.18 | 37 | 325 | 0 | 132 | 0 |

### `feature_closures_locals` — N sequential local bindings, N inline lambdas, bare-face lookup, and % loop

- **Growth:** sublinear (axis: `bindings`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=0.99 (max 77.2ms), `parse.rex`: α=0.89 (max 72.5ms), `head.build`: α=-0.05 (max 16.3ms), `lower.l-codegen`: α=1.11 (max 9.6ms), `parse.sast`: α=0.73 (max 5.6ms)

| bindings | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **50.7** | 10.5 | 26.9 | 9.84 | 0.28 | 1.90 | 1.07 | 5 | 12 | 0 | 21 | 0 |
| 25 | **73.4** | 17.2 | 21.7 | 16.8 | 0.39 | 2.98 | 1.48 | 5 | 12 | 0 | 36 | 0 |
| 50 | **107.8** | 31.8 | 22.4 | 32.7 | 0.65 | 5.95 | 2.17 | 5 | 12 | 0 | 61 | 0 |
| 100 | **204.2** | 79.9 | 23.3 | 81.5 | 1.16 | 13.5 | 3.77 | 5 | 12 | 0 | 111 | 0 |

### `feature_import_surface` — Fixed 3-decl leaf module compiled over progressively larger import closures

- **Growth:** sublinear (axis: `visible_marks`)
- **Top sub-phase scaling:** `head.build`: α=0.72 (max 112.2ms), `elab.init`: α=1.13 (max 59.1ms), `elab.e-elab-decls`: α=0.17 (max 1.9ms), `parse.rex`: α=-0.04 (max 1.2ms), `elab.e-refine-types`: α=0.07 (max 0.7ms)

| tier | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| none | **35.9** | 1.66 | 26.9 | 2.84 | 0.20 | 0.77 | 0.70 | 3 | 10 | 0 | 6 | 0 |
| sys_types | **42.0** | 1.66 | 35.7 | 2.66 | 0.12 | 0.65 | 0.93 | 3 | 10 | 0 | 6 | 0 |
| types | **83.4** | 1.55 | 62.9 | 3.07 | 0.12 | 0.65 | 1.41 | 3 | 10 | 0 | 6 | 0 |
| stdlib_base | **136.4** | 1.52 | 126.9 | 3.48 | 0.12 | 0.66 | 3.15 | 3 | 10 | 0 | 6 | 0 |
| namespace | **158.8** | 1.48 | 149.5 | 3.51 | 0.12 | 0.99 | 3.30 | 3 | 10 | 0 | 6 | 0 |
| vanes | **175.3** | 1.53 | 165.0 | 3.58 | 0.12 | 0.67 | 3.62 | 3 | 10 | 0 | 6 | 0 |

### `feature_syntax_legacy` — Standard Foil syntax with N generic records + functions (baseline for ~~ next)

- **Growth:** ~O(N) (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=1.07 (max 173.2ms), `elab.e-elab-decls`: α=1.11 (max 136.6ms), `elab.e-refine-types`: α=1.03 (max 54.9ms), `parse.sast`: α=1.11 (max 22.9ms), `head.build`: α=0.12 (max 19.6ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **73.9** | 16.7 | 26.5 | 21.8 | 0.72 | 4.46 | 1.84 | 20 | 90 | 0 | 14 | 0 |
| 25 | **138.9** | 38.4 | 24.0 | 60.1 | 1.59 | 10.7 | 3.43 | 50 | 225 | 0 | 29 | 0 |
| 50 | **263.3** | 79.1 | 41.5 | 108.8 | 3.44 | 24.6 | 5.77 | 100 | 450 | 0 | 54 | 0 |
| 100 | **586.4** | 198.4 | 37.8 | 242.1 | 8.15 | 66.3 | 11.3 | 200 | 900 | 0 | 104 | 0 |

### `feature_syntax_next` — Equivalent Foil 1.0 (~~ next) syntax with N generic records + functions

- **Growth:** ~O(N) (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=0.99 (max 145.2ms), `elab.e-elab-decls`: α=1.07 (max 126.7ms), `elab.e-refine-types`: α=1.04 (max 53.1ms), `parse.sast`: α=0.98 (max 26.5ms), `head.build`: α=0.10 (max 18.6ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **73.1** | 18.8 | 22.0 | 17.4 | 0.64 | 3.72 | 1.75 | 20 | 90 | 0 | 14 | 0 |
| 25 | **178.6** | 45.9 | 29.7 | 85.5 | 2.05 | 12.7 | 4.14 | 50 | 225 | 0 | 29 | 0 |
| 50 | **256.8** | 92.8 | 24.2 | 106.1 | 3.13 | 24.3 | 5.80 | 100 | 450 | 0 | 54 | 0 |
| 100 | **552.6** | 181.2 | 26.9 | 236.6 | 6.74 | 82.5 | 11.9 | 200 | 900 | 0 | 104 | 0 |

