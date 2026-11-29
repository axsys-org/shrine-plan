# Foil Compiler Performance Metrics Report

- **Revision:** `unknown` (dirty: `False`)
- **Timestamp (UTC):** `2026-11-28T23:26:00.364124+00:00`
- **Runtime:** `/nix/store/iwnp4khp5a5p08hi8cyhjlynwbpz6q1z-enki-pgo-0.1.0/bin/wisp`
- **Platform:** `macOS-26.3-arm64-arm-64bit-Mach-O` (`18` CPUs)
- **Mode:** iterations=3, warmup=1, quick=False

## Scaling Overview (How Compile Time Grows by Feature)

| Benchmark | Category | Axis | Range | Max Total (ms) | Marginal (ms/unit) | Upper α | Growth / Superlinear Hotspot | Dominant Phase |
| --- | --- | --- | --- | ---: | ---: | ---: | --- | --- |
| `scale_monomorphic` | baseline | decls | 10 → 200 | 275.6 | 1.22 | 0.80 | sublinear | `parse` (35.5%) |
| `poly_instantiations` | polymorphism | instantiations | 5 → 60 | 426.8 | 6.58 | 1.04 | sublinear | `elaborate` (47.1%) |
| `poly_nesting_depth` | polymorphism | depth | 1 → 12 | 97.6 | 6.19 | 1.19 | sublinear | `elaborate` (39.0%) |
| `poly_infer_flat` | polymorphism | calls | 10 → 100 | 204.2 | 1.74 | 0.85 | sublinear | `parse` (38.4%) |
| `poly_explicit_flat` | polymorphism | calls | 10 → 100 | 244.2 | 2.16 | 0.93 | sublinear | `parse` (39.8%) |
| `poly_infer_nested` | polymorphism | depth | 2 → 12 | 23.6 | -0.20 | -0.65 | ~O(1) | `imports_head` (82.4%) |
| `poly_explicit_nested` | polymorphism | depth | 2 → 12 | 27.8 | 0.21 | -0.11 | ~O(1) | `imports_head` (78.5%) |
| `poly_const_generics` | polymorphism | instantiations | 2 → 24 | 212.6 | 6.84 | 0.77 | sublinear | `parse` (26.9%) |
| `feature_record_fields` | features | fields | 4 → 64 | 73.4 | 0.68 | 0.62 | sublinear | `imports_head` (26.6%) |
| `feature_record_count` | features | records | 10 → 100 | 572.5 | 5.35 | 0.94 | ~O(N) | `elaborate` (46.3%) |
| `feature_sums_matching` | features | variants | 4 → 64 | 248.4 | 3.48 | 0.80 | sublinear | `elaborate` (51.8%) |
| `feature_ufcs_chains` | features | chain_len | 10 → 100 | 46.6 | 0.15 | 0.34 | ~O(1) | `imports_head` (40.8%) |
| `feature_alias_depth` | features | depth | 1 → 6 | 25.9 | -0.37 | 0.10 | ~O(1) | `imports_head` (71.6%) |
| `feature_subtyping_joins` | features | types | 4 → 32 | 162.4 | 4.44 | 0.98 | sublinear; `elab.e-elab-decls` α=1.59 | `elaborate` (63.2%) |
| `feature_closures_locals` | features | bindings | 10 → 100 | 137.0 | 0.99 | 0.62 | sublinear | `parse` (45.6%) |
| `feature_import_surface` | imports | visible_marks | none → vanes | 205.8 | 0.05 | 1.69 | sublinear | `imports_head` (93.1%) |
| `feature_syntax_legacy` | frontend | decls | 10 → 100 | 596.8 | 5.82 | 1.35 | ~O(N) | `elaborate` (40.9%) |
| `feature_syntax_next` | frontend | decls | 10 → 100 | 439.6 | 4.12 | 1.02 | ~O(N) | `elaborate` (39.6%) |

### Polymorphic Inference Overhead (Flat Calls)

| Calls | Explicit (ms) | Inferred (ms) | Ratio | Elab Explicit (ms) | Elab Inferred (ms) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | 50.0 | 47.7 | 0.95x | 9.29 | 8.42 |
| 25 | 79.7 | 72.5 | 0.91x | 17.9 | 14.3 |
| 50 | 127.8 | 113.6 | 0.89x | 48.4 | 28.5 |
| 100 | 244.2 | 204.2 | 0.84x | 84.3 | 72.1 |

### Polymorphic Inference Overhead (Nested Calls — Exponential Check)

