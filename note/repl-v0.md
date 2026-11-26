# REPL v0

Run `x/eden --repl` in the dev shell (or with `WISP` set). The bootstrap
evaluator accepts natural-number `+`, `*`, `-`, lexical `(def name value)`
and name lookup, plus the namespace commands below. It is a small adapter,
not the full Foil compiler.

```
> (+ 1 2)
3
> (def x 42)
42
> (* x 2)
84
> (invalid-expression)
error: invalid expression
> x
42
```

## Namespace commands

| Command | Result |
| --- | --- |
| `:help` | Command help and examples |
| `:pwd` | Canonical current namespace path |
| `:cd PATH` | Navigate to an existing physical node |
| `:ls [PATH]` | One page of children, with node state and child counts |
| `:inspect [PATH]` | Record metadata, declared type, available operations and a page of slot previews |
| `:pp [PATH] [SLOT]` | Multiline preview of one slot; defaults to `/sys/content` |
| `:ppp [PATH]` | Every slot, in canonical key order, followed by the slot count |
| `:more` | Next page of the last `:ls` or `:inspect` |

An omitted path means the current node. The initial current node is the local
authority. `/` is the composed root containing the system and local authorities;
relative paths, `.` and `..` work from `:pwd`. Navigation cannot escape `/`.
Quoted arguments use the existing reader's string syntax. Slot arguments use
the namespace path codec as exact record keys, without cwd resolution.

For example, `:inspect io/repl/foot` shows the REPL descriptor, and
`:ppp io/repl/foot` prints all of its stored slots. Inspection does not invoke
the foot's services, stored functions, derived views or application operations.
Missing nodes, deleted records and transparent parents remain distinct.

Listings contain at most 40 entries. `:more` retains the authority epoch and
opaque continuation key; a publication that changes that epoch requires a
fresh listing. `:cd` clears pagination. Other failed commands leave context
intact. Lexical bindings and navigation survive compatible core reload and
reset on foot restart.

`:ppp` captures an immutable record pin in one read, then pages over that pin
in the evaluator actor. It prints every slot even when the record changes
during output. Each value retains the same bounded preview as `:pp` (up to
4096 bytes, plus an explicit truncation marker), so “all slots” does not mean
unbounded expansion of each value. Output streams through the foot's bounded
queues; no entire-record output string is constructed. Previously printed
output remains visible if a later error occurs.

The generic REPL law is language-neutral. Foil `repl_console` wraps the evaluator,
and the typed `namespace_console` helpers separate physical snapshot selection
from record paging and printing. Namespace reads use the existing snapshot
protocol; they do not create persistent events or advance revisions.

`src/foil/stdlib/runtime/repl/model.foil` contains the language-neutral PLAN law. Its parameters
are `eval`, `show`, `input`, `output` and the initial context. Evaluation is
forced inside `Try`; success replaces the context, failure prints the error
and retains the previous context. The printer accepts `either[any value]`, distinguishing values from
evaluation errors. Already-performed external effects are not rolled back.

Foil `repl_io` implements single-shot resumable calls using the runtime's
existing actor continuations: transfer a reply capability, then suspend at
`Recv`. The handler replies once and closes that capability. There is no new
VM opcode or REPL-specific kernel mechanism. `Input` returns `maybe[str]` (`none` on EOF); the public service codec uses
`0` on EOF or `[text]` for a complete line; EOF after a partial line returns that line first.
Replies between actors stay typed: input uses `maybe[str]`, subscriptions use
`maybe[repl_protocol/chunk]`, and acknowledgements use `nat` with value 0.
Only public service replies encode chunks and status as rows, with 0 for
subscription EOF. A pending subscription read retains its reply format until
delivery, including when cancelled or completed at EOF.
`Output` returns when its text has entered the bounded subscription queues,
not when a terminal has displayed it. It splits long text into chunks of at
most 4096 bytes, retaining UTF-8 character boundaries.

