# Reload phase timings

Wall time in seconds. Inclusive parents contain their children; do not add them.
Exclusive time subtracts direct child intervals. Dispatch measures sends, not foot completion.
Runtime traces use their own clock, normalized to the first exchange; client traces are separate.

## live.core_unchanged_reload

Client median 35.050226 s; n=3.

| Phase path | n | Inclusive median | Inclusive range | Exclusive median |
|---|---:|---:|---:|---:|
| reload.exchange | 3 | 34.942843 | 33.927092–35.756437 | 0.092616 |
| reload.exchange / candidate.build | 3 | 34.599724 | 33.564635–35.457164 | 0.084511 |
| reload.exchange / candidate.build / candidate.prepare | 3 | 34.115623 | 33.080488–34.974652 | 0.093586 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild | 3 | 33.327018 | 32.277954–34.164591 | 0.000234 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.prepare_plan | 3 | 6.499978 | 6.423905–8.552894 | 6.499978 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check | 3 | 19.164030 | 18.673006–19.291141 | 0.000343 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.collect | 3 | 0.066542 | 0.064287–0.067689 | 0.066542 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.prepare | 3 | 0.566387 | 0.554414–0.574283 | 0.566387 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / compile.modules | 3 | 18.275033 | 17.723503–18.392233 | 18.275033 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.check | 3 | 0.277621 | 0.250084–0.315047 | 0.277621 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.ice | 3 | 1.052655 | 0.876643–1.078194 | 1.052655 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.publish | 3 | 6.052061 | 5.570796–6.533544 | 0.000183 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.publish / publication.descriptors | 3 | 0.616050 | 0.570121–0.647920 | 0.616050 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.publish / publication.store | 3 | 5.435828 | 5.000526–5.885440 | 5.435828 |
| reload.exchange / candidate.build / candidate.prepare / candidate.refresh | 3 | 0.002758 | 0.002512–0.002926 | 0.002758 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts | 3 | 0.704986 | 0.689245–0.707448 | 0.167653 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.prepare_plan | 3 | 0.128821 | 0.128353–0.130215 | 0.128821 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check | 3 | 0.387760 | 0.383246–0.399634 | 0.000255 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.collect | 3 | 0.000735 | 0.000733–0.000761 | 0.000735 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.prepare | 3 | 0.059466 | 0.059444–0.066388 | 0.059466 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / compile.modules | 3 | 0.327286 | 0.315893–0.339171 | 0.327286 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.check | 3 | 0.000003 | 0.000003–0.000004 | 0.000003 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish | 3 | 0.009346 | 0.008997–0.010309 | 0.000120 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish / publication.descriptors | 3 | 0.001208 | 0.001179–0.001406 | 0.001208 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish / publication.store | 3 | 0.008006 | 0.007718–0.008783 | 0.008006 |
| reload.exchange / candidate.build / candidate.prepare / candidate.reconcile | 3 | 0.000302 | 0.000293–0.000304 | 0.000302 |
| reload.exchange / candidate.build / candidate.prepare / candidate.routes | 3 | 0.002555 | 0.002469–0.003873 | 0.002555 |
| reload.exchange / candidate.build / compatibility.interfaces | 3 | 0.013031 | 0.012984–0.013177 | 0.013031 |
| reload.exchange / candidate.build / namespace.validate | 3 | 0.008559 | 0.008409–0.008771 | 0.008559 |
| reload.exchange / candidate.build / bindings.force | 3 | 0.377455 | 0.376458–0.378259 | 0.377455 |
| reload.exchange / commit.persist | 3 | 0.246219 | 0.208576–0.269796 | 0.246219 |
| reload.exchange / commit.dispatch | 3 | 0.000047 | 0.000045–0.000057 | 0.000047 |

## live.core_edit_to_reload

Client median 32.193776 s; n=3.

| Phase path | n | Inclusive median | Inclusive range | Exclusive median |
|---|---:|---:|---:|---:|
| reload.exchange | 3 | 32.096329 | 31.984789–32.273562 | 0.087305 |
| reload.exchange / candidate.build | 3 | 31.727463 | 31.570292–31.859660 | 0.086312 |
| reload.exchange / candidate.build / candidate.prepare | 3 | 31.282155 | 31.046788–31.368684 | 0.088640 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild | 3 | 30.556276 | 30.216607–30.570096 | 0.000234 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.prepare_plan | 3 | 6.267564 | 5.812923–6.423979 | 6.267564 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check | 3 | 17.410376 | 17.225497–17.648281 | 0.000326 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.collect | 3 | 0.055760 | 0.053320–0.065043 | 0.055760 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.prepare | 3 | 0.547498 | 0.541762–0.555666 | 0.547498 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / compile.modules | 3 | 16.551434 | 16.388614–16.810215 | 16.551434 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.check | 3 | 0.237907 | 0.235753–0.240195 | 0.237907 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.ice | 3 | 0.873009 | 0.831202–0.899090 | 0.873009 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.publish | 3 | 6.060707 | 5.610773–6.278871 | 0.000180 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.publish / publication.descriptors | 3 | 0.544803 | 0.526692–0.551022 | 0.544803 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.publish / publication.store | 3 | 5.533835 | 5.059588–5.733885 | 5.533835 |
| reload.exchange / candidate.build / candidate.prepare / candidate.refresh | 3 | 0.002762 | 0.002613–0.003233 | 0.002762 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts | 3 | 0.704092 | 0.635443–0.731665 | 0.169854 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.prepare_plan | 3 | 0.139072 | 0.118647–0.146805 | 0.139072 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check | 3 | 0.380307 | 0.356484–0.391719 | 0.000235 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.collect | 3 | 0.000749 | 0.000678–0.000756 | 0.000749 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.prepare | 3 | 0.059477 | 0.055279–0.062981 | 0.059477 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / compile.modules | 3 | 0.319836 | 0.300290–0.327749 | 0.319836 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.check | 3 | 0.000003 | 0.000002–0.000004 | 0.000003 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish | 3 | 0.009817 | 0.008376–0.014859 | 0.000112 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish / publication.descriptors | 3 | 0.001100 | 0.001028–0.001281 | 0.001100 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish / publication.store | 3 | 0.008409 | 0.007248–0.013647 | 0.008409 |
| reload.exchange / candidate.build / candidate.prepare / candidate.reconcile | 3 | 0.000295 | 0.000269–0.000299 | 0.000295 |
| reload.exchange / candidate.build / candidate.prepare / candidate.routes | 3 | 0.002335 | 0.002328–0.002884 | 0.002335 |
| reload.exchange / candidate.build / compatibility.interfaces | 3 | 0.012680 | 0.012057–0.015877 | 0.012680 |
| reload.exchange / candidate.build / namespace.validate | 3 | 0.008078 | 0.007964–0.010177 | 0.008078 |
| reload.exchange / candidate.build / bindings.force | 3 | 0.383906 | 0.347781–0.408131 | 0.383906 |
| reload.exchange / commit.persist | 3 | 0.326543 | 0.280171–0.334467 | 0.326543 |
| reload.exchange / commit.dispatch | 3 | 0.000054 | 0.000039–0.000054 | 0.000054 |