| Depth | Explicit (ms) | Inferred (ms) | Ratio | Inferred Elab-Decls (ms) | Step Ratio (T_d / T_{d-2}) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | 25.8 | 25.6 | 0.99x | 0.41 | — |
| 4 | 22.4 | 21.8 | 0.97x | 0.36 | 0.85x |
| 6 | 23.2 | 22.2 | 0.96x | 0.43 | 1.02x |
| 8 | 29.1 | 30.7 | 1.06x | 0.84 | 1.38x |
| 10 | 27.8 | 25.6 | 0.92x | 0.64 | 0.83x |
| 12 | 27.8 | 23.6 | 0.85x | 0.65 | 0.92x |

### Import Surface Breakdown (Artifact Reload vs Head/World Scaling)

| Tier | Visible Marks | TypeWorld NS | `head.builtins` (ms) | `imports.resolve` (ms) | `head.build` (ms) | `elab.init` (ms) | Total (ms) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `none` | 207 | 33 | 9.93 | 0.01 | 18.5 | 2.12 | **37.4** |
| `sys_types` | 561 | 64 | 7.72 | 0.52 | 25.4 | 7.78 | **49.9** |
| `types` | 1393 | 179 | 6.97 | 0.24 | 36.2 | 17.0 | **74.0** |
| `stdlib_base` | 2556 | 228 | 7.69 | 1.55 | 70.3 | 31.7 | **120.3** |
| `namespace` | 3138 | 250 | 6.60 | 0.82 | 91.6 | 33.5 | **141.2** |
| `vanes` | 3365 | 267 | 9.45 | 0.41 | 125.4 | 48.0 | **205.8** |

### Syntax Frontend Comparison (Standard Rex vs Foil 1.0 `~~ next`)

| Decls | Legacy Total (ms) | `~~ next` Total (ms) | Legacy Rex+SAST (ms) | `~~ next` Rex+SAST (ms) | Parse Ratio |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | 72.7 | 69.2 | 15.5 | 14.7 | 0.95x |
| 25 | 138.0 | 117.3 | 52.0 | 28.1 | 0.54x |
| 50 | 234.0 | 217.3 | 77.3 | 58.3 | 0.75x |
| 100 | 596.8 | 439.6 | 174.6 | 143.6 | 0.82x |

## Real Corpus Module Phase Breakdown (Exclusive, Dependencies Pre-Cached)

| Module | LOC | Decls | Own Keys | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Unacct |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `sys/types` | 1850 | 206 | 391 | **885.5** | 268.7 (30%) | 24.6 (3%) | 416.6 (47%) | 17.9 (2%) | 117.6 (13%) | 38.7 (4%) | +1.5% |
| `sys/shrine` | 465 | 68 | 398 | **315.5** | 49.6 (16%) | 37.6 (12%) | 136.9 (43%) | 17.4 (6%) | 43.1 (14%) | 15.0 (5%) | +5.0% |
| `types` | 350 | 67 | 460 | **292.2** | 44.4 (15%) | 67.9 (23%) | 168.6 (58%) | 3.45 (1%) | 14.7 (5%) | 7.95 (3%) | +0.2% |
| `stdlib/json` | 376 | 26 | 96 | **226.6** | 63.6 (28%) | 59.7 (26%) | 75.5 (33%) | 2.01 (1%) | 16.6 (7%) | 8.49 (4%) | +0.2% |
| `stdlib/rex` | 223 | 38 | 38 | **178.4** | 44.5 (25%) | 72.5 (41%) | 35.5 (20%) | 1.06 (1%) | 13.9 (8%) | 5.06 (3%) | +11.8% |
| `stdlib/lint` | 1138 | 132 | 223 | **634.1** | 202.3 (32%) | 85.0 (13%) | 229.6 (36%) | 5.22 (1%) | 72.8 (11%) | 19.1 (3%) | +3.5% |
| `stdlib/base` | 5142 | 554 | 836 | **3,566.9** | 914.8 (26%) | 96.7 (3%) | 1,885.0 (53%) | 48.8 (1%) | 522.7 (15%) | 105.9 (3%) | -0.2% |
| `namespace` | 4960 | 362 | 612 | **2,936.7** | 764.6 (26%) | 132.6 (5%) | 1,472.2 (50%) | 47.1 (2%) | 452.7 (15%) | 76.7 (3%) | -0.1% |
| `vanes` | 1226 | 109 | 232 | **831.1** | 157.2 (19%) | 127.7 (15%) | 344.5 (41%) | 13.6 (2%) | 91.3 (11%) | 21.4 (3%) | +8.9% |
| `test_fixtures/perfbench` | 94 | 20 | 31 | **203.3** | 10.9 (5%) | 142.5 (70%) | 19.6 (10%) | 0.38 (0%) | 4.57 (2%) | 4.95 (2%) | +10.9% |
| `test_fixtures/bst` | 160 | 23 | 58 | **118.1** | 48.7 (41%) | 41.0 (35%) | 27.9 (24%) | 0.96 (1%) | 8.41 (7%) | 8.57 (7%) | +0.8% |
| `test_fixtures/map` | 52 | 8 | 29 | **74.0** | 9.11 (12%) | 44.6 (60%) | 12.3 (17%) | 1.84 (2%) | 3.52 (5%) | 3.30 (4%) | -1.5% |

