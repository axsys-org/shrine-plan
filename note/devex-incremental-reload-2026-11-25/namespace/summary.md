# Development cycle profile

Inclusive wall times; nested spans overlap and must not be added. Sequential samples, no percentile claims.

| Event | n | Median (s) | Min (s) | Max (s) |
|---|---:|---:|---:|---:|
| setup.freeze_sources | 1 | 0.076 | 0.076 | 0.076 |
| setup.instrument_reload | 1 | 0.001 | 0.001 | 0.001 |
| setup.compiler_cold | 1 | 3.699 | 3.699 | 3.699 |
| setup.boot_repl | 1 | 1.417 | 1.417 | 1.417 |
| setup.load_compiler | 1 | 2.252 | 2.252 | 2.252 |
| setup.compiler_cache_hit | 3 | 0.004 | 0.004 | 0.005 |
| live.launch_to_http | 1 | 29.331 | 29.331 | 29.331 |
| live.http_to_editor_ready | 1 | 1.224 | 1.224 | 1.224 |
| live.write_to_ack | 3 | 0.021 | 0.021 | 0.222 |
| live.read_snapshot | 3 | 0.001 | 0.001 | 0.001 |
| live.mount_edit_to_reload | 3 | 1.287 | 1.279 | 1.654 |
| live.core_unchanged_reload | 3 | 5.897 | 5.886 | 7.219 |
| measurement.validate_reload_phases | 6 | 0.001 | 0.001 | 0.001 |
| live.core_edit_to_reload | 3 | 23.292 | 23.224 | 23.315 |
| live.verify_after_core_reload | 3 | 0.001 | 0.001 | 0.001 |
