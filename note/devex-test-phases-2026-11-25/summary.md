# Test cycle phase profile

Fresh workers, warm compiler snapshot. Seconds; medians of serial samples.
Runtime phases are nested. Host process time also includes startup, snapshot commit and teardown.
Native case execution includes fixtures created inside the case. Legacy Reaver assertions run during module loading.

| Kind | Scenario | n | Cycle median | Cycle range | Process median | Source copy median | Snapshot copy median |
|---|---|---:|---:|---:|---:|---:|---:|
| native | unchanged | 3 | 18.674392 | 18.577684–18.898473 | 18.586350 | 0.067640 | 0.004270 |
| native | test-edit | 3 | 18.228156 | 17.894000–18.500598 | 18.145547 | 0.068950 | 0.004269 |
| native | dependency-edit | 3 | 18.576273 | 18.304240–19.478140 | 18.487568 | 0.073963 | 0.004709 |
| native | control-unchanged | 1 | 18.482652 | 18.482652–18.482652 | 18.402000 | 0.067818 | — |
| docs | unchanged | 3 | 18.339081 | 18.323598–18.389866 | 18.257511 | 0.067512 | 0.004555 |
| docs | test-edit | 3 | 18.565478 | 18.484240–18.846570 | 18.467619 | 0.070293 | 0.004500 |
| docs | dependency-edit | 3 | 19.272991 | 18.420129–20.289271 | 19.188369 | 0.073136 | 0.004558 |
| docs | control-unchanged | 1 | 20.867995 | 20.867995–20.867995 | 20.776000 | 0.077333 | — |
| reaver | unchanged | 3 | 0.217143 | 0.216177–0.224987 | 0.131059 | 0.076672 | 0.004827 |
| reaver | test-edit | 3 | 0.213737 | 0.213297–0.221751 | 0.128727 | 0.073707 | 0.005144 |
| reaver | dependency-edit | 3 | 0.218733 | 0.217528–0.223542 | 0.131469 | 0.077798 | 0.005116 |
| reaver | control-unchanged | 1 | 0.218525 | 0.218525–0.218525 | 0.132000 | 0.074584 | — |
| reaver-legacy | unchanged | 3 | 0.185971 | 0.177718–0.186273 | 0.077734 | 0.093428 | 0.005154 |
| reaver-legacy | test-edit | 3 | 0.168211 | 0.166064–0.170640 | 0.076589 | 0.079664 | 0.004777 |
| reaver-legacy | dependency-edit | 3 | 0.169123 | 0.162815–0.173847 | 0.075472 | 0.079099 | 0.004762 |
| reaver-legacy | control-unchanged | 1 | 0.170689 | 0.170689–0.170689 | 0.081000 | 0.076856 | — |

## Runtime phases

Sum repeated instances within a sample, then take the median. Inclusive parents contain their children.

