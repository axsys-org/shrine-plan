# Foil Compiler Performance Metrics Report

- **Revision:** `31d0ae2b66c8` (dirty: `True`)
- **Timestamp (UTC):** `2026-11-29T02:28:26.832987+00:00`
- **Runtime:** `/nix/store/iwnp4khp5a5p08hi8cyhjlynwbpz6q1z-enki-pgo-0.1.0/bin/wisp`
- **Platform:** `macOS-26.3-arm64-arm-64bit-Mach-O` (`18` CPUs)
- **Mode:** iterations=3, warmup=1, quick=False

## Scaling Overview (How Compile Time Grows by Feature)

| Benchmark | Category | Axis | Range | Max Total (ms) | Marginal (ms/unit) | Upper α | Growth / Superlinear Hotspot | Dominant Phase |
| --- | --- | --- | --- | ---: | ---: | ---: | --- | --- |
| `scale_monomorphic` | baseline | decls | 10 → 200 | 215.2 | 0.97 | 0.81 | sublinear | `parse` (39.7%) |
| `poly_instantiations` | polymorphism | instantiations | 5 → 60 | 337.4 | 5.14 | 0.85 | sublinear | `elaborate` (44.5%) |
| `poly_nesting_depth` | polymorphism | depth | 1 → 12 | 93.7 | 5.80 | 1.30 | sublinear | `elaborate` (37.4%) |
| `poly_infer_flat` | polymorphism | calls | 10 → 100 | 179.1 | 1.55 | 0.86 | sublinear | `parse` (40.6%) |
| `poly_explicit_flat` | polymorphism | calls | 10 → 100 | 206.1 | 1.81 | 0.89 | sublinear | `parse` (41.5%) |
| `poly_infer_nested` | polymorphism | depth | 2 → 12 | 20.6 | -0.17 | 0.05 | ~O(1) | `imports_head` (80.5%) |
| `poly_explicit_nested` | polymorphism | depth | 2 → 12 | 21.2 | -0.06 | 0.12 | ~O(1) | `imports_head` (76.4%) |
| `poly_const_generics` | polymorphism | instantiations | 2 → 24 | 175.4 | 5.93 | 0.67 | sublinear | `lower` (27.6%) |
| `feature_record_fields` | features | fields | 4 → 64 | 59.3 | 0.56 | 0.51 | sublinear | `parse` (35.0%) |
| `feature_record_count` | features | records | 10 → 100 | 480.4 | 4.67 | 1.05 | ~O(N) | `elaborate` (45.2%) |
| `feature_sums_matching` | features | variants | 4 → 64 | 206.2 | 2.86 | 0.81 | sublinear | `elaborate` (51.1%) |
| `feature_ufcs_chains` | features | chain_len | 10 → 100 | 40.4 | 0.09 | 0.35 | ~O(1) | `imports_head` (41.9%) |
| `feature_alias_depth` | features | depth | 1 → 6 | 22.4 | -0.82 | 0.07 | ~O(1) | `imports_head` (72.9%) |
| `feature_subtyping_joins` | features | types | 4 → 32 | 123.2 | 3.31 | 1.22 | sublinear; `elab.e-elab-decls` α=1.55 | `elaborate` (51.6%) |
| `feature_closures_locals` | features | bindings | 10 → 100 | 115.8 | 0.89 | 0.67 | sublinear | `parse` (47.8%) |
| `feature_import_surface` | imports | visible_marks | none → vanes | 105.9 | 0.02 | 1.37 | sublinear | `imports_head` (93.1%) |
| `feature_syntax_legacy` | frontend | decls | 10 → 100 | 318.7 | 3.01 | 1.04 | ~O(N) | `elaborate` (44.2%) |
| `feature_syntax_next` | frontend | decls | 10 → 100 | 313.6 | 2.96 | 1.05 | ~O(N) | `elaborate` (41.8%) |

### Polymorphic Inference Overhead (Flat Calls)

| Calls | Explicit (ms) | Inferred (ms) | Ratio | Elab Explicit (ms) | Elab Inferred (ms) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | 43.5 | 39.9 | 0.92x | 8.08 | 7.04 |
| 25 | 73.0 | 52.4 | 0.72x | 15.0 | 12.5 |
| 50 | 111.2 | 98.8 | 0.89x | 41.6 | 36.9 |
| 100 | 206.1 | 179.1 | 0.87x | 71.6 | 59.5 |

### Polymorphic Inference Overhead (Nested Calls — Exponential Check)

