# Development cycle profile

Inclusive wall times; nested spans overlap and must not be added. Sequential samples, no percentile claims.

| Event | n | Median (s) | Min (s) | Max (s) |
|---|---:|---:|---:|---:|
| setup.freeze_sources | 1 | 0.071 | 0.071 | 0.071 |
| setup.instrument_reload | 1 | 0.001 | 0.001 | 0.001 |
| setup.compiler_cold | 1 | 3.779 | 3.779 | 3.779 |
| setup.boot_repl | 1 | 1.455 | 1.455 | 1.455 |
| setup.load_compiler | 1 | 2.292 | 2.292 | 2.292 |
| setup.compiler_cache_hit | 3 | 0.004 | 0.004 | 0.005 |
| live.launch_to_http | 1 | 29.701 | 29.701 | 29.701 |
| live.http_to_editor_ready | 1 | 1.257 | 1.257 | 1.257 |
| live.write_to_ack | 3 | 0.021 | 0.020 | 0.227 |
| live.read_snapshot | 3 | 0.001 | 0.001 | 0.001 |
| live.mount_edit_to_reload | 3 | 1.334 | 1.284 | 1.706 |
| live.core_unchanged_reload | 3 | 5.865 | 5.836 | 7.602 |
| measurement.validate_reload_phases | 6 | 0.001 | 0.001 | 0.001 |
| live.core_edit_to_reload | 3 | 6.625 | 6.617 | 6.647 |
| live.verify_after_core_reload | 3 | 0.001 | 0.001 | 0.001 |
