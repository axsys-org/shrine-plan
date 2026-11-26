# Test cycle phase profile

Fresh workers, warm compiler snapshot. Seconds; medians of serial samples.
Runtime phases are nested. Host process time also includes startup, snapshot commit and teardown.
Native case execution includes fixtures created inside the case. Legacy Reaver assertions run during module loading.

| Kind | Scenario | n | Cycle median | Cycle range | Process median | Source copy median | Snapshot copy median |
|---|---|---:|---:|---:|---:|---:|---:|
| native | initial-preparation | 1 | 18.756480 | 18.756480–18.756480 | 0.123403 | 0.076046 | 0.045817 |
| native | unchanged | 3 | 0.243298 | 0.237792–0.257543 | 0.128249 | 0.079558 | 0.012411 |
| native | test-edit | 3 | 3.694127 | 3.630483–3.744516 | 0.076379 | 0.077707 | 0.021751 |
| native | dependency-edit | 3 | 3.925972 | 3.908624–3.966332 | 0.077599 | 0.069802 | 0.025111 |
| native | control-preparation | 1 | 19.273852 | 19.273852–19.273852 | 0.040000 | 0.083235 | — |
| native | control-unchanged | 1 | 0.159593 | 0.159593–0.159593 | 0.039000 | 0.080790 | — |
| docs | initial-preparation | 1 | 4.025549 | 4.025549–4.025549 | 0.124706 | 0.070139 | 0.031772 |
| docs | unchanged | 3 | 0.249236 | 0.246575–0.251111 | 0.130509 | 0.069560 | 0.021678 |
| docs | test-edit | 3 | 3.932973 | 3.924046–4.061330 | 0.130778 | 0.072860 | 0.032399 |
| docs | dependency-edit | 3 | 4.097683 | 4.023876–4.140991 | 0.127083 | 0.078583 | 0.029561 |
| docs | control-preparation | 1 | 0.188953 | 0.188953–0.188953 | 0.074000 | 0.075361 | — |
| docs | control-unchanged | 1 | 0.178924 | 0.178924–0.178924 | 0.074000 | 0.067288 | — |

## Artifact preparation

| Kind | Scenario | Preparation median (s) | Compiled modules | Cached artifacts |
|---|---|---:|---|---|
| native | initial-preparation | 18.502380 | 7 | 9 |
| native | unchanged | 0.020102 | 0, 0, 0 | 9, 9, 9 |
| native | test-edit | 3.508027 | 1, 1, 1 | 9, 9, 9 |
| native | dependency-edit | 3.727689 | 2, 2, 2 | 9, 9, 9 |
| native | control-preparation | 19.099179 | 7 | 9 |
| native | control-unchanged | 0.020736 | 0 | 9 |
| docs | initial-preparation | 3.790371 | 2 | 9 |
| docs | unchanged | 0.020288 | 0, 0, 0 | 9, 9, 9 |
| docs | test-edit | 3.687041 | 1, 1, 1 | 9, 9, 9 |
| docs | dependency-edit | 3.849492 | 2, 2, 2 | 9, 9, 9 |
| docs | control-preparation | 0.020364 | 0 | 9 |
| docs | control-unchanged | 0.019902 | 0 | 9 |

## Runtime phases

Sum repeated instances within a sample, then take the median. Inclusive parents contain their children.