### Corpus Fine-Grained Elaboration & Lowering Sub-Phases (ms)

| Module | rex | sast | head | e-init | refine | derive | elab-decls | wf | extend | mc-walk | l-keys | l-ir | l-cgen | overlays | sub-cache |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| `sys/types` | 208.5 | 37.7 | 16.8 | 1.34 | 15.8 | 6.21 | 321.8 | 9.51 | 0.00 | 17.9 | 27.1 | 15.2 | 29.4 | 22 | 116 |
| `sys/shrine` | 42.8 | 4.87 | 24.3 | 6.19 | 54.4 | 7.51 | 23.6 | 26.1 | 0.00 | 17.4 | 11.4 | 6.55 | 8.56 | 14 | 16 |
| `types` | 22.3 | 4.27 | 47.5 | 12.9 | 92.6 | 9.36 | 6.85 | 42.9 | 0.00 | 3.45 | 3.62 | 0.42 | 0.74 | 8 | 8 |
| `stdlib/json` | 54.9 | 6.91 | 36.3 | 16.4 | 6.05 | 3.23 | 58.7 | 2.00 | 0.00 | 2.01 | 2.37 | 5.78 | 5.83 | 9 | 41 |
| `stdlib/rex` | 38.2 | 4.63 | 34.4 | 15.9 | 0.09 | 0.08 | 23.3 | 1.43 | 0.00 | 1.06 | 3.62 | 2.36 | 5.83 | 6 | 18 |
| `stdlib/lint` | 169.4 | 25.4 | 41.6 | 34.5 | 8.50 | 2.48 | 162.1 | 23.8 | 0.00 | 5.22 | 15.1 | 23.3 | 20.5 | 19 | 54 |
| `stdlib/base` | 772.1 | 113.1 | 51.2 | 38.2 | 31.9 | 13.9 | 1,549.9 | 56.6 | 0.01 | 48.8 | 95.5 | 146.3 | 144.0 | 210 | 328 |
| `namespace` | 632.9 | 101.9 | 92.7 | 32.2 | 77.5 | 8.00 | 1,179.3 | 49.4 | 0.00 | 47.1 | 52.8 | 153.3 | 127.5 | 261 | 165 |
| `vanes` | 135.1 | 17.3 | 88.0 | 34.7 | 10.6 | 3.54 | 287.9 | 8.00 | 0.00 | 13.6 | 11.9 | 35.3 | 15.8 | 99 | 91 |
| `test_fixtures/perfbench` | 8.45 | 1.88 | 93.9 | 36.7 | 1.13 | 0.48 | 11.3 | 1.45 | 0.00 | 0.38 | 1.17 | 0.98 | 0.81 | 4 | 10 |
| `test_fixtures/bst` | 43.4 | 3.75 | 14.6 | 1.37 | 2.76 | 1.25 | 18.8 | 0.85 | 0.00 | 0.96 | 1.62 | 1.26 | 3.38 | 0 | 10 |
| `test_fixtures/map` | 7.36 | 1.46 | 36.0 | 1.37 | 1.40 | 0.52 | 8.44 | 0.31 | 0.00 | 1.84 | 0.82 | 0.65 | 1.03 | 4 | 14 |

## Detailed Scaling Suite Breakdowns

### `scale_monomorphic` — N chained monomorphic nat->nat functions (baseline per-decl scaling)