| Depth | Explicit (ms) | Inferred (ms) | Ratio | Inferred Elab-Decls (ms) | Step Ratio (T_d / T_{d-2}) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | 21.8 | 22.3 | 1.02x | 0.35 | — |
| 4 | 22.9 | 23.8 | 1.04x | 0.33 | 1.07x |
| 6 | 21.8 | 21.6 | 0.99x | 0.40 | 0.91x |
| 8 | 20.3 | 20.2 | 1.00x | 0.46 | 0.93x |
| 10 | 20.6 | 20.3 | 0.98x | 0.52 | 1.00x |
| 12 | 21.2 | 20.6 | 0.97x | 0.60 | 1.02x |

### Import Surface Breakdown (Artifact Reload vs Head/World Scaling)

| Tier | Visible Marks | TypeWorld NS | `head.builtins` (ms) | `imports.resolve` (ms) | `head.build` (ms) | `elab.init` (ms) | Total (ms) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `none` | 207 | 33 | 6.71 | 0.00 | 13.0 | 1.40 | **26.9** |
| `sys_types` | 563 | 64 | 5.47 | 0.47 | 13.9 | 5.19 | **30.1** |
| `types` | 1395 | 179 | 5.39 | 0.26 | 22.8 | 12.5 | **45.8** |
| `stdlib_base` | 2647 | 231 | 5.34 | 1.31 | 40.9 | 19.8 | **74.4** |
| `namespace` | 3231 | 253 | 5.42 | 0.79 | 48.5 | 39.9 | **101.3** |
| `vanes` | 3461 | 270 | 5.31 | 0.38 | 66.4 | 26.5 | **105.9** |

### Syntax Frontend Comparison (Standard Rex vs Foil 1.0 `~~ next`)

| Decls | Legacy Total (ms) | `~~ next` Total (ms) | Legacy Rex+SAST (ms) | `~~ next` Rex+SAST (ms) | Parse Ratio |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | 47.4 | 47.4 | 10.5 | 10.2 | 0.97x |
| 25 | 87.1 | 88.3 | 22.1 | 21.6 | 0.98x |
| 50 | 154.7 | 151.7 | 58.1 | 44.2 | 0.76x |
| 100 | 318.7 | 313.6 | 107.2 | 104.2 | 0.97x |

## Real Corpus Module Phase Breakdown (Exclusive, Dependencies Pre-Cached)

| Module | LOC | Decls | Own Keys | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Unacct |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `sys/types` | 1753 | 208 | 393 | **642.9** | 224.6 (35%) | 18.6 (3%) | 263.8 (41%) | 14.1 (2%) | 82.5 (13%) | 34.8 (5%) | +0.7% |
| `sys/shrine` | 458 | 68 | 398 | **199.9** | 23.2 (12%) | 23.5 (12%) | 84.8 (42%) | 11.0 (6%) | 26.5 (13%) | 10.2 (5%) | +10.5% |
| `types` | 332 | 67 | 460 | **214.3** | 34.4 (16%) | 38.9 (18%) | 118.5 (55%) | 2.35 (1%) | 11.8 (5%) | 6.33 (3%) | +10.1% |
| `stdlib/json` | 339 | 27 | 97 | **161.0** | 51.0 (32%) | 55.3 (34%) | 34.3 (21%) | 1.52 (1%) | 10.5 (7%) | 7.68 (5%) | +9.3% |
| `stdlib/rex` | 232 | 38 | 38 | **118.4** | 29.7 (25%) | 56.1 (47%) | 17.4 (15%) | 0.88 (1%) | 9.66 (8%) | 4.65 (4%) | +0.0% |
| `stdlib/lint` | 1569 | 164 | 258 | **564.8** | 229.2 (41%) | 45.6 (8%) | 188.0 (33%) | 5.50 (1%) | 70.7 (13%) | 21.7 (4%) | -1.8% |
| `stdlib/base` | 6192 | 607 | 889 | **2,717.5** | 870.0 (32%) | 77.4 (3%) | 1,281.7 (47%) | 35.5 (1%) | 333.3 (12%) | 109.7 (4%) | +0.5% |
| `namespace` | 5023 | 364 | 614 | **2,407.7** | 691.1 (29%) | 95.8 (4%) | 955.4 (40%) | 52.4 (2%) | 258.6 (11%) | 74.9 (3%) | +11.6% |
| `vanes` | 1233 | 112 | 235 | **577.9** | 149.8 (26%) | 102.7 (18%) | 225.0 (39%) | 9.88 (2%) | 63.3 (11%) | 22.3 (4%) | +0.6% |
| `test_fixtures/perfbench` | 117 | 20 | 31 | **129.4** | 11.1 (9%) | 83.9 (65%) | 27.9 (22%) | 0.24 (0%) | 3.76 (3%) | 4.28 (3%) | -1.8% |
| `test_fixtures/bst` | 190 | 23 | 58 | **90.2** | 38.8 (43%) | 17.4 (19%) | 20.1 (22%) | 0.71 (1%) | 6.31 (7%) | 6.35 (7%) | +1.4% |
| `test_fixtures/map` | 60 | 8 | 29 | **56.0** | 7.01 (13%) | 34.0 (61%) | 8.24 (15%) | 1.28 (2%) | 2.64 (5%) | 2.85 (5%) | +0.0% |