| Kind | Scenario | Phase | Inclusive median (s) | Exclusive median (s) |
|---|---|---|---:|---:|
| native | unchanged | runtime.group | 18.510699 | 0.017049 |
| native | unchanged | module.load | 4.586611 | 4.586611 |
| native | unchanged | suite.run | 13.905133 | 0.000314 |
| native | unchanged | prepare | 6.212386 | 6.212386 |
| native | unchanged | compile | 7.559810 | 7.559810 |
| native | unchanged | artifact.select | 0.000044 | 0.000044 |
| native | unchanged | execute | 0.039214 | 0.000411 |
| native | unchanged | native.setup | 0.038517 | 0.038517 |
| native | unchanged | case.execute | 0.000272 | 0.000272 |
| native | test-edit | runtime.group | 18.050739 | 0.020111 |
| native | test-edit | module.load | 4.537894 | 4.537894 |
| native | test-edit | suite.run | 13.492642 | 0.000280 |
| native | test-edit | prepare | 6.079370 | 6.079370 |
| native | test-edit | compile | 7.373644 | 7.373644 |
| native | test-edit | artifact.select | 0.000044 | 0.000044 |
| native | test-edit | execute | 0.039276 | 0.000383 |
| native | test-edit | native.setup | 0.038615 | 0.038615 |
| native | test-edit | case.execute | 0.000265 | 0.000265 |
| native | dependency-edit | runtime.group | 18.417568 | 0.017211 |
| native | dependency-edit | module.load | 4.551081 | 4.551081 |
| native | dependency-edit | suite.run | 13.865678 | 0.000276 |
| native | dependency-edit | prepare | 6.159812 | 6.159812 |
| native | dependency-edit | compile | 7.634469 | 7.634469 |
| native | dependency-edit | artifact.select | 0.000043 | 0.000043 |
| native | dependency-edit | execute | 0.038517 | 0.000378 |
| native | dependency-edit | native.setup | 0.037884 | 0.037884 |
| native | dependency-edit | case.execute | 0.000253 | 0.000253 |
| docs | unchanged | runtime.group | 18.182514 | 0.016635 |
| docs | unchanged | module.load | 4.535748 | 4.535748 |
| docs | unchanged | suite.run | 13.645739 | 0.000270 |
| docs | unchanged | prepare | 6.121698 | 6.121698 |
| docs | unchanged | compile | 7.479784 | 7.479784 |
| docs | unchanged | artifact.select | 0.000042 | 0.000042 |
| docs | unchanged | execute | 0.043969 | 0.001277 |
| docs | unchanged | docs.setup | 0.041188 | 0.041188 |
| docs | unchanged | case.execute | 0.001552 | 0.001552 |
| docs | test-edit | runtime.group | 18.378650 | 0.015409 |
| docs | test-edit | module.load | 4.636698 | 4.636698 |
| docs | test-edit | suite.run | 13.764581 | 0.000306 |
| docs | test-edit | prepare | 6.134282 | 6.134282 |
| docs | test-edit | compile | 7.587865 | 7.587865 |
| docs | test-edit | artifact.select | 0.000045 | 0.000045 |
| docs | test-edit | execute | 0.044200 | 0.001298 |
| docs | test-edit | docs.setup | 0.041323 | 0.041323 |
| docs | test-edit | case.execute | 0.001614 | 0.001614 |
| docs | dependency-edit | runtime.group | 19.128163 | 0.017567 |
| docs | dependency-edit | module.load | 4.593319 | 4.593319 |
| docs | dependency-edit | suite.run | 14.546620 | 0.000355 |
| docs | dependency-edit | prepare | 6.320462 | 6.320462 |
| docs | dependency-edit | compile | 8.176854 | 8.176854 |
| docs | dependency-edit | artifact.select | 0.000077 | 0.000077 |
| docs | dependency-edit | execute | 0.048667 | 0.001462 |
| docs | dependency-edit | docs.setup | 0.045303 | 0.045303 |
| docs | dependency-edit | case.execute | 0.001737 | 0.001737 |
| reaver | unchanged | runtime.group | 0.053840 | 0.016290 |
| reaver | unchanged | module.load | 0.037411 | 0.037411 |
| reaver | unchanged | fixture.setup | 0.000096 | 0.000096 |
| reaver | unchanged | entrypoint.execute | 0.000752 | 0.000752 |
| reaver | test-edit | runtime.group | 0.052916 | 0.015532 |
| reaver | test-edit | module.load | 0.036737 | 0.036737 |
| reaver | test-edit | fixture.setup | 0.000094 | 0.000094 |
| reaver | test-edit | entrypoint.execute | 0.000740 | 0.000740 |
| reaver | dependency-edit | runtime.group | 0.054777 | 0.016448 |
| reaver | dependency-edit | module.load | 0.038104 | 0.038104 |
| reaver | dependency-edit | fixture.setup | 0.000098 | 0.000098 |
| reaver | dependency-edit | entrypoint.execute | 0.000732 | 0.000732 |
| reaver-legacy | unchanged | runtime.group | 0.020187 | 0.001883 |
| reaver-legacy | unchanged | module.load | 0.018494 | 0.018494 |
| reaver-legacy | test-edit | runtime.group | 0.019976 | 0.001729 |
| reaver-legacy | test-edit | module.load | 0.018247 | 0.018247 |
| reaver-legacy | dependency-edit | runtime.group | 0.019112 | 0.001720 |
| reaver-legacy | dependency-edit | module.load | 0.017417 | 0.017417 |