- **Growth:** sublinear (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=0.99 (max 78.7ms), `elab.e-elab-decls`: α=0.92 (max 43.8ms), `head.build`: α=-0.04 (max 18.9ms), `lower.l-keys`: α=1.13 (max 15.4ms), `parse.sast`: α=0.80 (max 12.9ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **44.4** | 5.78 | 29.7 | 4.84 | 0.19 | 2.27 | 1.01 | 10 | 10 | 0 | 2 | 0 |
| 25 | **64.8** | 11.7 | 23.1 | 8.78 | 0.32 | 4.77 | 1.70 | 25 | 25 | 0 | 2 | 0 |
| 50 | **90.4** | 19.9 | 23.5 | 16.5 | 0.59 | 10.3 | 2.23 | 50 | 50 | 0 | 2 | 0 |
| 100 | **160.3** | 48.2 | 41.7 | 35.4 | 1.21 | 25.3 | 4.15 | 100 | 100 | 0 | 2 | 0 |
| 200 | **275.6** | 97.9 | 23.6 | 82.7 | 3.37 | 68.2 | 5.86 | 200 | 200 | 0 | 2 | 0 |

### `poly_instantiations` — N distinct nominal types instantiated across generic box/pair/outcome + generic fns

- **Growth:** sublinear (axis: `instantiations`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.08 (max 149.7ms), `parse.rex`: α=0.97 (max 105.8ms), `elab.e-refine-types`: α=0.78 (max 21.5ms), `parse.sast`: α=0.94 (max 17.4ms), `head.build`: α=0.12 (max 16.6ms)

| instantiations | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 5 | **65.1** | 12.2 | 22.3 | 16.0 | 0.51 | 3.55 | 1.57 | 18 | 61 | 25 | 0 | 0 |
| 15 | **119.4** | 28.2 | 20.5 | 56.9 | 1.08 | 9.68 | 3.19 | 38 | 121 | 75 | 0 | 0 |
| 30 | **207.3** | 66.4 | 20.4 | 93.8 | 2.44 | 18.5 | 5.16 | 68 | 211 | 150 | 0 | 0 |
| 60 | **426.8** | 127.7 | 26.0 | 201.0 | 3.84 | 56.1 | 9.90 | 128 | 391 | 300 | 0 | 0 |

### `poly_nesting_depth` — Nested generic type applications box[box[...box[nat]...]] of depth D

- **Growth:** sublinear (axis: `depth`)
- **Top sub-phase scaling:** `parse.rex`: α=1.01 (max 29.1ms), `elab.e-elab-decls`: α=1.17 (max 23.4ms), `head.build`: α=-0.03 (max 13.3ms), `parse.sast`: α=0.62 (max 2.4ms), `elab.init`: α=-0.07 (max 1.4ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | **29.5** | 2.65 | 21.8 | 2.94 | 0.12 | 1.04 | 0.74 | 6 | 10 | 1 | 0 | 0 |
| 2 | **28.3** | 3.10 | 19.0 | 3.78 | 0.13 | 1.22 | 0.84 | 8 | 12 | 2 | 0 | 0 |
| 4 | **34.5** | 5.32 | 18.5 | 7.04 | 0.16 | 1.79 | 0.97 | 12 | 16 | 4 | 0 | 0 |
| 6 | **43.3** | 8.03 | 18.9 | 12.0 | 0.19 | 2.51 | 1.22 | 16 | 20 | 6 | 0 | 0 |
| 8 | **54.6** | 11.2 | 19.4 | 18.4 | 0.24 | 3.10 | 1.50 | 20 | 24 | 8 | 0 | 0 |
| 12 | **97.6** | 32.7 | 19.3 | 38.0 | 0.30 | 4.58 | 2.35 | 28 | 32 | 12 | 0 | 0 |

### `poly_infer_flat` — N flat calls to generic functions using type inference (no [...] brackets)

- **Growth:** sublinear (axis: `calls`)
- **Top sub-phase scaling:** `parse.rex`: α=1.01 (max 64.9ms), `elab.e-elab-decls`: α=1.00 (max 57.0ms), `head.build`: α=0.00 (max 13.8ms), `parse.sast`: α=0.84 (max 10.4ms), `lower.l-codegen`: α=0.97 (max 9.0ms)

| calls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **47.7** | 9.62 | 24.6 | 8.42 | 0.26 | 3.21 | 1.23 | 14 | 18 | 1 | 0 | 0 |
| 25 | **72.5** | 16.9 | 18.7 | 14.3 | 0.47 | 6.11 | 1.78 | 29 | 33 | 1 | 0 | 0 |
| 50 | **113.6** | 46.9 | 20.3 | 28.5 | 0.88 | 13.1 | 3.30 | 54 | 58 | 1 | 0 | 0 |
| 100 | **204.2** | 78.5 | 20.7 | 72.1 | 1.76 | 27.3 | 5.10 | 104 | 108 | 1 | 0 | 0 |

### `poly_explicit_flat` — Control for poly_infer_flat: same N flat generic calls with explicit [T]

- **Growth:** sublinear (axis: `calls`)
- **Top sub-phase scaling:** `parse.rex`: α=0.97 (max 78.4ms), `elab.e-elab-decls`: α=1.07 (max 69.4ms), `head.build`: α=-0.02 (max 13.9ms), `parse.sast`: α=0.85 (max 11.8ms), `lower.l-codegen`: α=0.95 (max 9.3ms)

| calls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **50.0** | 10.4 | 22.5 | 9.29 | 0.28 | 3.70 | 1.38 | 14 | 18 | 1 | 10 | 0 |
| 25 | **79.7** | 20.5 | 19.6 | 17.9 | 0.48 | 6.19 | 2.08 | 29 | 33 | 1 | 25 | 0 |
| 50 | **127.8** | 39.8 | 19.7 | 48.4 | 0.87 | 13.1 | 3.35 | 54 | 58 | 1 | 50 | 0 |
| 100 | **244.2** | 97.1 | 20.9 | 84.3 | 1.72 | 29.2 | 6.06 | 104 | 108 | 1 | 100 | 0 |

### `poly_infer_nested` — Nested inferred generic calls (id (id (... x))) of depth D (tests 2^D re-elaboration)

- **Growth:** ~O(1) (axis: `depth`)
- **Top sub-phase scaling:** `head.build`: α=-0.00 (max 16.0ms), `elab.init`: α=0.01 (max 2.1ms), `parse.rex`: α=0.28 (max 1.1ms), `elab.e-elab-decls`: α=0.38 (max 0.8ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **25.6** | 1.06 | 22.1 | 0.97 | 0.07 | 0.51 | 0.60 | 2 | 2 | 0 | 0 | 0 |
| 4 | **21.8** | 1.01 | 18.4 | 0.82 | 0.07 | 0.50 | 0.60 | 2 | 2 | 0 | 0 | 0 |
| 6 | **22.2** | 1.03 | 18.7 | 0.91 | 0.08 | 0.52 | 0.61 | 2 | 2 | 0 | 0 | 0 |
| 8 | **30.7** | 1.60 | 25.7 | 1.38 | 0.09 | 0.83 | 0.82 | 2 | 2 | 0 | 0 | 0 |
| 10 | **25.6** | 1.57 | 21.2 | 1.19 | 0.08 | 0.59 | 0.61 | 2 | 2 | 0 | 0 | 0 |
| 12 | **23.6** | 1.31 | 19.5 | 1.14 | 0.08 | 0.61 | 0.64 | 2 | 2 | 0 | 0 | 0 |

### `poly_explicit_nested` — Control for poly_infer_nested: nested explicit (id[nat] ...) of depth D

- **Growth:** ~O(1) (axis: `depth`)
- **Top sub-phase scaling:** `head.build`: α=0.03 (max 14.3ms), `elab.init`: α=0.08 (max 2.0ms), `parse.rex`: α=0.33 (max 1.4ms), `elab.e-elab-decls`: α=0.52 (max 1.1ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **25.8** | 1.10 | 22.0 | 0.92 | 0.07 | 0.50 | 0.62 | 2 | 2 | 0 | 0 | 0 |
| 4 | **22.4** | 1.22 | 18.7 | 0.96 | 0.07 | 0.55 | 0.58 | 2 | 2 | 0 | 0 | 0 |
| 6 | **23.2** | 1.27 | 19.1 | 1.07 | 0.08 | 0.53 | 0.65 | 2 | 2 | 0 | 0 | 0 |
| 8 | **29.1** | 1.60 | 23.1 | 1.41 | 0.07 | 0.59 | 0.64 | 2 | 2 | 0 | 0 | 0 |
| 10 | **27.8** | 1.63 | 22.6 | 1.57 | 0.07 | 0.61 | 0.74 | 2 | 2 | 0 | 0 | 0 |
| 12 | **27.8** | 1.85 | 21.8 | 1.88 | 0.08 | 0.71 | 0.76 | 2 | 2 | 0 | 0 | 0 |

### `poly_const_generics` — N distinct const-generic instantiations ctree[nat cmp_i] (stresses materialize-consts)

- **Growth:** sublinear (axis: `instantiations`)
- **Top sub-phase scaling:** `parse.rex`: α=0.69 (max 49.6ms), `elab.e-elab-decls`: α=0.63 (max 41.1ms), `phase.materialize`: α=1.13 (max 29.4ms), `lower.l-codegen`: α=1.00 (max 15.3ms), `head.build`: α=-0.07 (max 15.1ms)

| instantiations | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 2 | **62.0** | 10.3 | 24.5 | 14.0 | 1.35 | 3.56 | 1.55 | 9 | 30 | 4 | 9 | 4 |
| 4 | **72.4** | 11.0 | 20.1 | 14.2 | 2.89 | 6.67 | 2.27 | 13 | 38 | 8 | 11 | 8 |
| 8 | **89.7** | 17.6 | 19.0 | 20.7 | 4.63 | 13.1 | 3.04 | 21 | 54 | 16 | 15 | 16 |
| 16 | **139.7** | 41.1 | 18.7 | 35.6 | 9.38 | 29.6 | 4.92 | 37 | 86 | 32 | 23 | 32 |
| 24 | **212.6** | 57.1 | 27.4 | 50.9 | 29.4 | 44.8 | 7.34 | 53 | 118 | 48 | 31 | 48 |

### `feature_record_fields` — Single nominal record with N named fields (generates 3N+1 derived entries)

- **Growth:** sublinear (axis: `fields`)
- **Top sub-phase scaling:** `head.build`: α=-0.08 (max 15.8ms), `elab.e-refine-types`: α=0.98 (max 11.5ms), `parse.rex`: α=0.63 (max 8.6ms), `elab.e-elab-decls`: α=0.40 (max 4.7ms), `phase.materialize`: α=0.80 (max 1.7ms)

| fields | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **32.7** | 2.15 | 24.6 | 3.58 | 0.19 | 0.94 | 0.89 | 3 | 16 | 0 | 5 | 0 |
| 8 | **27.9** | 2.19 | 19.7 | 3.60 | 0.23 | 1.09 | 0.83 | 3 | 28 | 0 | 5 | 0 |
| 16 | **31.1** | 3.22 | 18.8 | 5.18 | 0.43 | 1.74 | 0.97 | 3 | 52 | 0 | 5 | 0 |
| 32 | **54.0** | 5.41 | 19.2 | 8.90 | 0.74 | 2.97 | 1.42 | 3 | 100 | 0 | 5 | 0 |
| 64 | **73.4** | 10.00 | 19.5 | 17.9 | 1.70 | 5.99 | 2.10 | 3 | 196 | 0 | 5 | 0 |

### `feature_record_count` — N distinct 4-field nominal records with construction and field updates

- **Growth:** ~O(N) (axis: `records`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.02 (max 147.2ms), `parse.rex`: α=1.02 (max 120.2ms), `elab.e-refine-types`: α=1.03 (max 86.9ms), `parse.sast`: α=0.98 (max 23.6ms), `lower.l-keys`: α=1.09 (max 17.6ms)

| records | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **90.7** | 15.9 | 27.4 | 31.6 | 1.12 | 6.50 | 2.15 | 20 | 150 | 0 | 2 | 0 |
| 25 | **134.5** | 33.2 | 19.4 | 61.3 | 2.62 | 15.2 | 4.05 | 50 | 375 | 0 | 2 | 0 |
| 50 | **299.1** | 83.2 | 25.0 | 122.7 | 5.64 | 51.5 | 7.62 | 100 | 750 | 0 | 2 | 0 |
| 100 | **572.5** | 155.7 | 21.2 | 265.1 | 11.2 | 114.1 | 14.2 | 200 | 1500 | 0 | 2 | 0 |

### `feature_sums_matching` — Payload sum + nullary enum with N variants and exhaustive pattern match

- **Growth:** sublinear (axis: `variants`)
- **Top sub-phase scaling:** `elab.e-refine-types`: α=1.11 (max 64.0ms), `parse.rex`: α=0.97 (max 49.3ms), `elab.e-derive-sums`: α=0.99 (max 25.9ms), `elab.e-elab-decls`: α=0.92 (max 20.4ms), `head.build`: α=-0.00 (max 15.5ms)

| variants | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **39.6** | 4.07 | 23.4 | 8.03 | 0.34 | 2.16 | 1.04 | 12 | 45 | 0 | 6 | 0 |
| 8 | **55.9** | 7.75 | 24.6 | 15.9 | 0.80 | 3.79 | 1.63 | 20 | 85 | 0 | 10 | 0 |
| 16 | **81.9** | 11.9 | 19.9 | 25.5 | 1.11 | 5.78 | 1.97 | 36 | 165 | 0 | 18 | 0 |
| 32 | **148.3** | 24.0 | 23.6 | 80.4 | 2.81 | 11.5 | 3.53 | 68 | 325 | 0 | 34 | 0 |
| 64 | **248.4** | 57.6 | 21.3 | 128.7 | 4.36 | 22.2 | 6.10 | 132 | 645 | 0 | 66 | 0 |

### `feature_ufcs_chains` — Monomorphic and generic UFCS method chains of length N

- **Growth:** ~O(1) (axis: `chain_len`)
- **Top sub-phase scaling:** `head.build`: α=-0.05 (max 13.4ms), `elab.e-elab-decls`: α=0.59 (max 12.7ms), `parse.rex`: α=0.30 (max 4.3ms), `lower.l-codegen`: α=0.77 (max 2.8ms), `elab.init`: α=-0.06 (max 1.4ms)

| chain_len | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **33.4** | 3.00 | 22.4 | 5.33 | 0.17 | 1.40 | 0.88 | 6 | 14 | 1 | 2 | 0 |
| 25 | **31.2** | 2.92 | 18.6 | 6.33 | 0.20 | 1.78 | 0.90 | 6 | 14 | 1 | 2 | 0 |
| 50 | **36.8** | 3.78 | 18.8 | 8.74 | 0.26 | 2.63 | 1.05 | 6 | 14 | 1 | 2 | 0 |
| 100 | **46.6** | 5.51 | 19.0 | 14.6 | 0.39 | 4.69 | 1.39 | 6 | 14 | 1 | 2 | 0 |

### `feature_alias_depth` — Transparent type alias chain of depth D with UFCS method resolution

- **Growth:** ~O(1) (axis: `depth`)
- **Top sub-phase scaling:** `head.build`: α=-0.10 (max 13.7ms), `elab.e-elab-decls`: α=0.22 (max 1.5ms), `elab.init`: α=-0.07 (max 1.4ms), `parse.rex`: α=0.07 (max 1.1ms), `elab.e-refine-types`: α=0.29 (max 0.8ms)

| depth | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 1 | **27.8** | 1.44 | 22.0 | 2.36 | 0.11 | 0.67 | 0.64 | 4 | 8 | 0 | 5 | 0 |
| 2 | **24.9** | 1.35 | 19.2 | 2.42 | 0.11 | 0.62 | 0.68 | 5 | 9 | 0 | 5 | 0 |
| 4 | **24.9** | 1.54 | 18.5 | 3.00 | 0.11 | 0.63 | 0.73 | 7 | 11 | 0 | 5 | 0 |
| 6 | **25.9** | 1.64 | 18.6 | 3.86 | 0.12 | 0.70 | 0.66 | 9 | 13 | 0 | 5 | 0 |

### `feature_subtyping_joins` — Unannotated branch joins + union/pail/HOF subtyping over N distinct row types

- **Growth:** sublinear (axis: `types`)
- **Top sub-phase scaling:** `elab.e-elab-decls`: α=1.59 (max 60.8ms), `elab.e-refine-types`: α=1.02 (max 17.8ms), `head.build`: α=-0.03 (max 14.0ms), `parse.rex`: α=0.78 (max 13.7ms), `elab.e-derive-sums`: α=0.99 (max 6.8ms)

| types | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 4 | **38.1** | 3.63 | 23.7 | 7.00 | 0.35 | 1.80 | 0.98 | 9 | 45 | 0 | 12 | 0 |
| 8 | **60.0** | 5.18 | 21.7 | 13.0 | 0.56 | 3.07 | 1.31 | 13 | 85 | 0 | 24 | 0 |
| 16 | **82.3** | 8.46 | 20.4 | 31.2 | 1.15 | 5.14 | 1.93 | 21 | 165 | 0 | 48 | 0 |
| 32 | **162.4** | 17.0 | 20.9 | 102.7 | 2.32 | 9.26 | 3.26 | 37 | 325 | 0 | 96 | 0 |

### `feature_closures_locals` — N sequential local bindings, N inline lambdas, bare-face lookup, and % loop

- **Growth:** sublinear (axis: `bindings`)
- **Top sub-phase scaling:** `parse.rex`: α=0.86 (max 54.3ms), `elab.e-elab-decls`: α=0.84 (max 28.3ms), `head.build`: α=-0.12 (max 16.2ms), `lower.l-codegen`: α=1.05 (max 9.9ms), `parse.sast`: α=0.70 (max 5.4ms)

| bindings | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **47.5** | 8.81 | 26.0 | 6.27 | 0.27 | 2.82 | 1.19 | 5 | 12 | 0 | 3 | 0 |
| 25 | **49.5** | 13.7 | 21.1 | 9.15 | 0.37 | 2.96 | 1.58 | 5 | 12 | 0 | 3 | 0 |
| 50 | **88.9** | 25.6 | 20.6 | 17.7 | 0.60 | 6.18 | 2.38 | 5 | 12 | 0 | 3 | 0 |
| 100 | **137.0** | 62.5 | 20.0 | 32.3 | 1.05 | 13.6 | 3.93 | 5 | 12 | 0 | 3 | 0 |

### `feature_import_surface` — Fixed 3-decl leaf module compiled over progressively larger import closures

- **Growth:** sublinear (axis: `visible_marks`)
- **Top sub-phase scaling:** `head.build`: α=0.64 (max 125.4ms), `elab.init`: α=1.04 (max 48.0ms), `parse.rex`: α=-0.04 (max 1.5ms), `elab.e-elab-decls`: α=0.11 (max 1.3ms), `elab.e-refine-types`: α=0.03 (max 0.8ms)

| tier | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| none | **37.4** | 1.92 | 30.2 | 2.86 | 0.15 | 0.90 | 0.93 | 3 | 10 | 0 | 4 | 0 |
| sys_types | **49.9** | 1.46 | 42.4 | 2.90 | 0.15 | 0.78 | 1.06 | 3 | 10 | 0 | 4 | 0 |
| types | **74.0** | 1.34 | 61.2 | 2.65 | 0.13 | 0.71 | 1.60 | 3 | 10 | 0 | 4 | 0 |
| stdlib_base | **120.3** | 1.45 | 111.2 | 3.00 | 0.15 | 0.71 | 3.12 | 3 | 10 | 0 | 4 | 0 |
| namespace | **141.2** | 1.17 | 132.6 | 2.49 | 0.12 | 0.60 | 3.73 | 3 | 10 | 0 | 4 | 0 |
| vanes | **205.8** | 2.49 | 191.6 | 3.45 | 0.17 | 0.78 | 4.91 | 3 | 10 | 0 | 4 | 0 |

### `feature_syntax_legacy` — Standard Foil syntax with N generic records + functions (baseline for ~~ next)

- **Growth:** ~O(N) (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=1.09 (max 143.3ms), `elab.e-elab-decls`: α=1.13 (max 90.4ms), `elab.e-refine-types`: α=1.16 (max 77.0ms), `parse.sast`: α=0.91 (max 23.5ms), `head.build`: α=0.04 (max 20.6ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **72.7** | 15.5 | 29.5 | 16.8 | 1.07 | 4.62 | 2.22 | 20 | 90 | 0 | 2 | 0 |
| 25 | **138.0** | 52.0 | 25.6 | 40.5 | 1.77 | 12.4 | 3.86 | 50 | 225 | 0 | 2 | 0 |
| 50 | **234.0** | 77.3 | 24.8 | 92.5 | 3.45 | 26.0 | 6.77 | 100 | 450 | 0 | 2 | 0 |
| 100 | **596.8** | 174.6 | 30.7 | 244.3 | 8.32 | 96.6 | 15.7 | 200 | 900 | 0 | 2 | 0 |

### `feature_syntax_next` — Equivalent Foil 1.0 (~~ next) syntax with N generic records + functions

- **Growth:** ~O(N) (axis: `decls`)
- **Top sub-phase scaling:** `parse.rex`: α=1.00 (max 107.5ms), `elab.e-elab-decls`: α=1.18 (max 84.8ms), `elab.e-refine-types`: α=1.03 (max 48.7ms), `parse.sast`: α=0.93 (max 26.6ms), `head.build`: α=-0.02 (max 17.6ms)

| decls | Total (ms) | Parse | Imp+Head | Elab | Mat | Lower | Fin | Decls | OwnKeys | Overlays | SubCache | MatConst |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 10 | **69.2** | 14.7 | 28.0 | 14.1 | 0.65 | 3.72 | 1.88 | 20 | 90 | 0 | 2 | 0 |
| 25 | **117.3** | 28.1 | 35.7 | 35.2 | 1.55 | 10.7 | 3.57 | 50 | 225 | 0 | 2 | 0 |
| 50 | **217.3** | 58.3 | 22.6 | 87.0 | 3.34 | 25.2 | 6.12 | 100 | 450 | 0 | 2 | 0 |
| 100 | **439.6** | 143.6 | 24.9 | 174.0 | 6.63 | 75.2 | 11.6 | 200 | 900 | 0 | 2 | 0 |

