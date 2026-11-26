# Development cycle profile

Inclusive wall times; nested spans overlap and must not be added. Sequential samples, no percentile claims.

| Event | n | Median (s) | Min (s) | Max (s) |
|---|---:|---:|---:|---:|
| setup.freeze_sources | 1 | 0.080 | 0.080 | 0.080 |
| setup.compiler_cold | 1 | 3.662 | 3.662 | 3.662 |
| setup.boot_repl | 1 | 1.409 | 1.409 | 1.409 |
| setup.load_compiler | 1 | 2.220 | 2.220 | 2.220 |
| setup.compiler_cache_hit | 1 | 0.005 | 0.005 | 0.005 |
| live.launch_to_http | 1 | 28.567 | 28.567 | 28.567 |
| live.http_to_editor_ready | 1 | 1.187 | 1.187 | 1.187 |
| live.write_to_ack | 1 | 0.223 | 0.223 | 0.223 |
| live.read_snapshot | 1 | 0.001 | 0.001 | 0.001 |
| live.mount_edit_to_reload | 1 | 1.622 | 1.622 | 1.622 |
| live.core_unchanged_reload | 1 | 7.261 | 7.261 | 7.261 |
| live.core_edit_to_reload | 1 | 22.258 | 22.258 | 22.258 |
| live.verify_after_core_reload | 1 | 0.001 | 0.001 | 0.001 |