### Corpus Fine-Grained Elaboration & Lowering Sub-Phases (ms)

| Module | rex | sast | head | e-init | refine | derive | elab-decls | wf | extend | mc-walk | l-keys | l-ir | l-cgen | overlays | sub-cache |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `sys/types` | 174.8 | 40.4 | 12.0 | 1.10 | 10.9 | 4.69 | 194.9 | 7.13 | 0.00 | 14.1 | 18.9 | 12.4 | 37.1 | 25 | 110 |
| `sys/shrine` | 17.0 | 4.73 | 13.7 | 4.26 | 46.8 | 4.28 | 13.2 | 16.9 | 0.00 | 11.0 | 6.86 | 3.85 | 5.59 | 14 | 17 |
| `types` | 14.9 | 4.16 | 18.5 | 8.57 | 56.1 | 5.87 | 4.28 | 29.7 | 0.01 | 2.35 | 2.20 | 0.28 | 0.55 | 8 | 8 |
| `stdlib/json` | 41.6 | 7.48 | 23.2 | 12.7 | 3.91 | 1.67 | 24.3 | 0.67 | 0.00 | 1.52 | 1.89 | 2.21 | 4.55 | 9 | 41 |
| `stdlib/rex` | 22.3 | 5.93 | 23.2 | 27.3 | 0.07 | 0.07 | 11.6 | 0.65 | 0.00 | 0.88 | 2.39 | 1.79 | 3.97 | 6 | 19 |
| `stdlib/lint` | 179.6 | 55.2 | 26.5 | 13.6 | 5.86 | 1.95 | 135.4 | 3.92 | 0.00 | 5.50 | 14.1 | 12.1 | 22.1 | 23 | 55 |
| `stdlib/base` | 670.0 | 165.6 | 53.7 | 17.5 | 40.7 | 9.33 | 1,049.9 | 45.1 | 0.00 | 35.5 | 82.6 | 68.3 | 139.9 | 209 | 430 |
| `namespace` | 539.4 | 129.2 | 66.6 | 23.7 | 63.0 | 5.36 | 745.3 | 20.1 | 0.01 | 52.4 | 57.1 | 63.4 | 126.6 | 261 | 168 |
| `vanes` | 118.8 | 25.3 | 69.0 | 29.2 | 7.86 | 2.56 | 166.5 | 4.79 | 0.00 | 9.88 | 9.93 | 32.0 | 14.0 | 99 | 89 |
| `test_fixtures/perfbench` | 7.13 | 2.69 | 46.8 | 29.4 | 0.73 | 0.28 | 4.48 | 0.41 | 0.00 | 0.24 | 0.77 | 0.57 | 0.58 | 4 | 10 |
| `test_fixtures/bst` | 32.2 | 4.69 | 10.6 | 1.13 | 2.02 | 0.84 | 13.5 | 0.56 | 0.00 | 0.71 | 1.23 | 1.06 | 2.60 | 0 | 10 |
| `test_fixtures/map` | 5.03 | 1.56 | 27.3 | 1.16 | 1.07 | 0.40 | 5.34 | 0.19 | 0.00 | 1.28 | 0.59 | 0.52 | 0.76 | 4 | 14 |

## Detailed Scaling Suite Breakdowns

### `scale_monomorphic` — N chained monomorphic nat->nat functions (baseline per-decl scaling)

