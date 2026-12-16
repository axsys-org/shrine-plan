# Shrine profiler

[Foil measurements and analysis](profiler.foil) · [Eden commands](session.foil) · [Checks](tests.foil)

A capture is a Foil value. Measure a computation, keep a capture in your Eden session, or pass the same value to another Foil program. The standalone mount needs no GUI, preview server or external recorder.

## Profile a Foil expression

From the Shrine checkout, run `x/eden-foil --mount profiler --repl`. Enter each expression on a separate line.

```foil
(profiler/save eden '/cold (profiler/bench[row[nat]] "range" 0 32 (\ i=nat (row/range i (add i 1024)))))
(profiler/show (profiler/load eden '/cold) 240)
(profiler/zoom (profiler/load eden '/cold) 0)
(profiler/save eden '/warm (profiler/bench[row[nat]] "range" 8 32 (\ i=nat (row/range i (add i 1024)))))
(profiler/diff (profiler/load eden '/cold) (profiler/load eden '/warm) 240).ns_saved
```

`bench[a]` takes a label, warmup count, measured count and a function of the iteration index. The index starts at zero and includes the warmups. Each call forces its result inside an Enki zone. Keep the label and workload consistent across runs. A warmup count of zero includes first-use costs in that run. It does not restart the VM.

To keep a computation's result, call `profiler/measure[nat] "answer" (\ x=unit 42)` inside an expression. Its `.value` is the original result and `.sample` holds only the measurement. Errors close the zone and propagate to the caller. If the result includes a large cache, return just the projection you want to force. Timing a previously forced value can measure little more than the wrapper.

## Read the profile

- `show` prints one symbol per sample in capture order. Symbols run from `.` to `%` relative to this capture's maximum. `!` marks work over the selected budget. Pass zero Hz to omit the budget. Percentiles use nearest rank. The last number is the sample count.
- `zoom` prints the selected sample. Sequence zero selects the slowest sample. Filtering preserves the original sequence numbers. Use `profiler/inspect` for the typed value.
- `profiler/summary`, `profiler/timeline`, `profiler/hotspots` and `profiler/report` return data without printing. Summary times are nanoseconds. Hotspots are accumulated across the selected samples. Each producer contributes its cost once, even when multiple outputs share it.
- `profiler/diff` compares two nonempty captures from the same entry and counter source. `ns_saved` and `ns_added` describe the direction of the p95 change. `same_pin` is true only for matching known roots. Check that event mixes match before interpreting a difference.

`save` writes under the local identity's `/io/profiler/<name>` through a Shrine hand. Use one path segment. An exact retry returns 200, a conflicting name returns 409, an empty recording or invalid name returns 400, and more than 240 samples returns 413. Use a fresh name for another run. Read on the next prompt line. The standard Eden prompt discards its temporary namespace on exit.

## Check a performance budget

Use a timing rule for a standalone Foil recording. The limit is inclusive and applies to each measured call. This example checks a previously saved range benchmark.

```foil
(profiler/audit eden '/warm '/latency (profiler/timing 1000000))
(profiler/result eden '/warm '/latency).passed
(profiler/result eden '/warm '/latency).failures
```

The hand reads the recording, computes the verdict and publishes an immutable fact under the local identity's `/io/profiler/warm/checks/latency`. A 200 means the receipt was recorded. Check `.passed` to decide whether the workload met its budget. Exact retries succeed. Changing the rule under the same name returns 409. An unknown recording returns 404. The facts have the same lifetime as the recording.

For a mounted computation, the arguments of `profiler/limits` are elapsed nanoseconds, allocated PLAN bytes and geometry bytes written. The first two measure the named producer across all its evaluations in one event. The third covers the entire event's position uploads. Temporary index writes are reported separately. Use an empty target path to check the entire call.

```foil
(profiler/audit eden '/stroke '/drag (profiler/budget '/gov/sculpt/preview (profiler/limits 100000 32768 0)).set_event("preview").set_keep(["/gov/sculpt/geometry" "/gov/sculpt/positions"]))
(profiler/result eden '/stroke '/drag).checked
(profiler/result eden '/stroke '/drag).failures
```

Filter by exact event name or omit `set_event` to check every sample. A named, observed retained producer costs zero. Every slot in `keep` must have been observed as retained. A recomputation with an equal output still counts as work. Missing targets, absent events, empty recordings, missing counters and pending uploads cannot silently pass. For a pending upload take a new recording after the draw.

Use `profiler/check log rule` directly in pure Foil. Its verdict includes entry and pin identity, the rule and one failure per breached limit with the original sequence, event, slot and known changed inputs. Empty slot names denote event costs. The [Goo viewer](../profiler-view/README.md) accepts the same rules and recordings.

## Profile a mounted computation

Follow [the pairing instructions](../petafab-live/README.md#profile-a-native-window). The `petafab-live` mount includes this profiler. The adapter uses the existing window directory and profile read. It skips the control tree and keeps the entry and pin identity without the session grant. Use the printed handle instead of the entry name if several instances are running.

```foil
(surface/list 0)
(profiler/save eden '/stroke (surface/trace "sculpt/program"))
(profiler/show (profiler/load eden '/stroke) 240)
(profiler/zoom (profiler/load eden '/stroke) 0)
(profiler/show (profiler/focus "preview" (profiler/load eden '/stroke)) 240)
```

For Goobase, use `(surface/trace "goo_stage/program")`. A recording covers the latest 32 Foil transitions available at the time of the read. There is no background polling. An arrow points from a computation to the changed inputs in its previous subscriptions. A recomputation can produce unchanged outputs. `retained` counts untouched slots, including sources. See `surface/history` for changes to the subscriptions themselves.

## Measurement boundaries

Direct Foil timings use `Now` around the forced call, including exception handling. The host wall clock can move or include scheduling delays. Report values below a microsecond round to zero in the overview. Use the nanosecond detail view for small samples. Standalone calls have no allocation or evaluator counters.

The live adapter uses the existing opt-in meter. Its monotonic intervals cover the host's Enki call. It reports evaluator entries and allocated PLAN bytes. Time outside zones includes work forced outside the observed intervals. Geometry and index counts cover the writes reported by the producer. A pending position update has yet to be written. These timings exclude the later inspection snapshot, GPU completion, composition and scanout. A budget check does not measure presented FPS.

## Replay two Foil implementations

`profiler/replay[s e a]` takes a label, a pinned pure transition, an initial state
and 1–32 events. The transition accepts state `s` and event `e`, returning
`maybe[profiler/step[s a]]`. A step contains the next state and an observable
result. A rejected event rejects the whole replay. The trial keeps its
post-event states in `.frames` only as long as the caller needs them.
`.log` carries the timing and kernel identity without the input or state.

`profiler/versus[s e a]` takes two such pins followed by the same initial state
and events. It compares every output with Foil equality. Choose an observable
projection that represents the behavior you care about. The `.changed` row
contains one-based event numbers, including differences that disappear by the
last step. Use `.before` and `.after` with `profiler/diff` or the Goo viewer.
These are ordered diagnostic trials. Interleave repeated trials before making
performance claims. See the [sculpt adapter](../profiler-view/replay.foil).

## Verify

```sh
FOIL_MOUNT=petafab-live extras/mounts/goo/host/export-pin --test profiler_tests live_surface_tests
```
