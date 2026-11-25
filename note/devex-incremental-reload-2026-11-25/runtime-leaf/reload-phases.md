# Reload phase timings

Wall time in seconds. Inclusive parents contain their children; do not add them.
Exclusive time subtracts direct child intervals. Dispatch measures sends, not foot completion.
Runtime traces use their own clock, normalized to the first exchange; client traces are separate.

## live.core_unchanged_reload

Client median 5.865247 s; n=3.

| Phase path | n | Inclusive median | Inclusive range | Exclusive median |
|---|---:|---:|---:|---:|
| reload.exchange | 3 | 5.770457 | 5.740664–7.503588 | 0.079750 |
| reload.exchange / candidate.build | 3 | 5.660166 | 5.631576–7.395518 | 0.074587 |
| reload.exchange / candidate.build / candidate.prepare | 3 | 5.232011 | 5.203894–6.966974 | 0.081968 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild | 3 | 4.550238 | 4.523672–6.282547 | 0.000233 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.prepare_plan | 3 | 4.384706 | 4.355181–6.122044 | 4.384706 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check | 3 | 0.162868 | 0.157771–0.166011 | 0.000139 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.collect | 3 | 0.000061 | 0.000059–0.000475 | 0.000061 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.prepare | 3 | 0.162673 | 0.157549–0.165391 | 0.162673 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / compile.modules | 3 | 0.000004 | 0.000004–0.000005 | 0.000004 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.check | 3 | 0.000001 | 0.000001–0.000001 | 0.000001 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.ice | 3 | 0.002445 | 0.002245–0.002486 | 0.002445 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.publish | 3 | 0.000002 | 0.000002–0.000002 | 0.000002 |
| reload.exchange / candidate.build / candidate.prepare / candidate.refresh | 3 | 0.001094 | 0.001064–0.001099 | 0.001094 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts | 3 | 0.596200 | 0.593968–0.605135 | 0.136899 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.prepare_plan | 3 | 0.105744 | 0.105497–0.113685 | 0.105744 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check | 3 | 0.342748 | 0.337491–0.347175 | 0.000201 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.collect | 3 | 0.000646 | 0.000631–0.000652 | 0.000646 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.prepare | 3 | 0.059425 | 0.053452–0.059847 | 0.059425 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / compile.modules | 3 | 0.283190 | 0.282504–0.286431 | 0.283190 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.check | 3 | 0.000002 | 0.000001–0.000002 | 0.000002 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish | 3 | 0.007990 | 0.007936–0.008577 | 0.000064 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish / publication.descriptors | 3 | 0.001011 | 0.001007–0.001031 | 0.001011 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish / publication.store | 3 | 0.006895 | 0.006868–0.007500 | 0.006895 |
| reload.exchange / candidate.build / candidate.prepare / candidate.reconcile | 3 | 0.000264 | 0.000259–0.000289 | 0.000264 |
| reload.exchange / candidate.build / candidate.prepare / candidate.routes | 3 | 0.002243 | 0.002217–0.003129 | 0.002243 |
| reload.exchange / candidate.build / compatibility.interfaces | 3 | 0.011913 | 0.011848–0.019004 | 0.011913 |
| reload.exchange / candidate.build / namespace.validate | 3 | 0.008128 | 0.007765–0.008149 | 0.008128 |
| reload.exchange / candidate.build / bindings.force | 3 | 0.332927 | 0.326804–0.334558 | 0.332927 |
| reload.exchange / commit.persist | 3 | 0.029303 | 0.028407–0.029675 | 0.029303 |
| reload.exchange / commit.dispatch | 3 | 0.000041 | 0.000035–0.000057 | 0.000041 |

## live.core_edit_to_reload

Client median 6.624647 s; n=3.

| Phase path | n | Inclusive median | Inclusive range | Exclusive median |
|---|---:|---:|---:|---:|
| reload.exchange | 3 | 6.528220 | 6.525234–6.551806 | 0.080626 |
| reload.exchange / candidate.build | 3 | 6.382960 | 6.378541–6.406120 | 0.067622 |
| reload.exchange / candidate.build / candidate.prepare | 3 | 5.956513 | 5.956406–5.976888 | 0.083080 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild | 3 | 5.269923 | 5.261540–5.280387 | 0.000264 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.prepare_plan | 3 | 4.359091 | 4.358217–4.370491 | 4.359091 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check | 3 | 0.543488 | 0.540727–0.544149 | 0.000223 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.collect | 3 | 0.000142 | 0.000137–0.000146 | 0.000142 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.prepare | 3 | 0.157775 | 0.157070–0.159565 | 0.157775 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / compile.modules | 3 | 0.384217 | 0.382319–0.386074 | 0.384217 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.compile_and_check / types.check | 3 | 0.000002 | 0.000001–0.000002 | 0.000002 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.ice | 3 | 0.351595 | 0.347951–0.359984 | 0.351595 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.publish | 3 | 0.010073 | 0.008926–0.016359 | 0.000088 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.publish / publication.descriptors | 3 | 0.000809 | 0.000798–0.000853 | 0.000809 |
| reload.exchange / candidate.build / candidate.prepare / core.rebuild / core.publish / publication.store | 3 | 0.009180 | 0.007985–0.015461 | 0.009180 |
| reload.exchange / candidate.build / candidate.prepare / candidate.refresh | 3 | 0.001004 | 0.000992–0.001017 | 0.001004 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts | 3 | 0.608468 | 0.599823–0.609906 | 0.145131 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.prepare_plan | 3 | 0.112872 | 0.112433–0.113007 | 0.112872 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check | 3 | 0.341869 | 0.339766–0.343557 | 0.000196 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.collect | 3 | 0.000659 | 0.000657–0.000665 | 0.000659 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.prepare | 3 | 0.060394 | 0.059435–0.060462 | 0.060394 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / compile.modules | 3 | 0.280529 | 0.279497–0.282307 | 0.280529 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.compile_and_check / types.check | 3 | 0.000001 | 0.000001–0.000002 | 0.000001 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish | 3 | 0.008096 | 0.008081–0.008211 | 0.000064 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish / publication.descriptors | 3 | 0.001013 | 0.001010–0.001023 | 0.001013 |
| reload.exchange / candidate.build / candidate.prepare / candidate.mounts / mount.publish / publication.store | 3 | 0.007011 | 0.006994–0.007137 | 0.007011 |
| reload.exchange / candidate.build / candidate.prepare / candidate.reconcile | 3 | 0.000261 | 0.000258–0.000265 | 0.000261 |
| reload.exchange / candidate.build / candidate.prepare / candidate.routes | 3 | 0.002240 | 0.002237–0.002242 | 0.002240 |
| reload.exchange / candidate.build / compatibility.interfaces | 3 | 0.011924 | 0.011909–0.011927 | 0.011924 |
| reload.exchange / candidate.build / namespace.validate | 3 | 0.007855 | 0.007745–0.007912 | 0.007855 |
| reload.exchange / candidate.build / bindings.force | 3 | 0.339184 | 0.334674–0.341013 | 0.339184 |
| reload.exchange / commit.persist | 3 | 0.066034 | 0.063966–0.066436 | 0.066034 |
| reload.exchange / commit.dispatch | 3 | 0.000044 | 0.000033–0.000044 | 0.000044 |