- **Growth:** sublinear (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=1.06 (max 70.5ms), `elab.e-elab-decls`: α=1.00 (max 32.8ms), `head.build`: α=0.12 (max 25.1ms), `lower.l-keys`: α=1.16 (max 12.2ms), `parse.sast`: α=0.90 (max 11.3ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **30.6** | 3.91 | 19.8 | 2.98 | 0.15 | 1.66 | 0.88 | 10 | 10 | 0 | 2 | 0 |
| 25 | **38.0** | 8.28 | 17.4 | 5.98 | 0.26 | 3.55 | 1.18 | 25 | 25 | 0 | 2 | 0 |
| 50 | **69.6** | 30.5 | 17.8 | 11.5 | 0.51 | 7.78 | 1.80 | 50 | 50 | 0 | 2 | 0 |
| 100 | **113.8** | 34.6 | 32.3 | 24.2 | 0.92 | 16.6 | 3.19 | 100 | 100 | 0 | 2 | 0 |
| 200 | **215.2** | 85.3 | 18.9 | 49.6 | 1.89 | 50.0 | 5.73 | 200 | 200 | 0 | 2 | 0 |

### `poly_instantiations` — N distinct nominal types instantiated across generic box/pair/outcome + generic fns

- **Growth:** sublinear (axis: `instantiations`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=0.97 (max 110.1ms), `parse.rex`: α=0.94 (max 90.6ms), `elab.e-refine-types`: α=0.71 (max 17.8ms), `parse.sast`: α=0.80 (max 12.9ms), `lower.l-codegen`: α=0.94 (max 12.5ms)

| instantiations | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 5 | **54.6** | 12.0 | 19.3 | 15.9 | 0.47 | 3.71 | 1.76 | 18 | 61 | 25 | 0 | 0 |
| 15 | **101.6** | 25.2 | 17.5 | 33.9 | 0.92 | 8.52 | 3.11 | 38 | 121 | 75 | 0 | 0 |
| 30 | **187.3** | 60.7 | 19.2 | 66.2 | 1.71 | 16.2 | 5.21 | 68 | 211 | 150 | 0 | 0 |
| 60 | **337.4** | 107.7 | 18.4 | 150.1 | 3.23 | 45.2 | 8.98 | 128 | 391 | 300 | 0 | 0 |

### `poly_nesting_depth` — Nested generic type applications box[box[...box[nat]...]] of depth D

- **Growth:** sublinear (axis: `depth`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.14 (max 20.5ms), `parse.rex`: α=0.87 (max 15.8ms), `head.build`: α=-0.03 (max 11.8ms), `parse.sast`: α=0.59 (max 2.5ms), `elab.init`: α=-0.06 (max 1.4ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | **29.9** | 2.60 | 22.0 | 3.07 | 0.12 | 1.00 | 0.78 | 6 | 10 | 1 | 0 | 0 |
| 2 | **24.8** | 2.90 | 16.4 | 3.06 | 0.12 | 1.05 | 0.80 | 8 | 12 | 2 | 0 | 0 |
| 4 | **30.9** | 5.07 | 16.5 | 6.14 | 0.15 | 1.61 | 1.02 | 12 | 16 | 4 | 0 | 0 |
| 6 | **38.7** | 7.78 | 16.6 | 10.3 | 0.18 | 2.12 | 1.23 | 16 | 20 | 6 | 0 | 0 |
| 8 | **49.0** | 10.9 | 17.1 | 15.5 | 0.22 | 2.74 | 1.58 | 20 | 24 | 8 | 0 | 0 |
| 12 | **93.7** | 19.5 | 17.5 | 35.0 | 0.28 | 4.37 | 2.32 | 28 | 32 | 12 | 0 | 0 |

### `poly_infer_flat` — N flat calls to generic functions using type inference (no [...] brackets)

- **Growth:** sublinear (axis: `calls`)
- **Top sub-phase scaling:** `parse.rex`: α=0.97 (max 59.6ms), `elab.e-elab-decls`: α=0.89 (max 36.0ms), `head.build`: α=-0.03 (max 11.8ms), `parse.sast`: α=0.83 (max 10.3ms), `lower.l-codegen`: α=0.94 (max 8.0ms)

| calls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **39.9** | 8.31 | 19.3 | 7.04 | 0.27 | 2.77 | 1.17 | 14 | 18 | 1 | 0 | 0 |
| 25 | **52.4** | 15.6 | 16.7 | 12.5 | 0.44 | 5.28 | 1.80 | 29 | 33 | 1 | 0 | 0 |
| 50 | **98.8** | 30.0 | 16.8 | 36.9 | 0.82 | 10.6 | 2.89 | 54 | 58 | 1 | 0 | 0 |
| 100 | **179.1** | 72.7 | 17.7 | 59.5 | 1.59 | 22.3 | 5.05 | 104 | 108 | 1 | 0 | 0 |

### `poly_explicit_flat` — Control for poly_infer_flat: same N flat generic calls with explicit [T]

- **Growth:** sublinear (axis: `calls`)
- **Top sub-phase scaling:** `parse.rex`: α=0.87 (max 58.4ms), `elab.e-elab-decls`: α=0.99 (max 47.1ms), `parse.sast`: α=0.87 (max 12.7ms), `head.build`: α=-0.03 (max 11.9ms), `lower.l-codegen`: α=0.92 (max 8.0ms)

| calls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **43.5** | 10.1 | 19.8 | 8.08 | 0.26 | 2.89 | 1.36 | 14 | 18 | 1 | 10 | 0 |
| 25 | **73.0** | 18.8 | 17.0 | 15.0 | 0.45 | 5.42 | 1.95 | 29 | 33 | 1 | 25 | 0 |
| 50 | **111.2** | 36.7 | 17.1 | 41.6 | 0.86 | 10.8 | 3.34 | 54 | 58 | 1 | 50 | 0 |
| 100 | **206.1** | 85.5 | 17.8 | 71.6 | 1.74 | 24.2 | 6.04 | 104 | 108 | 1 | 100 | 0 |

### `poly_infer_nested` — Nested inferred generic calls (id (id (... x))) of depth D (tests 2^D re-elaboration)

- **Growth:** ~O(1) (axis: `depth`)
- **Top sub-phase scaling:** `head.build`: α=-0.06 (max 11.8ms), `elab.init`: α=-0.04 (max 1.3ms), `parse.rex`: α=0.16 (max 0.9ms), `elab.e-elab-decls`: α=0.32 (max 0.6ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **22.3** | 1.00 | 18.9 | 0.81 | 0.06 | 0.47 | 0.59 | 2 | 2 | 0 | 0 | 0 |
| 4 | **23.8** | 1.03 | 20.3 | 0.77 | 0.06 | 0.49 | 0.58 | 2 | 2 | 0 | 0 | 0 |
| 6 | **21.6** | 1.08 | 18.3 | 0.83 | 0.07 | 0.51 | 0.57 | 2 | 2 | 0 | 0 | 0 |
| 8 | **20.2** | 1.13 | 16.7 | 0.93 | 0.07 | 0.50 | 0.57 | 2 | 2 | 0 | 0 | 0 |
| 10 | **20.3** | 1.16 | 16.6 | 0.95 | 0.07 | 0.53 | 0.57 | 2 | 2 | 0 | 0 | 0 |
| 12 | **20.6** | 1.24 | 16.6 | 1.08 | 0.07 | 0.62 | 0.63 | 2 | 2 | 0 | 0 | 0 |

### `poly_explicit_nested` — Control for poly_infer_nested: nested explicit (id[nat] ...) of depth D

- **Growth:** ~O(1) (axis: `depth`)
- **Top sub-phase scaling:** `head.build`: α=-0.05 (max 11.3ms), `elab.init`: α=-0.12 (max 1.4ms), `parse.rex`: α=0.26 (max 1.1ms), `elab.e-elab-decls`: α=0.42 (max 0.8ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **21.8** | 1.06 | 18.5 | 0.82 | 0.07 | 0.45 | 0.56 | 2 | 2 | 0 | 0 | 0 |
| 4 | **22.9** | 1.18 | 19.0 | 0.95 | 0.06 | 0.50 | 0.59 | 2 | 2 | 0 | 0 | 0 |
| 6 | **21.8** | 1.19 | 18.1 | 0.98 | 0.08 | 0.48 | 0.57 | 2 | 2 | 0 | 0 | 0 |
| 8 | **20.3** | 1.36 | 16.4 | 1.02 | 0.07 | 0.47 | 0.57 | 2 | 2 | 0 | 0 | 0 |
| 10 | **20.6** | 1.44 | 16.4 | 1.15 | 0.07 | 0.52 | 0.62 | 2 | 2 | 0 | 0 | 0 |
| 12 | **21.2** | 1.60 | 16.2 | 1.58 | 0.08 | 0.60 | 0.66 | 2 | 2 | 0 | 0 | 0 |

### `poly_const_generics` — N distinct const-generic instantiations ctree[nat cmp_i] (stresses materialize-consts)

- **Growth:** sublinear (axis: `instantiations`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=0.75 (max 35.2ms), `parse.rex`: α=0.61 (max 30.0ms), `lower.l-codegen`: α=0.93 (max 13.4ms), `phase.materialize`: α=0.92 (max 13.3ms), `head.build`: α=-0.02 (max 11.3ms)

| instantiations | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **44.9** | 8.62 | 19.0 | 9.85 | 1.41 | 3.75 | 1.65 | 9 | 30 | 4 | 9 | 4 |
| 4 | **50.8** | 10.00 | 16.4 | 11.6 | 2.24 | 7.18 | 2.10 | 13 | 38 | 8 | 11 | 8 |
| 8 | **83.0** | 15.4 | 17.4 | 16.9 | 4.34 | 12.0 | 2.99 | 21 | 54 | 16 | 15 | 16 |
| 16 | **122.0** | 26.2 | 16.9 | 41.4 | 8.78 | 23.7 | 4.77 | 37 | 86 | 32 | 23 | 32 |
| 24 | **175.4** | 37.3 | 30.0 | 40.0 | 13.3 | 48.3 | 6.42 | 53 | 118 | 48 | 31 | 48 |

### `feature_record_fields` — Single nominal record with N named fields (generates 3N+1 derived entries)

- **Growth:** sublinear (axis: `fields`)
- **Top sub-phase scaling:** `head.build`: α=-0.04 (max 11.1ms), `elab.e-refine-types`: α=0.93 (max 8.3ms), `parse.rex`: α=0.59 (max 7.1ms), `elab.e-elab-decls`: α=0.45 (max 3.6ms), `elab.init`: α=-0.05 (max 1.3ms)

| fields | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **25.6** | 2.01 | 18.7 | 2.42 | 0.15 | 0.90 | 0.76 | 3 | 16 | 0 | 5 | 0 |
| 8 | **23.8** | 2.12 | 16.4 | 2.75 | 0.20 | 1.08 | 0.77 | 3 | 28 | 0 | 5 | 0 |
| 16 | **29.3** | 3.23 | 17.5 | 4.42 | 0.34 | 1.62 | 0.98 | 3 | 52 | 0 | 5 | 0 |
| 32 | **34.0** | 4.87 | 16.7 | 6.92 | 0.59 | 2.90 | 1.25 | 3 | 100 | 0 | 5 | 0 |
| 64 | **59.3** | 20.8 | 16.0 | 13.5 | 1.12 | 5.42 | 1.89 | 3 | 196 | 0 | 5 | 0 |

### `feature_record_count` — N distinct 4-field nominal records with construction and field updates

- **Growth:** ~O(N) (axis: `records`)
- **Top sub-phase scaling:** `parse.rex`: α=1.00 (max 111.8ms), `elab.e-elab-decls`: α=1.20 (max 111.4ms), `elab.e-refine-types`: α=1.17 (max 76.6ms), `parse.sast`: α=0.94 (max 18.2ms), `lower.l-keys`: α=1.08 (max 13.5ms)

| records | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **59.9** | 13.7 | 18.9 | 15.9 | 0.92 | 5.20 | 2.12 | 20 | 150 | 0 | 2 | 0 |
| 25 | **118.6** | 42.0 | 16.9 | 38.9 | 2.25 | 13.0 | 4.10 | 50 | 375 | 0 | 2 | 0 |
| 50 | **231.6** | 73.1 | 18.4 | 96.6 | 4.50 | 27.6 | 7.66 | 100 | 750 | 0 | 2 | 0 |
| 100 | **480.4** | 139.6 | 19.3 | 217.1 | 9.25 | 76.0 | 14.1 | 200 | 1500 | 0 | 2 | 0 |

### `feature_sums_matching` — Payload sum + nullary enum with N variants and exhaustive pattern match

- **Growth:** sublinear (axis: `variants`)
- **Top sub-phase scaling:** `elab.e-refine-types`: α=1.01 (max 43.5ms), `parse.rex`: α=0.92 (max 36.5ms), `elab.e-derive-sums`: α=0.99 (max 20.9ms), `elab.e-elab-decls`: α=0.91 (max 14.5ms), `head.build`: α=-0.04 (max 12.4ms)

| variants | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **34.8** | 3.95 | 20.3 | 6.72 | 0.44 | 1.80 | 1.16 | 12 | 45 | 0 | 6 | 0 |
| 8 | **48.7** | 5.88 | 19.7 | 11.5 | 0.53 | 2.80 | 1.56 | 20 | 85 | 0 | 10 | 0 |
| 16 | **66.9** | 10.00 | 17.0 | 32.4 | 0.86 | 4.73 | 1.95 | 36 | 165 | 0 | 18 | 0 |
| 32 | **97.6** | 19.7 | 17.1 | 42.3 | 1.75 | 9.53 | 3.69 | 68 | 325 | 0 | 34 | 0 |
| 64 | **206.2** | 44.8 | 19.4 | 105.3 | 3.52 | 19.9 | 5.78 | 132 | 645 | 0 | 66 | 0 |

### `feature_ufcs_chains` — Monomorphic and generic UFCS method chains of length N

- **Growth:** ~O(1) (axis: `chain_len`)
- **Top sub-phase scaling:** `head.build`: α=-0.04 (max 11.2ms), `elab.e-elab-decls`: α=0.62 (max 10.1ms), `parse.rex`: α=-0.09 (max 5.5ms), `lower.l-codegen`: α=0.73 (max 2.3ms), `elab.init`: α=-0.05 (max 1.4ms)

| chain_len | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **32.3** | 6.54 | 18.9 | 4.30 | 0.17 | 1.36 | 0.88 | 6 | 14 | 1 | 2 | 0 |
| 25 | **26.8** | 2.80 | 16.1 | 4.75 | 0.20 | 1.63 | 0.88 | 6 | 14 | 1 | 2 | 0 |
| 50 | **31.8** | 3.76 | 16.6 | 7.27 | 0.27 | 2.52 | 1.02 | 6 | 14 | 1 | 2 | 0 |
| 100 | **40.4** | 5.43 | 16.9 | 11.8 | 0.40 | 4.05 | 1.32 | 6 | 14 | 1 | 2 | 0 |

### `feature_alias_depth` — Transparent type alias chain of depth D with UFCS method resolution

- **Growth:** ~O(1) (axis: `depth`)
- **Top sub-phase scaling:** `head.build`: α=-0.11 (max 12.2ms), `elab.init`: α=-0.15 (max 1.5ms), `parse.rex`: α=0.02 (max 1.0ms), `elab.e-elab-decls`: α=0.09 (max 1.0ms), `elab.e-refine-types`: α=0.18 (max 0.6ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | **26.5** | 1.45 | 20.8 | 2.34 | 0.10 | 0.70 | 0.71 | 4 | 8 | 0 | 5 | 0 |
| 2 | **21.5** | 1.32 | 16.5 | 1.87 | 0.09 | 0.59 | 0.61 | 5 | 9 | 0 | 5 | 0 |
| 4 | **21.8** | 1.38 | 16.4 | 2.34 | 0.11 | 0.64 | 0.64 | 7 | 11 | 0 | 5 | 0 |
| 6 | **22.4** | 1.54 | 16.3 | 2.73 | 0.11 | 0.70 | 0.69 | 9 | 13 | 0 | 5 | 0 |

### `feature_subtyping_joins` — Unannotated branch joins + union/pail/HOF subtyping over N distinct row types

- **Growth:** sublinear (axis: `types`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.55 (max 40.6ms), `elab.e-refine-types`: α=0.96 (max 13.5ms), `head.build`: α=-0.00 (max 11.1ms), `parse.rex`: α=0.76 (max 11.1ms), `elab.e-derive-sums`: α=0.96 (max 5.2ms)

| types | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **30.5** | 3.16 | 18.7 | 5.44 | 0.28 | 1.65 | 0.96 | 9 | 45 | 0 | 12 | 0 |
| 8 | **34.9** | 4.28 | 16.5 | 9.19 | 0.45 | 2.35 | 1.23 | 13 | 85 | 0 | 24 | 0 |
| 16 | **52.7** | 7.37 | 16.5 | 21.7 | 0.85 | 4.30 | 1.86 | 21 | 165 | 0 | 48 | 0 |
| 32 | **123.2** | 14.1 | 30.7 | 63.6 | 1.74 | 9.31 | 3.22 | 37 | 325 | 0 | 96 | 0 |

### `feature_closures_locals` — N sequential local bindings, N inline lambdas, bare-face lookup, and % loop

- **Growth:** sublinear (axis: `bindings`)
- **Top sub-phase scaling:** `parse.rex`: α=0.93 (max 48.9ms), `elab.e-elab-decls`: α=0.89 (max 22.5ms), `head.build`: α=-0.05 (max 11.0ms), `lower.l-codegen`: α=1.09 (max 8.2ms), `parse.sast`: α=0.70 (max 4.9ms)

| bindings | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **35.4** | 6.91 | 19.4 | 4.47 | 0.30 | 1.69 | 1.13 | 5 | 12 | 0 | 3 | 0 |
| 25 | **42.9** | 11.7 | 17.8 | 7.05 | 0.35 | 2.55 | 1.49 | 5 | 12 | 0 | 3 | 0 |
| 50 | **72.7** | 21.9 | 16.6 | 12.9 | 0.57 | 4.86 | 2.09 | 5 | 12 | 0 | 3 | 0 |
| 100 | **115.8** | 55.4 | 16.6 | 26.4 | 1.06 | 11.4 | 3.57 | 5 | 12 | 0 | 3 | 0 |

### `feature_import_surface` — Fixed 3-decl leaf module compiled over progressively larger import closures

- **Growth:** sublinear (axis: `visible_marks`)
- **Top sub-phase scaling:** `head.build`: α=0.56 (max 66.4ms), `elab.init`: α=1.08 (max 39.9ms), `parse.rex`: α=-0.06 (max 0.8ms), `elab.e-elab-decls`: α=-0.04 (max 0.5ms)

| tier | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| none | **26.9** | 1.27 | 21.1 | 1.72 | 0.11 | 0.62 | 0.67 | 3 | 10 | 0 | 4 | 0 |
| sys_types | **30.1** | 1.09 | 25.2 | 1.49 | 0.10 | 0.55 | 0.83 | 3 | 10 | 0 | 4 | 0 |
| types | **45.8** | 1.02 | 40.8 | 1.50 | 0.10 | 0.54 | 1.32 | 3 | 10 | 0 | 4 | 0 |
| stdlib_base | **74.4** | 1.09 | 67.6 | 1.39 | 0.09 | 0.53 | 2.75 | 3 | 10 | 0 | 4 | 0 |
| namespace | **101.3** | 1.03 | 94.7 | 1.50 | 0.10 | 0.54 | 3.11 | 3 | 10 | 0 | 4 | 0 |
| vanes | **105.9** | 1.05 | 98.6 | 1.48 | 0.10 | 0.54 | 3.67 | 3 | 10 | 0 | 4 | 0 |

### `feature_syntax_legacy` — Standard Foil syntax with N generic records + functions (baseline for ~~ next)

- **Growth:** ~O(N) (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=1.03 (max 87.7ms), `elab.e-elab-decls`: α=1.19 (max 65.0ms), `elab.e-refine-types`: α=0.97 (max 37.1ms), `parse.sast`: α=0.92 (max 15.1ms), `head.build`: α=0.02 (max 11.9ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **47.4** | 10.5 | 19.0 | 11.4 | 0.52 | 3.31 | 1.66 | 20 | 90 | 0 | 2 | 0 |
| 25 | **87.1** | 22.1 | 16.1 | 25.1 | 1.10 | 7.25 | 2.93 | 50 | 225 | 0 | 2 | 0 |
| 50 | **154.7** | 58.1 | 17.2 | 66.0 | 2.21 | 16.2 | 5.37 | 100 | 450 | 0 | 2 | 0 |
| 100 | **318.7** | 107.2 | 18.3 | 140.8 | 4.60 | 34.3 | 9.81 | 200 | 900 | 0 | 2 | 0 |

### `feature_syntax_next` — Equivalent Foil 1.0 (~~ next) syntax with N generic records + functions

- **Growth:** ~O(N) (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=1.04 (max 78.8ms), `elab.e-elab-decls`: α=1.14 (max 52.5ms), `elab.e-refine-types`: α=1.08 (max 49.4ms), `parse.sast`: α=0.93 (max 20.6ms), `head.build`: α=0.02 (max 11.6ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **47.4** | 10.2 | 18.6 | 11.8 | 0.53 | 3.24 | 1.73 | 20 | 90 | 0 | 2 | 0 |
| 25 | **88.3** | 21.6 | 16.7 | 25.4 | 1.15 | 7.44 | 3.09 | 50 | 225 | 0 | 2 | 0 |
| 50 | **151.7** | 44.2 | 17.4 | 65.8 | 2.25 | 16.0 | 5.27 | 100 | 450 | 0 | 2 | 0 |
| 100 | **313.6** | 104.2 | 18.0 | 131.0 | 4.61 | 34.2 | 9.92 | 200 | 900 | 0 | 2 | 0 |

