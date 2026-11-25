# Reload phase timings

Wall time in seconds. Inclusive parents contain their children; do not add them.
Exclusive time subtracts direct child intervals. Dispatch measures sends, not foot completion.
Runtime traces use their own clock, normalized to the first exchange; client traces are separate.

## live.core_unchanged_reload

Client median 5.897412 s; n=3.

| Phase path | n | Inclusive median | Inclusive range | Exclusive median |
|---|---:|---:|---:|---:|
| reload.exchange | 3 | 5.800986 | 5.789609–7.122263 | 0.079856 |
| reload.exchange / candidate.build | 3 | 5.690857 | 5.680025–7.010401 | 0.074770 |
| reload.exchange / candidate.build / candidate.prepare | 3 | 5.260231 | 5.250337–6.582083 | 0.082302 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild | 3 | 4.576798 | 4.567173–5.905576 | 0.000231 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.prepare_plan | 3 | 4.406978 | 4.404700–5.748235 | 4.406978 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check | 3 | 0.159859 | 0.154649–0.167354 | 0.000156 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.collect | 3 | 0.000060 | 0.000059–0.000453 | 0.000060 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.prepare | 3 | 0.159637 | 0.154391–0.166756 | 0.159637 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / compile.modules | 3 | 0.000005 | 0.000003–0.000005 | 0.000005 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.check | 3 | 0.000001 | 0.000001–0.000001 | 0.000001 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.ice | 3 | 0.002381 | 0.002244–0.002442 | 0.002381 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.publish | 3 | 0.000002 | 0.000002–0.000002 | 0.000002 |
| reload.exchange / candidate.build / candidate.prepare / candidate.refresh | 3 | 0.001067 | 0.001055–0.001073 | 0.001067 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts | 3 | 0.597577 | 0.595690–0.597703 | 0.137556 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.prepare_plan | 3 | 0.106186 | 0.106090–0.108988 | 0.106186 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check | 3 | 0.345365 | 0.337329–0.345472 | 0.000186 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.collect | 3 | 0.000653 | 0.000643–0.000663 | 0.000653 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.prepare | 3 | 0.060294 | 0.053683–0.060778 | 0.060294 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / compile.modules | 3 | 0.283853 | 0.282829–0.284209 | 0.283853 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.check | 3 | 0.000002 | 0.000002–0.000002 | 0.000002 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish | 3 | 0.008022 | 0.008021–0.008566 | 0.000073 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish / publication.descriptors | 3 | 0.001026 | 0.001021–0.001026 | 0.001026 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish / publication.store | 3 | 0.006933 | 0.006925–0.007467 | 0.006933 |
| reload.exchange / candidate.build / candidate.prepare / candidate.reconcile | 3 | 0.000269 | 0.000264–0.000288 | 0.000269 |
| reload.exchange / candidate.build / candidate.prepare / candidate.routes | 3 | 0.002235 | 0.002234–0.003015 | 0.002235 |
| reload.exchange / candidate.build / compatibility.interfaces | 3 | 0.011933 | 0.011910–0.018627 | 0.011933 |
| reload.exchange / candidate.build / namespace.validate | 3 | 0.008029 | 0.007840–0.008148 | 0.008029 |
| reload.exchange / candidate.build / bindings.force | 3 | 0.334368 | 0.326892–0.335728 | 0.334368 |
| reload.exchange / commit.persist | 3 | 0.030005 | 0.029697–0.035114 | 0.030005 |
| reload.exchange / commit.dispatch | 3 | 0.000038 | 0.000031–0.000040 | 0.000038 |

## live.core_edit_to_reload

Client median 23.292025 s; n=3.

| Phase path | n | Inclusive median | Inclusive range | Exclusive median |
|---|---:|---:|---:|---:|
| reload.exchange | 3 | 23.192545 | 23.128445–23.217567 | 0.082398 |
| reload.exchange / candidate.build | 3 | 22.916104 | 22.884365–22.936972 | 0.076748 |
| reload.exchange / candidate.build / candidate.prepare | 3 | 22.475492 | 22.457705–22.490773 | 0.083462 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild | 3 | 21.771014 | 21.752213–21.784389 | 0.000262 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.prepare_plan | 3 | 5.387718 | 5.379657–5.391394 | 5.387718 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check | 3 | 12.926591 | 12.912167–12.927801 | 0.000309 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.collect | 3 | 0.029697 | 0.029609–0.030010 | 0.029697 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.prepare | 3 | 0.365927 | 0.365171–0.367874 | 0.365927 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / compile.modules | 3 | 12.365247 | 12.332189–12.365747 | 12.365247 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.check | 3 | 0.166674 | 0.165755–0.181541 | 0.166674 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.ice | 3 | 0.671855 | 0.667979–0.679073 | 0.671855 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.publish | 3 | 2.799230 | 2.757359–2.806010 | 0.000164 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.publish / publication.descriptors | 3 | 0.355231 | 0.354671–0.356207 | 0.355231 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.publish / publication.store | 3 | 2.443835 | 2.400991–2.451164 | 2.443835 |
| reload.exchange / candidate.build / candidate.prepare / candidate.refresh | 3 | 0.001048 | 0.001033–0.001069 | 0.001048 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts | 3 | 0.618399 | 0.617451–0.618807 | 0.148668 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.prepare_plan | 3 | 0.115019 | 0.108729–0.116956 | 0.115019 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check | 3 | 0.347459 | 0.344841–0.352993 | 0.000213 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.collect | 3 | 0.000659 | 0.000649–0.000672 | 0.000659 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.prepare | 3 | 0.061478 | 0.053674–0.065093 | 0.061478 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / compile.modules | 3 | 0.290300 | 0.281492–0.290641 | 0.290300 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.check | 3 | 0.000002 | 0.000001–0.000002 | 0.000002 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish | 3 | 0.008019 | 0.008009–0.008104 | 0.000067 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish / publication.descriptors | 3 | 0.001017 | 0.001013–0.001021 | 0.001017 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish / publication.store | 3 | 0.006937 | 0.006911–0.007024 | 0.006937 |
| reload.exchange / candidate.build / candidate.prepare / candidate.reconcile | 3 | 0.000262 | 0.000257–0.000264 | 0.000262 |
| reload.exchange / candidate.build / candidate.prepare / candidate.routes | 3 | 0.002286 | 0.002253–0.010768 | 0.002286 |
| reload.exchange / candidate.build / compatibility.interfaces | 3 | 0.012102 | 0.012088–0.012149 | 0.012102 |
| reload.exchange / candidate.build / namespace.validate | 3 | 0.007807 | 0.007773–0.007885 | 0.007807 |
| reload.exchange / candidate.build / bindings.force | 3 | 0.343989 | 0.331409–0.349209 | 0.343989 |
| reload.exchange / commit.persist | 3 | 0.193871 | 0.161639–0.199316 | 0.193871 |
| reload.exchange / commit.dispatch | 3 | 0.000044 | 0.000043–0.000077 | 0.000044 |