The foot runs three independent kinds of actor: the service broker, the
evaluator, and (in bootstrap mode) stdin/stdout drivers. The drivers invoke
native `Input` and `Output` directly. Python only launches the runtime and
passes through its stdio. Waiting on input, slow evaluation and output
backpressure therefore leave the namespace Helm available.

The trusted launcher installs four namespace records once at `/io/repl` and its children.
The `/foot` record describes the REPL entrypoint as data. These are persistent
descriptors; live values are obtained through a generic transient
`foot_service/request` sent through a bound endpoint. Helm
selects the closest registered ancestor and transfers the caller's
reply capability without waiting or advancing the namespace revision.
`repl_foot/request server target body` wraps that protocol.

| Binding | Request body | Result |
| --- | --- | --- |
| `/foot` | `["start" bootstrap]` | Start once; `bootstrap` is 0 or 1 |
| `/foot` | `["restart" bootstrap]` | Start fresh after EOF and drained queues |
| `/foot` | `["status"]` | `[started done latest subscriber-count waiting-input blocked-output]` |
| `/input` | `["offer" [text]]` or `["offer" 0]` | Acknowledged when consumed; 0 means EOF |
| `/output` | `["latest"]` | Most recently accepted `[sequence text]`, initially `[0 ""]` |
| `/output` | `["subscribe"]` | New subscription ID; receives future chunks |
| `/output` | `["next" id]` | Next `[sequence text]`, or 0 after EOF and draining |
| `/output` | `["unsubscribe" id]` | Release the subscription and its queue |

Subscriptions are ordered, bounded and explicit: at most eight subscribers,
each with 1–256 chunks of capacity (bootstrap uses 16). One full subscriber
backpressures the producer. A consumer must unsubscribe when finished; an
abandoned subscription can stall output. `latest` is not a transcript, and
there is no retention guarantee without a subscription. The input broker
holds at most one offered line; a second pending offer is rejected.

Start with `bootstrap=0` for namespace-driven input/output. With `bootstrap=1`,
the start call completes after EOF and stdout has drained; the stdout driver
then unsubscribes. Restart discards lexical context and resets sequence
numbers; existing non-bootstrap subscribers remain registered. Restart is
only accepted for a stopped, drained REPL, not as job control.

`repl_foot/install_with` accepts the evaluator, printer and a typed context
initializer receiving the evaluator actor's handler capability.
An evaluator can retain that capability and call `repl_io/namespace`
with a data-only namespace request to use the foot's bound endpoint.
Callers match the returned snapshot or commit acknowledgement.
Read projections run in the requesting actor after capturing a snapshot.
Those mutations obey ordinary publication and persistence semantics.
Core reload keeps independently registered feet and their context while
retaining the immutable namespace endpoints under the existing compatibility
and atomicity checks.

There is no terminal emulation, editing, history, completion, multiline
parser, presentation protocol, job control, persistent session, or multiple
REPL sessions in v0.

Validation:

```
python3 x/repl-foot-test.py
python3 x/repl-foot-test.py --cli
```

The first command checks context isolation, malformed requests, chunk bounds,
ordered subscriptions, revision stability, external effects, restart, and
namespace progress during evaluation and blocking host IO. It also checks
navigation, stale paging cursors, bounded previews and an 85-slot `:ppp`
whose record is replaced while printing. The second also launches
`x/eden --repl`, exercises the commands and checks that live core reload
preserves both `x` and the current path. It requires permission to bind
loopback listeners.
Native `tests/repl` checks the Foil parser, evaluator and UTF-8 chunk boundaries.
The `repl-foot` command is registered in the test inventory.

All application code lives in `stdlib/runtime/repl`: `model` defines the law,
effects and wire codec; `language` implements the small bootstrap evaluator;
`console` parses colon input into typed commands, validates argument counts,
and executes commands against session state; `foot` owns lifecycle
and bounded subscriptions. `x/eden` calls the Foil bootstrap entrypoint.
The test-only Foil `test_fixtures/repl_foot` module supplies evaluators for
external-effect and backpressure checks. Host fixtures call the production
Foil service client directly.