| Kind | Scenario | Phase | Inclusive median (s) | Exclusive median (s) |
|---|---|---|---:|---:|
| native | initial-preparation | preparation.runtime.group | 18.392831 | 0.098766 |
| native | initial-preparation | preparation.module.load | 4.581190 | 4.581190 |
| native | initial-preparation | preparation.cache.invalidate | 0.000081 | 0.000081 |
| native | initial-preparation | preparation.prepare | 6.052831 | 6.052831 |
| native | initial-preparation | preparation.compile | 7.659963 | 7.659963 |
| native | initial-preparation | runtime.group | 0.050504 | 0.013992 |
| native | initial-preparation | suite.run | 0.036512 | 0.000332 |
| native | initial-preparation | artifact.select | 0.000801 | 0.000801 |
| native | initial-preparation | execute | 0.035379 | 0.000755 |
| native | initial-preparation | native.setup | 0.034243 | 0.034243 |
| native | initial-preparation | case.execute | 0.000381 | 0.000381 |
| native | unchanged | runtime.group | 0.046347 | 0.010293 |
| native | unchanged | suite.run | 0.035678 | 0.000336 |
| native | unchanged | artifact.select | 0.000816 | 0.000816 |
| native | unchanged | execute | 0.034511 | 0.000784 |
| native | unchanged | native.setup | 0.033126 | 0.033126 |
| native | unchanged | case.execute | 0.000365 | 0.000365 |
| native | test-edit | preparation.runtime.group | 3.409398 | 0.096365 |
| native | test-edit | preparation.cache.invalidate | 0.004589 | 0.004589 |
| native | test-edit | preparation.prepare | 3.127312 | 3.127312 |
| native | test-edit | preparation.compile | 0.183326 | 0.183326 |
| native | test-edit | runtime.group | 0.050068 | 0.011713 |
| native | test-edit | suite.run | 0.038323 | 0.000347 |
| native | test-edit | artifact.select | 0.000847 | 0.000847 |
| native | test-edit | execute | 0.037134 | 0.000752 |
| native | test-edit | native.setup | 0.036002 | 0.036002 |
| native | test-edit | case.execute | 0.000380 | 0.000380 |
| native | dependency-edit | preparation.runtime.group | 3.631292 | 0.087251 |
| native | dependency-edit | preparation.cache.invalidate | 0.004489 | 0.004489 |
| native | dependency-edit | preparation.prepare | 2.958509 | 2.958509 |
| native | dependency-edit | preparation.compile | 0.580779 | 0.580779 |
| native | dependency-edit | runtime.group | 0.048318 | 0.012757 |
| native | dependency-edit | suite.run | 0.037273 | 0.000304 |
| native | dependency-edit | artifact.select | 0.000785 | 0.000785 |
| native | dependency-edit | execute | 0.036199 | 0.000720 |
| native | dependency-edit | native.setup | 0.035110 | 0.035110 |
| native | dependency-edit | case.execute | 0.000369 | 0.000369 |
| docs | initial-preparation | preparation.runtime.group | 3.649018 | 0.100573 |
| docs | initial-preparation | preparation.cache.invalidate | 0.004411 | 0.004411 |
| docs | initial-preparation | preparation.prepare | 2.952471 | 2.952471 |
| docs | initial-preparation | preparation.compile | 0.591563 | 0.591563 |
| docs | initial-preparation | runtime.group | 0.057435 | 0.013365 |
| docs | initial-preparation | suite.run | 0.044070 | 0.000367 |
| docs | initial-preparation | artifact.select | 0.000934 | 0.000934 |
| docs | initial-preparation | execute | 0.042769 | 0.002136 |
| docs | initial-preparation | docs.setup | 0.035389 | 0.035389 |
| docs | initial-preparation | case.execute | 0.005244 | 0.005244 |
| docs | unchanged | runtime.group | 0.053772 | 0.010777 |
| docs | unchanged | suite.run | 0.042949 | 0.000317 |
| docs | unchanged | artifact.select | 0.000815 | 0.000815 |
| docs | unchanged | execute | 0.041817 | 0.002073 |
| docs | unchanged | docs.setup | 0.034610 | 0.034610 |
| docs | unchanged | case.execute | 0.005361 | 0.005361 |
| docs | test-edit | preparation.runtime.group | 3.549468 | 0.098562 |
| docs | test-edit | preparation.cache.invalidate | 0.004634 | 0.004634 |
| docs | test-edit | preparation.prepare | 3.257150 | 3.257150 |
| docs | test-edit | preparation.compile | 0.199415 | 0.199415 |
| docs | test-edit | runtime.group | 0.064117 | 0.014168 |
| docs | test-edit | suite.run | 0.049949 | 0.000353 |
| docs | test-edit | artifact.select | 0.000903 | 0.000903 |
| docs | test-edit | execute | 0.048693 | 0.002396 |
| docs | test-edit | docs.setup | 0.040662 | 0.040662 |
| docs | test-edit | case.execute | 0.005635 | 0.005635 |
| docs | dependency-edit | preparation.runtime.group | 3.709381 | 0.057810 |
| docs | dependency-edit | preparation.cache.invalidate | 0.004788 | 0.004788 |
| docs | dependency-edit | preparation.prepare | 3.050478 | 3.050478 |
| docs | dependency-edit | preparation.compile | 0.600235 | 0.600235 |
| docs | dependency-edit | runtime.group | 0.057527 | 0.013901 |
| docs | dependency-edit | suite.run | 0.043870 | 0.000334 |
| docs | dependency-edit | artifact.select | 0.000842 | 0.000842 |
| docs | dependency-edit | execute | 0.042740 | 0.002066 |
| docs | dependency-edit | docs.setup | 0.035633 | 0.035633 |
| docs | dependency-edit | case.execute | 0.005262 | 0.005262 |
