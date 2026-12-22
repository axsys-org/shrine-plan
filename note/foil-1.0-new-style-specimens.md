# Foil 1.0 rewritten specimens

Start with the [aesthetics review primer](foil-1.0-aesthetics-primer.md), which
introduces the notation and style without assuming knowledge of the design
conversation. This workbook keeps the code and its originals together; the
[specification](../FOIL_1_0_SPEC.md) is the full language contract, and the
[decision register](../FOIL_1_0_DECISIONS.md) indexes settled rules and deferrals.
The [Rex/literal profile](foil-1.0-rex-literal-profile.md) is selected.

The set contains **18 specimens**: 16 rewritten production excerpts, the
production Grove anchor excerpt, and one supplementary syntax probe. Start
with **17** for orientation, then **7, 3, 5, 2, and 10**. The editable files are
in [foil-1.0-specimens](foil-1.0-specimens/); each example below links to its file.
Original production blocks are historical evidence and intentionally retain old
syntax. They are not alternative accepted 1.0 forms.

## Reading the rewrites

Every declaration uses `+`; record bodies use `@`, sum bodies use `&`, and plain
type bodies define aliases. Generic binders are unparenthesized `!` and `!!`.
Tuple types use `{* ...}`; binding patterns use curly forms and faces, such as
`{* x=nat y=_}` or `{./some value=_}`. Parenthesized tuple/constructor patterns
compare constants. Empty rows use `row[T]/empty`; `[]` is rejected.

Prefer tall `|` calls, including on single lines. When grouping is needed, use
plain `(f a b)`. Wide forms stay on one line. Consecutive continuation runes
share a margin inside let initializers; the initializer itself stays indented
under `=`. Non-final lambdas are indented one column beyond the call margin,
so subsequent operands back at the call margin remain outside the lambda.
Independent call-valued collection elements may backstep at most four times;
longer runs use aligned parenthesized calls. Static paths use `'/foo/bar`.
The primer illustrates these layouts in full.

Child references use `,/`, sibling references use `:/`, and constructors use
`./name`. Ordinary call forms and currying have equivalent typing and demand;
methods pass the receiver last. The callee governs argument convention, and
strict callers force lazy-callee results. Explicit demand and argument order
must survive the rewrites. Some examples introduce lazy intermediate bindings;
the per-specimen notes identify that factoring separately from notation changes.

## Context and limits

Most excerpts omit imports and surrounding declarations. Reinsert them under
their listed original parent with their dependencies. Core specimens instead
include their owner: `|>` is its body and `|<` closes it. All members are public
and visible regardless of declaration order, but a core is closed. Specimen 5
is a partial `goo_wire` core whose full membership must be assembled in one body;
specimen 8 introduces `namespace_access`, deliberately changing reviewed paths.
Neither can be treated as an anonymous group or completed by reopening the core.

Core arguments precede the slash, member arguments follow it, and sibling
references preserve specialization. Equal definitions and arguments give equal
member types; different specializations remain distinct at runtime and in
reflection. These rules are selected, not open design questions. Compiler
support still needs implementation. No `strict` directive is added to the
production rewrites; the syntax probe shows optional `specialise` placement.

These examples exercise a language contract, not a standardized library/API
inventory. UI code uses ordinary calls; builder activation is outside 1.0.
Namespace-backed validation on entry from `any` to `pail`, runtime aura
validation, recursive brand omission, and compile-time gas/failure policy remain
explicitly deferred in the decision register. Declaration values evaluate to NF
at compile time. Zero-argument functions are excluded; sums discriminate only
between concrete nominal record cases (pails).

## Validation

The [check report](foil-1.0-specimens/CHECKS.md) records reference-Rex parsing,
static grouping/preservation checks, and style checks. They do not establish
Foil typechecking, execution, or full parity with the pinned Rex revision at
every parser entry point. These are review specimens, not passing executable
Foil 1.0 fixtures. The original source blocks remain exact baseline excerpts.

| Specimen | Original parent |
| --- | --- |
| [1. Agent commands and state updates](#1-agent-commands-and-state-updates) | `shuin_agents` |
| [2. A complete build transaction](#2-a-complete-build-transaction) | `change_workbench` |
| [3. An ordinary UI form](#3-an-ordinary-ui-form) | `codex_ui` |
| [4. JSON fields and conditional extension](#4-json-fields-and-conditional-extension) | `goo_prepared` |
| [5. A recursive record and its codec](#5-a-recursive-record-and-its-codec) | `goo_wire` |
| [6. Nested optional decoding](#6-nested-optional-decoding) | `goo_wire` |
| [7. Unicode tuples, types, and patterns](#7-unicode-tuples-types-and-patterns) | `shuin_commentary` |
| [8. Callback types and recursive closure capture](#8-callback-types-and-recursive-closure-capture) | `top level` |
| [9. Nested maps and text assembly](#9-nested-maps-and-text-assembly) | `goo_production` |
| [10. The generated 30-argument call](#10-the-generated-30-argument-call) | `top level` |
| [11. Numeric errors and ordinary negation](#11-numeric-errors-and-ordinary-negation) | `goo_fp` |
| [12. Continuations inside match arms](#12-continuations-inside-match-arms) | `graph/op` |
| [13. Recursive namespace traversal](#13-recursive-namespace-traversal) | `idx` |
| [14. Parenthesized receiver chains](#14-parenthesized-receiver-chains) | `goo` |
| [15. Repeated validation predicates](#15-repeated-validation-predicates) | `goo_paths` |
| [16. HTML string assembly](#16-html-string-assembly) | `goo_pages` |
| [17. Small syntax probes](#17-small-syntax-probes) | `standalone illustrative declarations` |
| [18. Production child and sibling anchors](#18-production-child-and-sibling-anchors) | `grove` |

## 1 Agent commands and state updates

Long `.put` chains become successive lazy bindings, with guards, explicit `Seq`, and state transitions kept in order. Nested calls use tall layout; expression negation uses `not`.

The repeated names are intentional shadowing: each initializer refers to the preceding binding. Runtime path expressions remain runtime paths; `,/` and `:/` would be declaration references, not replacements here.

New-style file: [01-agent-command.foil](foil-1.0-specimens/01-agent-command.foil).

```foil
+ command
  \ state=namespace
  ^ namespace
  = self state.self
  = home | shuin_agents/home self
  = schema | shuin_agents/schema self
  = ui | shuin_agents/record home state
  = command ui.txt_at((row/snoc[iota] 'command schema))
  ? not(command.len) state
  ? eq(command "new")
    = form | myth/sing schema.snoc('command) | pails/t ""
    = form form.put(schema.snoc('mode) (pails/t "new"))
    = form form.put(schema.snoc('agent_id) (pails/t ""))
    = form form.put(schema.snoc('draft) (pails/t ""))
    = form form.put(schema.snoc('status) (pails/t ""))
    = form form.put(schema.snoc('model) (pails/t "google/gemini-4-neon"))
    = form
      | form.put schema.snoc('instructions)
      | pails/t
        "Work on the inbox. Read the supplied namespace first. Use tools when needed. Report your result clearly."
    = form form.put(schema.snoc('read_dependencies) (goo_paths/hunts row[hunt]/empty))
    = form form.put(schema.snoc('write_dependencies) (goo_paths/hunts row[hunt]/empty))
    = form form.put(schema.snoc('dependency_status) (pails/t ""))
    | shuin_agents/change home form state
  = name ui.txt_at((row/snoc[iota] 'agent_id schema))
  ;
    | shuin_wallet/require
      (and name.len (le name.len 48))
      "Agent ID must contain 1–48 characters."
  ;
    | shuin_wallet/require
      (eq (str/split_byte 47 name).len 1)
      "Agent ID cannot contain a slash."
  > {./some target=_}
    (path_parse (str/cat_all [(path_show home) "/" name]))
    | Seq[namespace] (error (pails/t "Invalid agent ID")) state
  ;
    | shuin_wallet/require
      (eq target.len home.len.inc)
      "Use a single path segment as the agent ID."
  = prior | shuin_agents/record target state
  ? eq(command "open")
    ;
      | shuin_wallet/require
        prior.size
        "This agent does not exist yet. Send a task to create it."
    = selected | myth/sing (row/snoc[iota] 'command schema) | pails/t ""
    = selected
      | selected.put | row/snoc[iota] 'model schema
      | pails/t prior.txt_at('/model)
    = selected
      | selected.put | row/snoc[iota] 'instructions schema
      | pails/t prior.txt_at('/instructions)
    = selected
      | selected.put | row/snoc[iota] 'status schema
      | pails/t prior.txt_at('/status)
    = selected
      | selected.put | row/snoc[iota] 'answer schema
      | pails/t prior.txt_at('/answer)
    = selected
      | selected.put | row/snoc[iota] 'reasoning schema
      | pails/t prior.txt_at('/scratchpad_reasoning)
    = pending
      | (shuin_agents/pending ui schema).keep
      \ item=myth
      | eq item.txt_at('/id) name
    = settings (? pending.len pending.at(0) prior)
    = selected
      | selected.put schema.snoc('read_dependencies)
      | shuin_agents/read_grants settings
    = selected
      | selected.put schema.snoc('write_dependencies)
      | shuin_agents/write_grants settings
    = selected
      | selected.put schema.snoc('dependency_status)
      | pails/t (? pending.len "Applies after this turn" "")
    = selected selected.put(schema.snoc('mode) (pails/t "detail"))
    = selected selected.put(schema.snoc('draft) (pails/t ""))
    | shuin_agents/change home selected state
  ;
    | shuin_wallet/require
      (or (not (eq command "create")) not(prior.size))
      "An agent with this name already exists. Choose it in the sidebar."
  ;
    | shuin_wallet/require
      (or prior.size (lt (shuin_agents/children home state).len 128))
      "The agent list is limited to 128 agents."
  = message ui.txt_at((row/snoc[iota] 'draft schema))
  = model ui.txt_at((row/snoc[iota] 'model schema))
  = instructions ui.txt_at((row/snoc[iota] 'instructions schema))
  = reads
    ? prior.size | shuin_agents/read_grants prior
    | shuin_agents/grants schema.snoc('read_dependencies) ui
  = writes
    ? prior.size | shuin_agents/write_grants prior
    | shuin_agents/grants schema.snoc('write_dependencies) ui
  = within_limits
    | and | le message.len 32768
    | and | le instructions.len 16384
    | and model.len | le model.len 128
  = validated
    | shuin_wallet/require within_limits
      "Task, instructions or model exceeds its limit."
  = validated
    | Seq[nat] validated
    | shuin_wallet/require
      (or (row/has[str] command ["create" "resume"]) message.len)
      "Enter a task, or choose Resume / retry."
  = card
    | Seq[myth] validated
    | shuin_agents/named name
      "A namespace agent. Inbox, workspace and turns are its children."
  = card card.meld(prior)
  = card
    | card.put '/model
    | pails/t ui.txt_at((row/snoc[iota] 'model schema))
  = card
    | card.put '/instructions
    | pails/t ui.txt_at((row/snoc[iota] 'instructions schema))
  = card card.put('/read_dependencies reads)
  = card card.put('/write_dependencies writes)
  = card card.put('/status (pails/t "ready"))
  = card card.put('/budget (pails/n 16))
  = next=namespace
    ? (not (eq prior.txt_at('/status) "running")) state
    = previous
      | row/snoc[iota] ($u prior.nat_at('/sequence 0))
      | row/snoc[iota] 'turns target
    = interrupted | myth/sing '/status | pails/t "interrupted"
    = interrupted
      | interrupted.put '/error
      | pails/t
        "Explicitly resumed after an interrupted request; no tools were committed."
    | shuin_agents/change previous interrupted state
  = next | shuin_agents/change target card next
  = next
    | shuin_agents/change (row/snoc[iota] 'workspace target)
      (shuin_agents/named "Workspace" "The agent may write records and invoke Grove actions here.")
      next
  = next
    | shuin_agents/change (row/snoc[iota] 'inbox target)
      (shuin_agents/named "Inbox" "Items remain here until the response and tool results commit successfully.")
      next
  = next
    | shuin_agents/change (row/snoc[iota] 'turns target)
      (shuin_agents/named "Turns" "Namespace snapshots, provider messages and tool receipts.")
      next
  = number prior.nat_at('/inbox_sequence 0).inc
  = next=namespace
    ? not(message.len) next
    = item
      | row/snoc[iota] ($u number)
      | row/snoc[iota] 'inbox target
    = task | shuin_agents/named "Task" "An inbox message."
    = task task.put(system_vocabulary/content (pails/t message))
    = next | shuin_agents/change item task next
    | shuin_agents/change target
      (myth/sing '/inbox_sequence (pails/n number))
      next
  = ui | myth/sing (row/snoc[iota] 'command schema) | pails/t ""
  = ui ui.put((row/snoc[iota] 'draft schema) (pails/t ""))
  = ui ui.put((row/snoc[iota] 'status schema) (pails/t "Queued"))
  | shuin_agents/change home ui.put(schema.snoc('mode) (pails/t "detail")) next
```

<details>
<summary>Original production code</summary>

Source: [extras/mounts/shuin-chat/agents.foil](../extras/mounts/shuin-chat/agents.foil), starting at line 177.

```foil
  + command
    \ state=namespace
    ^ namespace
    = self state.self home (shuin_agents/home self) schema (shuin_agents/schema self) ui (shuin_agents/record home state)
      command ui.txt_at((row/snoc[iota] 'command schema))
    ? !(command.len) state
    ? (eq command "new")
      = form (myth/sing schema.snoc('command) (pails/t "")).put(schema.snoc('mode) (pails/t "new")).put(schema.snoc('agent_id) (pails/t "")).put(schema.snoc('draft) (pails/t "")).put(schema.snoc('status) (pails/t "")).put(schema.snoc('model) (pails/t "google/gemini-4-neon")).put(schema.snoc('instructions) (pails/t "Work on the inbox. Read the supplied namespace first. Use tools when needed. Report your result clearly.")).put(schema.snoc('read_dependencies) (goo_paths/hunts [])).put(schema.snoc('write_dependencies) (goo_paths/hunts [])).put(schema.snoc('dependency_status) (pails/t ""))
      | shuin_agents/change home form state
    = name ui.txt_at((row/snoc[iota] 'agent_id schema))
    ; (shuin_wallet/require (and name.len (le name.len 48)) "Agent ID must contain 1–48 characters.")
    ; (shuin_wallet/require (eq (str/split_byte 47 name).len 1) "Agent ID cannot contain a slash.")
    ?> (./some target) (path_parse (str/cat_all [(path_show home) "/" name])) (Seq[namespace] (error (pails/t "Invalid agent ID")) state)
    ; (shuin_wallet/require (eq target.len home.len.inc) "Use a single path segment as the agent ID.")
    = prior (shuin_agents/record target state)
    ? (eq command "open")
      ; (shuin_wallet/require prior.size "This agent does not exist yet. Send a task to create it.")
      = selected (myth/sing (row/snoc[iota] 'command schema) (pails/t "")).put((row/snoc[iota] 'model schema) (pails/t prior.txt_at(['model]))).put((row/snoc[iota] 'instructions schema) (pails/t prior.txt_at(['instructions]))).put((row/snoc[iota] 'status schema) (pails/t prior.txt_at(['status]))).put((row/snoc[iota] 'answer schema) (pails/t prior.txt_at(['answer]))).put((row/snoc[iota] 'reasoning schema) (pails/t prior.txt_at(['scratchpad_reasoning])))
      = pending ((shuin_agents/pending ui schema).keep((\ item=myth (eq item.txt_at(['id]) name))))
        settings (? pending.len pending.at(0) prior)
        selected selected.put(schema.snoc('read_dependencies) (shuin_agents/read_grants settings)).put(schema.snoc('write_dependencies) (shuin_agents/write_grants settings)).put(schema.snoc('dependency_status) (pails/t (? pending.len "Applies after this turn" "")))
      | shuin_agents/change home selected.put(schema.snoc('mode) (pails/t "detail")).put(schema.snoc('draft) (pails/t "")) state
    ; (shuin_wallet/require (!(eq command "create") || !(prior.size)) "An agent with this name already exists. Choose it in the sidebar.")
    ; (shuin_wallet/require (prior.size || (lt (shuin_agents/children home state).len 128)) "The agent list is limited to 128 agents.")
    = message ui.txt_at((row/snoc[iota] 'draft schema))
      model ui.txt_at((row/snoc[iota] 'model schema))
      instructions ui.txt_at((row/snoc[iota] 'instructions schema))
      reads (? prior.size (shuin_agents/read_grants prior) (shuin_agents/grants schema.snoc('read_dependencies) ui))
      writes (? prior.size (shuin_agents/write_grants prior) (shuin_agents/grants schema.snoc('write_dependencies) ui))
      validated (shuin_wallet/require (and (le message.len 32768) (and (le instructions.len 16384) (and model.len (le model.len 128)))) "Task, instructions or model exceeds its limit.")
      validated (Seq[nat] validated (shuin_wallet/require ((row/has[str] command ["create" "resume"]) || message.len) "Enter a task, or choose Resume / retry."))
      card (Seq[myth] validated (shuin_agents/named name "A namespace agent. Inbox, workspace and turns are its children.")).meld(prior)
      card card.put(['model] (pails/t ui.txt_at((row/snoc[iota] 'model schema)))).put(['instructions] (pails/t ui.txt_at((row/snoc[iota] 'instructions schema)))).put(['read_dependencies] reads).put(['write_dependencies] writes).put(['status] (pails/t "ready")).put(['budget] (pails/n 16))
      next=namespace
        ? !(eq prior.txt_at(['status]) "running") state
        = previous (row/snoc[iota] ($u prior.nat_at(['sequence] 0)) (row/snoc[iota] 'turns target))
        | shuin_agents/change previous ((myth/sing ['status] (pails/t "interrupted")).put(['error] (pails/t "Explicitly resumed after an interrupted request; no tools were committed."))) state
      next (shuin_agents/change target card next)
      next (shuin_agents/change (row/snoc[iota] 'workspace target) (shuin_agents/named "Workspace" "The agent may write records and invoke Grove actions here.") next)
      next (shuin_agents/change (row/snoc[iota] 'inbox target) (shuin_agents/named "Inbox" "Items remain here until the response and tool results commit successfully.") next)
      next (shuin_agents/change (row/snoc[iota] 'turns target) (shuin_agents/named "Turns" "Namespace snapshots, provider messages and tool receipts.") next)
      number (prior.nat_at(['inbox_sequence] 0)).inc
      next=namespace
        ? !(message.len) next
        = item (row/snoc[iota] ($u number) (row/snoc[iota] 'inbox target))
          next (shuin_agents/change item ((shuin_agents/named "Task" "An inbox message.").put(system_vocabulary/content (pails/t message))) next)
        | shuin_agents/change target (myth/sing ['inbox_sequence] (pails/n number)) next
      ui (myth/sing (row/snoc[iota] 'command schema) (pails/t "")).put((row/snoc[iota] 'draft schema) (pails/t "")).put((row/snoc[iota] 'status schema) (pails/t "Queued"))
    | shuin_agents/change home ui.put(schema.snoc('mode) (pails/t "detail")) next
```

</details>

## 2 A complete build transaction

Nested predicates and loops get tall bodies. Tuple rows become `row[{* path myth}]`, and destructuring uses faced curly patterns such as `{* path=_ card=_}`. Three named lazy bindings expose the source/publish/remove portions of the review text.

This includes local factoring, not just formatting. The validation, compilation, removal, and candidate-update sequence is intended to remain unchanged. “Activation” here is application publication, not builder activation.

New-style file: [02-build-transaction.foil](foil-1.0-specimens/02-build-transaction.foil).

```foil
+ build
  \ ports=change_workbench/ports home=path
    registration=change_workbench/registration state=namespace
  ^ either[str namespace]
  ? (not (eq registration.activation "namespace"))
    | ./err "This target requires an unsupported activation strategy."
  ? (not (and registration.units.len registration.outputs.len))
    | ./err "Target has no source units or output boundaries."
  = outputs_permitted
    | row/all[path]
     \ path=path | and (ge path.len 2) state.permitted(path)
    registration.outputs
  ? not(outputs_permitted)
    | ./err "Publication output boundaries require namespace authority."
  ? (not (row/all[path] (\ path=path state.permitted(path)) registration.authority))
    | ./err "Required target authority is unavailable."
  = conflict
    | (change_workbench/registrations state).any
    \ {* other_home=_ other=_}
    ? equal(home other_home) ./false
    = same_source
      | registration.units.any
      \ unit=_
      | other.units.any
      \ owned=_
      | equal unit.source owned.source
    = overlapping
      | registration.outputs.any
      \ root=_
      | other.outputs.any
      \ owned=_
      | or (pith_prefix root owned) | pith_prefix owned root
    | or same_source overlapping
  ? conflict
    | ./err "A source or output boundary is already owned by another target."
  < adapter=_ | change_workbench/adapter_at registration state
  = sources=row[change_workbench/source]
    | registration.units.map
    \ unit=_
    | change_workbench/source
      unit.source
      (change_workbench/draft_revision unit.source state)
      (change_workbench/record unit.source state).txt_at(system_vocabulary/content)
  = before | change_workbench/journal_at home state
  = compile ports.build
  = result
    % remaining=row[change_workbench/unit] registration.units
      branch=namespace state names=row[path] row[path]/empty
    ^ either[str change_workbench/compiled]
    ? not(remaining.len) | ./ok | change_workbench/compiled branch names
    = unit remaining.at(0)
    = compiled_unit
      | compile
        unit.root
        (change_workbench/record unit.source state).txt_at(system_vocabulary/content)
        unit.prelude branch
    ? compiled_unit
      > {./err diagnostic=_}
        | ./err
        | str/cat_all ["Line " (nat/show diagnostic.span.line) ": " diagnostic.message]
      > {./ok compiled=_}
        = outside=row[path]
          | compiled.names.keep
          \ path=_
          | not
          | registration.outputs.any
          \ root=_
          | pith_prefix root path
        ? outside.len
          | ./err
          | str/cat_all
          *
            "Build produced records outside the registered output boundaries: "
            | str/join ", " outside.map(path_show)
        ? compiled.names.any((\ path=_ names.has(path)))
          | ./err "Source units produce overlapping definitions."
        | _ remaining.drop(1) compiled.state names.weld(compiled.names)
  < compiled=_ result
  < compiled=_ | change_workbench/bind_exports registration compiled
  = removed=row[path]
    | before.active.keep
    \ path=_
    | not compiled.names.has(path)
  = owns_removed_path
    \ path=path
    | registration.outputs.any
    \ root=_
    | pith_prefix root path
  = owned | row/all[path] owns_removed_path removed
  ? not(owned)
    | ./err "Output ownership changed; an explicit migration is required."
  = changes=axal[note]
    | row/fold[path axal[note]] (axal/new[note] ./none)
     \ out=_ path=_ | out.put path ./cull
    removed
  = removal=either[str namespace]
    ? not(removed.len) | ./ok compiled.state
    ? (namespace/step changes soul/empty compiled.state)
      > {./err _} | ./err "Candidate removal failed."
      > {./ok result=_} | ./ok result.state
  = validate adapter.validate
  < branch=_ removal
  < valid=_ | validate registration branch
  = activation adapter.activation
  < plan=_ | activation registration compiled.names.weld(removed)
  ? (not (and (eq plan.kind "namespace") not(plan.requirements.len)))
    | ./err "Activation requires unsupported migration or service handover; active records were retained."
  ? (not (equal plan.outputs compiled.names.weld(removed)))
    | ./err "Activation plan does not cover the exact candidate outputs."
  = records=row[{* path myth}]
    | compiled.names.map
    \ path=_
    * path | change_workbench/record path branch
  = expected
    | compiled.names.weld(removed).map
    \ path=_
    | change_workbench/stamp_at ./x path state
  = dependencies=row[change_workbench/stamp]
    *
        | change_workbench/stamp_at ./z [state.self 'gov] state
       | change_workbench/stamp_at ./z [state.self 'lib] state
      | change_workbench/stamp_at ./x registration.adapter state
  = review_sources
    | sources.map
    \ held=change_workbench/source
    | str/cat_all
    *
      "Source: "
        | path_show | change_workbench/source/path held
       | str/from_atom 10
      | change_workbench/source/text held
  = review_records
    | records.map
    \ {* path=_ card=_}
    | str/cat_all ["Publish " (path_show path)]
  = review_removed
    | removed.map
    \ path=_
    | str/cat_all ["Remove " (path_show path)]
  = review
    | str/join (str/from_atom 10)
      review_sources.weld(review_records).weld(review_removed)
  = candidate
    | change_workbench/candidate
      registration sources records removed expected dependencies
      state.system branch review plan
  = number before.sequence.inc
  = location=path | row/snoc[iota] ($u number) home.snoc('candidates)
  = held | myth/sing (change_workbench/key 'candidate) candidate
  = held
    | held.put system_vocabulary/lede
    | pails/t | str/cat_all ["Candidate " (nat/show number)]
  = held held.put(system_vocabulary/content (pails/t review))
  = next | change_workbench/put location held state
  = next
    | change_workbench/put registration.control
      (myth/sing (change_workbench/key 'candidate) (pails/p location))
      next
  = next | change_workbench/previews home location records next
  = journal
    | change_workbench/journal
      number location row[iota]/empty before.active before.revision before.published
  = next
    | change_workbench/put home
      (myth/sing (change_workbench/key 'journal) journal)
      next
  | ./ok | change_workbench/status registration "Built · run tests" review next
```

<details>
<summary>Original production code</summary>

Source: [src/foil/stdlib/runtime/grove/workbench.foil](../src/foil/stdlib/runtime/grove/workbench.foil), starting at line 191.

```foil
  + build
    \ ports=change_workbench/ports home=path registration=change_workbench/registration state=namespace
    ^ either[str namespace]
    ? !(eq registration.activation "namespace") (./err "This target requires an unsupported activation strategy.")
    ? !(and registration.units.len registration.outputs.len) (./err "Target has no source units or output boundaries.")
    ? !(row/all[path] (\ path=path (and (ge path.len 2) (state.permitted(path)))) registration.outputs) (./err "Publication output boundaries require namespace authority.")
    ? !(row/all[path] (\ path=path (state.permitted(path))) registration.authority) (./err "Required target authority is unavailable.")
    = conflict
        | (change_workbench/registrations state).any
        \ [other_home other]
        ? (equal home other_home) .false
        = same_source (registration.units.any((\ unit (other.units.any((\ owned (equal unit.source owned.source)))))))
          overlapping (registration.outputs.any((\ root (other.outputs.any((\ owned ((pith_prefix root owned) || (pith_prefix owned root))))))))
        | (same_source || overlapping)
    ? conflict (./err "A source or output boundary is already owned by another target.")
    < adapter (change_workbench/adapter_at registration state)
    = sources=row[change_workbench/source] (registration.units.map((\ unit (change_workbench/source unit.source (change_workbench/draft_revision unit.source state) (change_workbench/record unit.source state).txt_at(system_vocabulary/content)))))
      before (change_workbench/journal_at home state)
      compile ports.build
      result
        % remaining=row[change_workbench/unit] registration.units branch=namespace state names=row[path] []
        ^ either[str change_workbench/compiled]
        ? !(remaining.len) (./ok (change_workbench/compiled branch names))
        = unit remaining.at(0)
        ? (compile unit.root (change_workbench/record unit.source state).txt_at(system_vocabulary/content) unit.prelude branch)
         > (./err diagnostic) (./err (str/cat_all ["Line " (nat/show diagnostic.span.line) ": " diagnostic.message]))
         > (./ok compiled)
          = outside=row[path] (compiled.names.keep((\ path !(registration.outputs.any((\ root (pith_prefix root path)))))))
          ? outside.len (./err (str/cat_all ["Build produced records outside the registered output boundaries: " (str/join ", " outside.map(path_show))]))
          ? (compiled.names.any((\ path (names.has(path))))) (./err "Source units produce overlapping definitions.")
          | _ remaining.drop(1) compiled.state names.weld(compiled.names)
    < compiled result
    < compiled (change_workbench/bind_exports registration compiled)
    = removed=row[path] (before.active.keep((\ path !(compiled.names.has(path)))))
      owned (row/all[path] (\ path=path (registration.outputs.any((\ root (pith_prefix root path))))) removed)
    ? !(owned) (./err "Output ownership changed; an explicit migration is required.")
    = changes=axal[note]
        | row/fold[path axal[note]] (axal/new[note] .none) (\ out path out.put(path .cull)) removed
      removal=either[str namespace]
        ? !(removed.len) (./ok compiled.state)
        ? (namespace/step changes soul/empty compiled.state)
         > (./err _) (./err "Candidate removal failed.")
         > (./ok result) (./ok result.state)
      validate adapter.validate
    < branch removal
    < valid (validate registration branch)
    = activation adapter.activation
    < plan (activation registration compiled.names.weld(removed))
    ? !(and (eq plan.kind "namespace") !(plan.requirements.len)) (./err "Activation requires unsupported migration or service handover; active records were retained.")
    ? !(equal plan.outputs compiled.names.weld(removed)) (./err "Activation plan does not cover the exact candidate outputs.")
    = records=row[[path myth]] (compiled.names.map((\ path [path (change_workbench/record path branch)])))
      expected (compiled.names.weld(removed).map((\ path (change_workbench/stamp_at .x path state))))
      dependencies=row[change_workbench/stamp]
        [(change_workbench/stamp_at .z [state.self 'gov] state)
         (change_workbench/stamp_at .z [state.self 'lib] state)
         (change_workbench/stamp_at .x registration.adapter state)]
      review (str/join (str/from_atom 10) (sources.map((\ held=change_workbench/source (str/cat_all ["Source: " (path_show (change_workbench/source/path held)) (str/from_atom 10) (change_workbench/source/text held)]))).weld(records.map((\ [path card] (str/cat_all ["Publish " (path_show path)])))).weld(removed.map((\ path (str/cat_all ["Remove " (path_show path)]))))))
      candidate (change_workbench/candidate registration sources records removed expected dependencies state.system branch review plan)
      number before.sequence.inc
      location=path (row/snoc[iota] ($u number) home.snoc('candidates))
      held (myth/sing (change_workbench/key 'candidate) candidate).put(system_vocabulary/lede (pails/t (str/cat_all ["Candidate " (nat/show number)]))).put(system_vocabulary/content (pails/t review))
      next (change_workbench/put location held state)
      next (change_workbench/put registration.control (myth/sing (change_workbench/key 'candidate) (pails/p location)) next)
      next (change_workbench/previews home location records next)
      journal (change_workbench/journal number location [] before.active before.revision before.published)
      next (change_workbench/put home (myth/sing (change_workbench/key 'journal) journal) next)
    | ./ok (change_workbench/status registration "Built · run tests" review next)
```

</details>

## 3 An ordinary UI form

Attributes and children use arrays of single-line elements. The select and textarea are named lazy values built with tall calls; every constructor remains an ordinary function call.

This now includes local factoring to keep every parenthesized form on one line. Child and attribute order are intended to remain unchanged; no builder DSL is introduced.

New-style file: [03-ui-form.foil](foil-1.0-specimens/03-ui-form.foil).

```foil
+ effect
  \ url=str key=iota record=myth
  ^ weft/node
  = reply_kind
    | weft/el "select"
      [(weft/att "name" "reply_kind")]
    *
       | weft/leaf "option" [(weft/att "value" "result")] "Result"
      | weft/leaf "option" [(weft/att "value" "error")] "Error"
  = reply_attributes
    *
        | weft/att "name" "reply"
       | weft/att "required" "required"
      | weft/att "aria-label" "JSON reply"
  = reply_input | weft/leaf "textarea" reply_attributes ""
  = form_attributes
    *
        | weft/att "method" "post"
       | weft/att "action" url
      | weft/att "data-effect" | path_show [key]
  | weft/el "form" form_attributes
  *
    (codex_ui/hidden "action" "reply")
    (codex_ui/hidden "effect" (path_show [key]))
    (weft/leaf "h3" row[weft/att]/empty record.txt_at(codex_slots/method))
    (weft/leaf "pre" row[weft/att]/empty record.txt_at(codex_slots/payload))
    (weft/leaf "p" row[weft/att]/empty "Submit the JSON result required by this request, or a JSON-RPC error.")
    reply_kind
    reply_input
    | weft/leaf "button" row[weft/att]/empty "Submit reply"
```

<details>
<summary>Original production code</summary>

Source: [extras/mounts/codex/codex_ui.foil](../extras/mounts/codex/codex_ui.foil), starting at line 94.

```foil
  + effect
    \ url=str key=iota record=myth
    ^ weft/node
    | weft/el "form" [(weft/att "method" "post") (weft/att "action" url) (weft/att "data-effect" (path_show [key]))] [(codex_ui/hidden "action" "reply") (codex_ui/hidden "effect" (path_show [key])) (weft/leaf "h3" [] record.txt_at(codex_slots/method)) (weft/leaf "pre" [] record.txt_at(codex_slots/payload)) (weft/leaf "p" [] "Submit the JSON result required by this request, or a JSON-RPC error.") (weft/el "select" [(weft/att "name" "reply_kind")] [(weft/leaf "option" [(weft/att "value" "result")] "Result") (weft/leaf "option" [(weft/att "value" "error")] "Error")]) (weft/leaf "textarea" [(weft/att "name" "reply") (weft/att "required" "required") (weft/att "aria-label" "JSON reply")] "") (weft/leaf "button" [] "Submit reply")]
```

</details>

## 4 JSON fields and conditional extension

Thirteen fields are separated visually. Parent and box encoding use named lazy values, and the conditional editing contract has a tall body. No parenthesized expression spans lines.

The collection uses tall `*` and is still typed `row[jkv]`. Field order and conditional additions are retained.

New-style file: [04-node-json.foil](foil-1.0-specimens/04-node-json.foil).

```foil
+ node_json
  \ scale=goo/scalar rtl=bool positioned=goo_prepared/positioned
  ^ json
  = node positioned.node
  = semantic node.semantic
  = parent_json
    | goo_codec/optional_json[goo/node_id]
     \ id=_ | json/str id.text
    positioned.parent
  = box_json
    | goo_prepared/box_json
      positioned.x positioned.y node.plan.width node.plan.height
  = fields=row[jkv]
    *
      (jkv "id" (json/str semantic.node_id.text))
      (jkv "parentId" parent_json)
      (jkv "kind" (json/str (goo_ascii/kind semantic)))
      (jkv "role" (json/str (goo_ascii/role semantic)))
      (jkv "slot" (json/str semantic.attrs.common.slot.text))
      (jkv "paint" (goo_prepared/paint_json scale semantic))
      (jkv "semantics" (goo_prepared/semantics semantic))
      (jkv "config" (json/obj (goo_codec/config_json semantic.attrs.common.config)))
      (jkv "payload" (json/str (goo_ascii/payload semantic)))
      (jkv "textRuns" (goo_text/encode (goo_ascii/runs semantic)))
      (jkv "box" box_json)
      (jkv "textStyle" (goo_prepared/style_json scale semantic))
      (jkv "lines" (goo_prepared/lines_json scale rtl positioned))
  = fields=row[jkv]
    ? semantic
      > {goo/semantic/image _ src=_} fields.snoc((jkv "src" (json/str src)))
    fields
  = fields
    ? (not (goo_edit/rich semantic)) fields
    = contract
      | goo_edit/contract
        (goo_ascii/text_style scale semantic)
      | goo_prepared/edit_foreground scale semantic
    | fields.snoc | jkv "editing" contract
  | json/obj fields
```

<details>
<summary>Original production code</summary>

Source: [extras/mounts/goo-core/prepared.foil](../extras/mounts/goo-core/prepared.foil), starting at line 325.

```foil
  + node_json
    \ scale=goo/scalar rtl=bool positioned=goo_prepared/positioned
    ^ json
    = node positioned.node
      semantic node.semantic
      fields=row[jkv]
        [(jkv "id" (json/str semantic.node_id.text)) (jkv "parentId" (goo_codec/optional_json[goo/node_id] (\ id (json/str id.text)) positioned.parent)) (jkv "kind" (json/str (goo_ascii/kind semantic))) (jkv "role" (json/str (goo_ascii/role semantic))) (jkv "slot" (json/str semantic.attrs.common.slot.text)) (jkv "paint" (goo_prepared/paint_json scale semantic)) (jkv "semantics" (goo_prepared/semantics semantic)) (jkv "config" (json/obj (goo_codec/config_json semantic.attrs.common.config))) (jkv "payload" (json/str (goo_ascii/payload semantic))) (jkv "textRuns" (goo_text/encode (goo_ascii/runs semantic))) (jkv "box" (goo_prepared/box_json positioned.x positioned.y node.plan.width node.plan.height)) (jkv "textStyle" (goo_prepared/style_json scale semantic)) (jkv "lines" (goo_prepared/lines_json scale rtl positioned))]
      fields=row[jkv]
        ? semantic
         > (goo/semantic/image _ src) fields.snoc((jkv "src" (json/str src)))
        fields
    = fields (? (goo_edit/rich semantic) fields.snoc((jkv "editing" (goo_edit/contract (goo_ascii/text_style scale semantic) (goo_prepared/edit_foreground scale semantic)))) fields)
    | json/obj fields
```

</details>

## 5 A recursive record and its codec

The record body uses `@`, with one field per line. `|>` / `|<` enclose the record and encoder. Larger encodings become named lazy values, keeping the final byte array readable and the twenty field mappings explicit.

The enclosing goo_wire declaration now names the core, so goo_wire/pane and goo_wire/pane_bytes are selectors. This is a partial core excerpt: the other referenced goo_wire declarations must be assembled into the same owning core body before compilation. The core is closed; this excerpt cannot be completed by reopening it later. All core members are public selectors. Type selectors and publication follow the selected specification; compiler support remains to be implemented.

New-style file: [05-pane-codec.foil](foil-1.0-specimens/05-pane-codec.foil).

```foil
+ goo_wire
  |>
    + pane
      @ kind=str
        renderer=maybe[str]
        topology=maybe[str]
        axis=maybe[str]
        key=maybe[str]
        source=maybe[str]
        selection=maybe[str]
        label=maybe[str]
        mode=maybe[str]
        browse=maybe[str]
        operation=maybe[str]
        slot=maybe[str]
        initial=maybe[str]
        children=row[goo_wire/pane]
        node=maybe[str]
        profile=maybe[goo_wire/profile]
        context=maybe[goo_wire/context]
        display=maybe[goo_wire/display]
        controls=row[goo_wire/control]
        html=maybe[str]
    + pane_bytes
      \ value=goo_wire/pane
      ^ any
      = children_bytes
        | bat_concat
        | value.children.map
        \ item=_
        | wire_proto/message 14 | goo_wire/pane_bytes item
      = profile_bytes
        | goo_wire/optional[goo_wire/profile]
         \ item=_ | wire_proto/message 16 | goo_wire/profile_bytes item
        value.profile
      = context_bytes
        | goo_wire/optional[goo_wire/context]
         \ item=_ | wire_proto/message 17 | goo_wire/context_bytes item
        value.context
      = display_bytes
        | goo_wire/optional[goo_wire/display]
         \ item=_ | wire_proto/message 18 | goo_wire/display_bytes item
        value.display
      = controls_bytes
        | bat_concat
        | value.controls.map
        \ item=_
        | wire_proto/message 19 | goo_wire/control_bytes item
      | bat_concat
      *
        (wire_proto/text 1 value.kind)
        (goo_wire/optional[str] (\ item=_ (wire_proto/text 2 item)) value.renderer)
        (goo_wire/optional[str] (\ item=_ (wire_proto/text 3 item)) value.topology)
        (goo_wire/optional[str] (\ item=_ (wire_proto/text 4 item)) value.axis)
        (goo_wire/optional[str] (\ item=_ (wire_proto/text 5 item)) value.key)
        (goo_wire/optional[str] (\ item=_ (wire_proto/text 6 item)) value.source)
        (goo_wire/optional[str] (\ item=_ (wire_proto/text 7 item)) value.selection)
        (goo_wire/optional[str] (\ item=_ (wire_proto/text 8 item)) value.label)
        (goo_wire/optional[str] (\ item=_ (wire_proto/text 9 item)) value.mode)
        (goo_wire/optional[str] (\ item=_ (wire_proto/text 10 item)) value.browse)
        (goo_wire/optional[str] (\ item=_ (wire_proto/text 11 item)) value.operation)
        (goo_wire/optional[str] (\ item=_ (wire_proto/text 12 item)) value.slot)
        (goo_wire/optional[str] (\ item=_ (wire_proto/text 13 item)) value.initial)
        children_bytes
         | goo_wire/optional[str] (\ item=_ | wire_proto/text 15 item) value.node
        profile_bytes
        context_bytes
        display_bytes
        controls_bytes
        | goo_wire/optional[str] (\ item=_ | wire_proto/text 20 item) value.html
  |<
```

<details>
<summary>Original production code</summary>

Source: [extras/mounts/goo-core/wire.foil](../extras/mounts/goo-core/wire.foil), starting at line 1104.

```foil
  + pane
    : kind=str renderer=maybe[str] topology=maybe[str] axis=maybe[str] key=maybe[str] source=maybe[str] selection=maybe[str] label=maybe[str] mode=maybe[str] browse=maybe[str] operation=maybe[str] slot=maybe[str] initial=maybe[str] children=row[goo_wire/pane] node=maybe[str] profile=maybe[goo_wire/profile] context=maybe[goo_wire/context] display=maybe[goo_wire/display] controls=row[goo_wire/control] html=maybe[str]
  + pane_bytes
    \ value=goo_wire/pane
    ^ any
    | bat_concat [
        (wire_proto/text 1 value.kind)
        (goo_wire/optional[str] (\ item (wire_proto/text 2 item)) value.renderer)
        (goo_wire/optional[str] (\ item (wire_proto/text 3 item)) value.topology)
        (goo_wire/optional[str] (\ item (wire_proto/text 4 item)) value.axis)
        (goo_wire/optional[str] (\ item (wire_proto/text 5 item)) value.key)
        (goo_wire/optional[str] (\ item (wire_proto/text 6 item)) value.source)
        (goo_wire/optional[str] (\ item (wire_proto/text 7 item)) value.selection)
        (goo_wire/optional[str] (\ item (wire_proto/text 8 item)) value.label)
        (goo_wire/optional[str] (\ item (wire_proto/text 9 item)) value.mode)
        (goo_wire/optional[str] (\ item (wire_proto/text 10 item)) value.browse)
        (goo_wire/optional[str] (\ item (wire_proto/text 11 item)) value.operation)
        (goo_wire/optional[str] (\ item (wire_proto/text 12 item)) value.slot)
        (goo_wire/optional[str] (\ item (wire_proto/text 13 item)) value.initial)
        (bat_concat (value.children.map((\ item (wire_proto/message 14 (goo_wire/pane_bytes item))))))
        (goo_wire/optional[str] (\ item (wire_proto/text 15 item)) value.node)
        (goo_wire/optional[goo_wire/profile] (\ item (wire_proto/message 16 (goo_wire/profile_bytes item))) value.profile)
        (goo_wire/optional[goo_wire/context] (\ item (wire_proto/message 17 (goo_wire/context_bytes item))) value.context)
        (goo_wire/optional[goo_wire/display] (\ item (wire_proto/message 18 (goo_wire/display_bytes item))) value.display)
        (bat_concat (value.controls.map((\ item (wire_proto/message 19 (goo_wire/control_bytes item))))))
        (goo_wire/optional[str] (\ item (wire_proto/text 20 item)) value.html)
      ]
```

</details>

## 6 Nested optional decoding

The local optional computation has a consistent indentation level. Propagation payload bindings use inferred faces such as `version=_`; name reuse is retained so it can be judged beside the longer rewrites.

Each failed decode still needs to fail the whole computation. No new propagation protocol or field-access helper is assumed.

New-style file: [06-host-decoder.foil](foil-1.0-specimens/06-host-decoder.foil).

```foil
+ host_from_json
  \ document=json
  ^ maybe[goo_wire/host]
  < version=_ | goo_wire/natural | goo_wire/field "version" document
  < kind=_ | goo_wire/string | goo_wire/field "kind" document
  < declaration=_ | goo_wire/string | goo_wire/field "declaration" document
  < navigation=_ | goo_wire/navigation_from_json | goo_wire/field "navigation" document
  = operations=maybe[row[goo_wire/operation]]
    < values=_ | goo_wire/array | goo_wire/field "operations" document
    < items=_ values.stream.traverse_maybe(goo_wire/operation_from_json)
    | ./some items.row
  < operations=_ operations
  | ./some | goo_wire/host version kind declaration navigation operations
```

<details>
<summary>Original production code</summary>

Source: [extras/mounts/goo-core/wire.foil](../extras/mounts/goo-core/wire.foil), starting at line 1091.

```foil
  + host_from_json
    \ document=json
    ^ maybe[goo_wire/host]
    < version (goo_wire/natural (goo_wire/field "version" document))
    < kind (goo_wire/string (goo_wire/field "kind" document))
    < declaration (goo_wire/string (goo_wire/field "declaration" document))
    < navigation (goo_wire/navigation_from_json (goo_wire/field "navigation" document))
    = operations=maybe[row[goo_wire/operation]]
        < values (goo_wire/array (goo_wire/field "operations" document))
        < items (values.stream.traverse_maybe(goo_wire/operation_from_json))
        | ./some items.row
    < operations operations
    | ./some (goo_wire/host version kind declaration navigation operations)
```

</details>

## 7 Unicode tuples, types, and patterns

The lookup table uses `(* letter value)` elements, `row[{* str nat}]` as its type, and `{* key=_ value=_}` binding patterns. Specialization becomes `row/fold[{* str nat} nat]`.

The outer collection uses tall `*` and remains typed `row[{* str nat}]`. Text slicing, final-letter values, accumulation, and the loop bound are unchanged; this is not an algorithm correction.

New-style file: [07-unicode-tuples.foil](foil-1.0-specimens/07-unicode-tuples.foil).

```foil
+ gematria
  ' Mispar hechrechi: final forms use ordinary values; marks and non-Hebrew characters contribute zero.
  \ text=str
  ^ nat
  = letters=row[{* str nat}]
    *
      (* "א" 1)   (* "ב" 2)   (* "ג" 3)   (* "ד" 4)   (* "ה" 5)
      (* "ו" 6)   (* "ז" 7)   (* "ח" 8)   (* "ט" 9)   (* "י" 10)
      (* "כ" 20)  (* "ך" 20)  (* "ל" 30)  (* "מ" 40)  (* "ם" 40)
      (* "נ" 50)  (* "ן" 50)  (* "ס" 60)  (* "ע" 70)  (* "פ" 80)
      (* "ף" 80)  (* "צ" 90)  (* "ץ" 90)  (* "ק" 100) (* "ר" 200)
      (* "ש" 300) (* "ת" 400)
  % index=nat 0 total=nat 0
  ^ nat
  ? ge(index.inc text.len) total
  = letter text.slice(index 2)
  = matches
    | letters.keep
    \ {* key=_ value=_}
    | eq key letter
  = value=nat
    ? matches.len
      | row/fold[{* str nat} nat] 0
       \ total=_ {* key=_ value=_} | add total value
      matches
    0
  | _ index.inc | add total value
```

<details>
<summary>Original production code</summary>

Source: [extras/mounts/shuin-chat/commentary.foil](../extras/mounts/shuin-chat/commentary.foil), starting at line 265.

```foil
  + gematria
    ' Mispar hechrechi: final forms use ordinary values; marks and non-Hebrew characters contribute zero.
    \ text=str
    ^ nat
    = letters=row[[str nat]] [["א" 1] ["ב" 2] ["ג" 3] ["ד" 4] ["ה" 5] ["ו" 6] ["ז" 7] ["ח" 8] ["ט" 9] ["י" 10] ["כ" 20] ["ך" 20] ["ל" 30] ["מ" 40] ["ם" 40] ["נ" 50] ["ן" 50] ["ס" 60] ["ע" 70] ["פ" 80] ["ף" 80] ["צ" 90] ["ץ" 90] ["ק" 100] ["ר" 200] ["ש" 300] ["ת" 400]]
    % index=nat 0 total=nat 0
    ^ nat
    ? (ge index.inc text.len) total
    = letter text.slice(index 2)
      matches (letters.keep((\ [key value] (eq key letter))))
      value=nat (? matches.len (row/fold[[str nat] nat] 0 (\ total [key value] (add total value)) matches) 0)
    | _ index.inc (add total value)
```

</details>

## 8 Callback types and recursive closure capture

The `@` record body puts each callback on its own line. The namespace_access core contains the recursive reader type and its signing-context wrapper as child selectors. The final setter is a tall dotted call.

The captured `freeze` remains distinct from the replacement callback. The trial namespace_access core moves both declarations beneath that path; internal references are qualified accordingly. This intentionally changes their public paths. Type selectors follow the selected specification; compiler support remains to be implemented.

New-style file: [08-callback-record.foil](foil-1.0-specimens/08-callback-record.foil).

```foil
+ namespace_access
  |>
    + namespace_reader
      ' All callbacks receive a fully qualified target. An epoch belongs to
      ' that target's authority; there is no namespace-wide epoch.
      @ page={\ care nat path ^ res[axal[saga]]}
        version={\ path ^ res[axal[myth]]}
        case={\ care path ^ maybe[nat]}
        culled={\ path ^ bool}
        references={\ nat path ^ res[row[reference_edge]]}
        freeze={\ nat ^ maybe[namespace_access/namespace_reader]}
        fuel=nat
        cut=nat
        trail=row[path]
        top=nat
        ctx=soul
    + reader_with_soul
      ' Freezing a reader must retain its transient signing context.
      \ ctx=soul reader=namespace_access/namespace_reader
      ^ namespace_access/namespace_reader
      = freeze reader.freeze
      = frozen
        \ epoch=nat
        ^ maybe[namespace_access/namespace_reader]
        > {./some next=_} freeze(epoch) ./none
        | ./some | namespace_access/reader_with_soul ctx next
      | reader.set_ctx(ctx).set_freeze frozen
  |<
```

<details>
<summary>Original production code</summary>

Source: [src/foil/namespace.foil](../src/foil/namespace.foil), starting at line 1901.

```foil
+ namespace_reader
  '  All callbacks receive a fully qualified target. An epoch belongs to
  '  that target's authority; there is no namespace-wide epoch.
  : page={\ care nat path}res[axal[saga]]
    version={\ path}res[axal[myth]] case={\ care path}maybe[nat]
    culled={\ path}bool references={\ nat path}res[row[reference_edge]]
    freeze={\ nat}maybe[namespace_reader]
    fuel=nat cut=nat trail=row[path] top=nat ctx=soul

+ reader_with_soul
  ' Freezing a reader must retain its transient signing context.
  \ ctx=soul reader=namespace_reader
  ^ namespace_reader
  = freeze reader.freeze
  =   frozen
    (
      \ epoch=nat
      ^ maybe[namespace_reader]
      > (./some next) (freeze epoch) .none
      | ./some (reader_with_soul ctx next))
  | reader.set_ctx(ctx).set_freeze(frozen)
```

</details>

## 9 Nested maps and text assembly

A local lazy `diagnostics` binding pulls the inner map out of the outer concatenation. The output fragments appear in order on separate lines.

This is local factoring. Keep both maps, separators, diagnostic order, and JSON fields. The grouping of `str/cat_all` around the mapped diagnostic strings is intentional.

New-style file: [09-snapshot-text.foil](foil-1.0-specimens/09-snapshot-text.foil).

```foil
+ pass_text
  \ value=json
  ^ json
  = parts
    | (goo_display/array (goo_display/get value "snapshots")).map
    \ snapshot=json
    = diagnostics
      | (goo_display/array (goo_display/get snapshot "diagnostics")).map
      \ d=json
      | str/cat_all
      *
         | goo_production/diagnostic_text "  " d
        | str/snoc_byte 10 ""
    | str/cat_all
    *
      "──── "
       | goo_views/txt snapshot "name"
      " ── "
          | goo_views/txt snapshot "summary"
         | str/snoc_byte 10 ""
        | str/cat_all diagnostics
       | goo_views/txt snapshot "output"
      | str/snoc_byte 10 ""
  | json/obj
  *
       | jkv "ok" | json/boo ./true
      | jkv "success" | goo_display/get value "success"
     | jkv "crash" | goo_display/get value "crash"
    | jkv "text" | json/str | str/cat_all parts
```

<details>
<summary>Original production code</summary>

Source: [extras/mounts/goo/production.foil](../extras/mounts/goo/production.foil), starting at line 82.

```foil
  + pass_text
    \ value=json
    ^ json
    = parts (goo_display/array (goo_display/get value "snapshots")).map((\ snapshot=json (str/cat_all ["──── " (goo_views/txt snapshot "name") " ── " (goo_views/txt snapshot "summary") (str/snoc_byte 10 "") (str/cat_all (goo_display/array (goo_display/get snapshot "diagnostics")).map((\ d=json (str/cat_all [(goo_production/diagnostic_text "  " d) (str/snoc_byte 10 "")])))) (goo_views/txt snapshot "output") (str/snoc_byte 10 "")])))
    | json/obj [(jkv "ok" (json/boo .true)) (jkv "success" (goo_display/get value "success")) (jkv "crash" (goo_display/get value "crash")) (jkv "text" (json/str (str/cat_all parts)))]
```

</details>

## 10 The generated 30-argument call

The URL and requests use lazy local bindings with tall calls. The record-to-argument mapping remains inspectable, and the static header path is written as a path literal.

The source identifies itself as generated. This is a review copy, not an edit to generated production output. The 30-argument signature is in the baseline corpus; only the complete `fetch_for` declaration is rewritten here. A future generator change could accept the request record directly, but that is not part of this trial.

New-style file: [10-generated-api.foil](foil-1.0-specimens/10-generated-api.foil).

```foil
+ fetch_for
  ' The driver request myth for one req variant, or empty
  ' row when the pail is not a request.
  \ base=str auth=str held=pail
  ^ row[myth]
  ? held
    > g0=req/get_models
      = url
        | url_get_models
          base
          g0.offset
          g0.limit
          g0.category
          g0.supported_parameters
          g0.output_modalities
          g0.sort
          g0.q
          g0.input_modalities
          g0.context
          g0.min_price
          g0.max_price
          g0.arch
          g0.model_authors
          g0.providers
          g0.distillable
          g0.zdr
          g0.region
          g0.min_output_price
          g0.max_output_price
          g0.min_age_days
          g0.max_age_days
          g0.min_intelligence_index
          g0.max_intelligence_index
          g0.min_coding_index
          g0.max_coding_index
          g0.min_agentic_index
          g0.max_agentic_index
          g0.min_tool_success_rate
          g0.max_tool_success_rate
      = request | fetch/req "GET" url 0 30000
      [request.put('/hdr/authorization (pd (str/cat auth "Bearer ")))]
    > g1=req/send_chat_completion_request
      = request
        | fetch/req
          "POST"
          (url_send_chat_completion_request base)
          (show (chat_request_to g1.chat_request))
          30000
      [request.put('/hdr/authorization (pd (str/cat auth "Bearer ")))]
    row[myth]/empty
```

<details>
<summary>Original production code</summary>

Source: [extras/mounts/openrouter/open_router_api_hand.foil](../extras/mounts/openrouter/open_router_api_hand.foil), starting at line 383.

```foil
+ fetch_for
  '  The driver request myth for one req variant, or empty
  '  row when the pail is not a request.
  \ base=str
    auth=str
    held=pail
  ^ row[myth]
  ? held
    > g0=req/get_models
      [(fetch/req "GET" (url_get_models base g0.offset g0.limit g0.category g0.supported_parameters g0.output_modalities g0.sort g0.q g0.input_modalities g0.context g0.min_price g0.max_price g0.arch g0.model_authors g0.providers g0.distillable g0.zdr g0.region g0.min_output_price g0.max_output_price g0.min_age_days g0.max_age_days g0.min_intelligence_index g0.max_intelligence_index g0.min_coding_index g0.max_coding_index g0.min_agentic_index g0.max_agentic_index g0.min_tool_success_rate g0.max_tool_success_rate) 0 30000).put(['hdr 'authorization] (pd (str/cat auth "Bearer ")))]
    > g1=req/send_chat_completion_request
      [(fetch/req "POST" (url_send_chat_completion_request base) (show (chat_request_to g1.chat_request)) 30000).put(['hdr 'authorization] (pd (str/cat auth "Bearer ")))]
    []
```

</details>

## 11 Numeric errors and ordinary negation

Typed error fallbacks are given their own lines. Existing `not` replaces each expression `!`, including the nested zero test.

No Boolean simplification or new nonreturning type is introduced. The dummy scalar values and explicit sequencing remain because the new rune allocation alone does not remove them.

New-style file: [11-numeric-errors.foil](foil-1.0-specimens/11-numeric-errors.foil).

```foil
+ rounded
  \ negative=bool numerator=nat denominator=nat
  ^ goo/scalar
  ? (goo_number/finite negative numerator denominator)
    > {./some value=_} value
  | Seq[goo/scalar]
    (error (goo_fp/fault "finite binary64 overflow"))
  | goo/scalar 0

+ quotient
  \ x=goo/scalar y=goo/scalar
  ^ goo/scalar
  = a | goo_fp/ratio x
  = b | goo_fp/ratio y
  ? eq(b.numerator 0)
    | Seq[goo/scalar]
      (error (goo_fp/fault "binary64 division by zero"))
    | goo/scalar 0
  | goo_fp/rounded
    (not (eq a.negative b.negative))
    (mul a.numerator b.denominator)
  | mul a.denominator b.numerator

+ lte
  \ x=goo/scalar y=goo/scalar
  ^ bool
  = a | mod x.bits 9223372036854775808
  = b | mod y.bits 9223372036854775808
  = an | ge x.bits 9223372036854775808
  = bn | ge y.bits 9223372036854775808
  ? (not (or (not (eq a 0)) (not (eq b 0)))) ./true
  ? (not (eq an bn)) an
  ? an | ge a b
  | le a b
```

<details>
<summary>Original production code</summary>

Source: [extras/mounts/goo-core/binary64.foil](../extras/mounts/goo-core/binary64.foil), starting at line 16.

```foil
  + rounded
    \ negative=bool numerator=nat denominator=nat
    ^ goo/scalar
    ? (goo_number/finite negative numerator denominator)
     > (./some value) value
    | Seq[goo/scalar] (error (goo_fp/fault "finite binary64 overflow")) (goo/scalar 0)
```

Source: [extras/mounts/goo-core/binary64.foil](../extras/mounts/goo-core/binary64.foil), starting at line 51.

```foil
  + quotient
    \ x=goo/scalar y=goo/scalar
    ^ goo/scalar
    = a (goo_fp/ratio x)
      b (goo_fp/ratio y)
    ? (eq b.numerator 0) (Seq[goo/scalar] (error (goo_fp/fault "binary64 division by zero")) (goo/scalar 0))
    | goo_fp/rounded !(eq a.negative b.negative) (mul a.numerator b.denominator) (mul a.denominator b.numerator)
  + lte
    \ x=goo/scalar y=goo/scalar
    ^ bool
    = a (mod x.bits 9223372036854775808)
      b (mod y.bits 9223372036854775808)
      an (ge x.bits 9223372036854775808)
      bn (ge y.bits 9223372036854775808)
    ? !(!(eq a 0) || !(eq b 0)) .true
    ? !(eq an bn) an
    ? an (ge a b)
    | le a b
```

</details>

## 12 Continuations inside match arms

Trailing lambdas use tall layout; curly constructor patterns face their payloads, inferring the function type of `resume` with `resume=_`. `resume(value)` and `next(tree)` show ordinary adjacent application alongside tall calls.

The result remains a plan with deferred continuations. Currying equivalence does not authorize eagerly invoking callbacks or evaluating all match arms.

New-style file: [12-continuations.foil](foil-1.0-specimens/12-continuations.foil).

```foil
+ bind
  ' Run a plan to its tree, then go on with it: a need is forwarded, a
  ' graft read whole, a failure passed through.
  \ plan=view_plan next={\ axal[myth] ^ view_plan}
  ^ view_plan
  ? plan
    > {./done tree=_} next(tree)
    > {./fail reason=_} | ./fail reason
    > {./need read=_ resume=_}
      | ./need read
      \ value=_
      | graph/op/bind resume(value) next
    > {./graft source=_}
      | ./need | view_read source ./all
      \ value=_
      > {./known tree=_} value | ./fail "reference unavailable"
      | next tree
```

<details>
<summary>Original production code</summary>

Source: [src/foil/stdlib/base.foil](../src/foil/stdlib/base.foil), starting at line 3698.

```foil
    + bind
      ' Run a plan to its tree, then go on with it: a need is forwarded, a
      ' graft read whole, a failure passed through.
      \ plan=view_plan next={\ axal[myth]}view_plan
      ^ view_plan
      ? plan
       > (./done tree) (next tree)
       > (./fail reason) (./fail reason)
       > (./need read resume)
         | ./need read (\ value (graph/op/bind (resume value) next))
       > (./graft source)
         | ./need (view_read source .all)
           \ value
           > (./known tree) value (./fail "reference unavailable")
           | next tree
```

</details>

## 13 Recursive namespace traversal

The recursive call puts its nine operands on separate lines. Optional constructors use curly faced payload patterns. The child-pair lambda uses `{* key=_ sub=_}`; the outer self capture remains explicit.

Keep the saved `me` binding: `_` inside the fold lambda would refer to that lambda rather than the enclosing traversal.

New-style file: [13-index-walk.foil](foil-1.0-specimens/13-index-walk.foil).

```foil
+ walk
  ' Descend the commit's signs beside the index before and after,
  ' collecting the declarations met on the way down. Declarations
  ' whose claim moved are queued for rebuild; every other live one
  ' refiles the changed records its hunt covers, read in step from
  ' both trees rather than from the root.
  \ here=path signs=axal[sign] prior=axal[tome] tree=axal[tome]
    active=row[idx/decl] before=sov after=sov journal=path acc=idx/pass
  ^ idx/pass
  = me (_)
  = names
    ^ row[iota]
    ? tree.kid_get('idx)
      > {./some declared=_} declared.kid_keys
    row[iota]/empty
  = seen
    | names.fold | idx/scope active acc.redos
    | idx/scope_decl here signs before after
  = scope seen.decls
  = queued seen.redos
  = changed
    ? signs.fil
      > {./some grade=_} | gt grade.x 0
    ./false
  = eligible
    ? not(changed) ./false
    ? eq(here.len 0) ./false
    ? (pith_prefix journal here) ./false
    | not | idx/inside here before after
  = work
    | idx/refile_scope eligible acc prior tree before after here scope
  | signs.kid_tap.fold | idx/pass work queued
  \ out=_ {* key=_ sub=_}
  | me
    here.snoc(key)
    sub
    prior.kid_gut(key)
    tree.kid_gut(key)
    scope
    before
    after
    journal
    out
```

<details>
<summary>Original production code</summary>

Source: [src/foil/namespace.foil](../src/foil/namespace.foil), starting at line 1057.

```foil
  + walk
    '  Descend the commit's signs beside the index before and after,
    '  collecting the declarations met on the way down. Declarations
    '  whose claim moved are queued for rebuild; every other live one
    '  refiles the changed records its hunt covers, read in step from
    '  both trees rather than from the root.
    \ here=path signs=axal[sign] prior=axal[tome] tree=axal[tome]
      active=row[idx/decl]
      before=sov after=sov journal=path acc=idx/pass
    ^ idx/pass
    = me (_)
    =   names
      (
        ^ row[iota]
        ? tree.kid_get('idx)
          > (./some declared) declared.kid_keys
        [])
    =   seen
      | names.fold (idx/scope active acc.redos)
        | idx/scope_decl here signs before after
    = scope  seen.decls
      queued seen.redos
    =   changed
      (
        ? signs.fil
          > (./some grade) (gt grade.x 0)
        .false)
    =   eligible
      (
        ? (not changed) .false
        ? (eq here.len 0) .false
        ? (pith_prefix journal here) .false
        | not (idx/inside here before after))
    =   work
      | idx/refile_scope eligible acc prior tree before after here scope
    | signs.kid_tap.fold (idx/pass work queued)
      \ out [key sub]
      | me here.snoc(key) sub prior.kid_gut(key) tree.kid_gut(key) scope
        before
        after
        journal
        out
```

</details>

## 14 Parenthesized receiver chains

Three explicit receiver bindings replace a staircase of nested parentheses. The final operation uses tall dotted application.

The sequence of `cons` operations is retained. Replacing it with a visually ordered list literal could reverse the resulting order.

New-style file: [14-renderer-list.foil](foil-1.0-specimens/14-renderer-list.foil).

```foil
+ html_types
  ' The caller supplies the canonical namespace of the value codecs.
  \ root=path
  ^ list[goo/renderer]
  = renderers | list/one | goo/renderer root.snoc('duration) "duration"
  = renderers renderers.cons((goo/renderer root.snoc('time) "time"))
  = renderers renderers.cons((goo/renderer root.snoc('path) "link"))
  | renderers.cons | goo/renderer root.snoc('text) "text"
```

<details>
<summary>Original production code</summary>

Source: [src/foil/stdlib/runtime/goo/model.foil](../src/foil/stdlib/runtime/goo/model.foil), starting at line 23.

```foil
  + html_types
    ' The caller supplies the canonical namespace of the value codecs.
    \ root=path
    ^ list[goo/renderer]
    ((((list/one (goo/renderer root.snoc('duration) "duration")).cons((goo/renderer root.snoc('time) "time"))).cons((goo/renderer root.snoc('path) "link"))).cons((goo/renderer root.snoc('text) "text")))
```

</details>

## 15 Repeated validation predicates

Nested field-count checks use explicit pipe calls and aligned continuations. All negation uses `not`, with computed predicates explicitly nested beneath that call.

The checks intentionally remain repetitive: introducing a shared JSON validation API would be a separate change. Error order, limits, and duplicate rejection stay visible.

New-style file: [15-path-validation.foil](foil-1.0-specimens/15-path-validation.foil).

```foil
+ decode
  \ source=str
  ^ either[str goo_paths/hunts]
  ? gt(source.len 16384) | ./err "Path selections exceed 16 KiB."
  > {./ok data=_ _} (json_source/parse source)
    | ./err "Invalid path selection JSON."
  > {./obj fields=_} data | ./err "Path input must be an object."
  = valid_input_fields
    | and | eq fields.len 2
    | and
      (eq fields.keep((\ f=jkv eq(f.k "version"))).len 1)
    | eq fields.keep((\ f=jkv eq(f.k "hunts"))).len 1
  ? not(valid_input_fields) | ./err "Unknown or duplicate path input fields."
  ? (not (equal (goo_paths/field "version" data) (json/num ./false 1)))
    | ./err "Unsupported path selection version."
  > {./arr items=_} (goo_paths/field "hunts" data)
    | ./err "Expected a typed hunt collection."
  ? gt(items.len 64) | ./err "Choose at most 64 paths."
  % rest=row[json] items out=row[hunt] row[hunt]/empty
  ^ either[str goo_paths/hunts]
  ? not(rest.len) | ./ok | goo_paths/hunts out
  = item rest.at(0)
  > {./obj fields=_} item | ./err "A hunt must be an object."
  = valid_hunt_fields
    | and | eq fields.len 2
    | and
      (eq fields.keep((\ f=jkv eq(f.k "key"))).len 1)
    | eq fields.keep((\ f=jkv eq(f.k "care"))).len 1
  ? not(valid_hunt_fields) | ./err "Unknown or duplicate hunt fields."
  > {./some path=_}
    (physical_key/decode (goo_paths/text (goo_paths/field "key" item)))
    | ./err "Invalid canonical physical path key."
  > {./some care=_}
    (goo_paths/care (goo_paths/text (goo_paths/field "care" item)))
    | ./err "Care must be File, Folder or Subtree."
  ? out.any((\ other=hunt equal(other.p path)))
    | ./err "Duplicate selected path."
  | _ rest.drop(1) out.snoc((hunt care path))
```

<details>
<summary>Original production code</summary>

Source: [src/foil/stdlib/runtime/goo/values.foil](../src/foil/stdlib/runtime/goo/values.foil), starting at line 122.

```foil
  + decode
    \ source=str
    ^ either[str goo_paths/hunts]
    ? (gt source.len 16384) (./err "Path selections exceed 16 KiB.")
    > (./ok data _) (json_source/parse source) (./err "Invalid path selection JSON.")
    > (./obj fields) data (./err "Path input must be an object.")
    ? !(and (eq fields.len 2) (and (eq (fields.keep((\ f=jkv (eq f.k "version")))).len 1) (eq (fields.keep((\ f=jkv (eq f.k "hunts")))).len 1))) (./err "Unknown or duplicate path input fields.")
    ? !(equal (goo_paths/field "version" data) (json/num .false 1)) (./err "Unsupported path selection version.")
    > (./arr items) (goo_paths/field "hunts" data) (./err "Expected a typed hunt collection.")
    ? (gt items.len 64) (./err "Choose at most 64 paths.")
    % rest=row[json] items out=row[hunt] []
    ^ either[str goo_paths/hunts]
    ? !(rest.len) (./ok (goo_paths/hunts out))
    = item rest.at(0)
    > (./obj fields) item (./err "A hunt must be an object.")
    ? !(and (eq fields.len 2) (and (eq (fields.keep((\ f=jkv (eq f.k "key")))).len 1) (eq (fields.keep((\ f=jkv (eq f.k "care")))).len 1))) (./err "Unknown or duplicate hunt fields.")
    > (./some path) (physical_key/decode (goo_paths/text (goo_paths/field "key" item))) (./err "Invalid canonical physical path key.")
    > (./some care) (goo_paths/care (goo_paths/text (goo_paths/field "care" item))) (./err "Care must be File, Folder or Subtree.")
    ? (out.any((\ other=hunt (equal other.p path)))) (./err "Duplicate selected path.")
    | _ rest.drop(1) out.snoc((hunt care path))
```

</details>

## 16 HTML string assembly

Each of the seventeen outer concatenation operands is placed on its own line. Literal quoting, escaping calls, and even the empty concatenation are preserved.

The outer collection now uses tall `*`; its seventeen operands, including the original awkward quote sequences, retain their order. Call spellings are normalized when comparing operand trees; accepted Rex tokens are not proof that the resulting Foil expression is well typed. Long HTML literals remain long: this sample exposes the limit of formatting without new string syntax.

New-style file: [16-html-fragments.foil](foil-1.0-specimens/16-html-fragments.foil).

```foil
+ row_markup
  \ name=str source=str meta=json
  ^ str
  | str/cat_all
  *
    (str/cat_all ["<tr data-example="""])
    (goo_html/escape name)
    (str/cat_all [""" data-case="""])
    (goo_html/escape (show (goo_pages/sorted_json meta)))
    (str/cat_all ["""><td class=""text-left align-top p-4 border-b border-line bg-panel""><div class=""flex justify-between items-center gap-2 mb-2""><h2 class=""text-sm font-semibold"">"])
    (goo_html/escape (goo_pages/meta_text meta "title" name))
    (str/cat_all ["</h2><a href=""/?example="])
    (goo_html/escape name)
    (str/cat_all [""" class=""text-accent text-xs"">Open in inspector</a></div>"])
    (goo_pages/note meta "oracle")
    (str/cat_all row[str]/empty)
    (goo_pages/note meta "notes")
    (str/cat_all ["<pre class=""gallery-source m-0 p-3 bg-canvas font-mono text-xs rounded border border-line"">"])
    (goo_html/escape source)
    (str/cat_all ["</pre></td><td class=""text-left align-top p-4 border-b border-line bg-panel""><div class=""flex flex-wrap items-center gap-2 mb-2""><label>Width <select class=""case-width border border-line rounded px-2 py-1 bg-panel"" aria-label=""Content width for "])
    (goo_html/escape name)
    (str/cat_all ["""></select></label><span class=""case-settings text-xs text-muted""></span></div><p class=""case-status text-xs text-muted"" role=""status"">Waiting to render…</p><div class=""gallery-preview mt-2""></div></td></tr>"])
```

<details>
<summary>Original production code</summary>

Source: [extras/mounts/goo/pages.foil](../extras/mounts/goo/pages.foil), starting at line 21.

```foil
  + row_markup
    \ name=str source=str meta=json
    ^ str
    | str/cat_all [(str/cat_all ["<tr data-example="""]) (goo_html/escape name) (str/cat_all [""" data-case="""]) (goo_html/escape (show (goo_pages/sorted_json meta))) (str/cat_all ["""><td class=""text-left align-top p-4 border-b border-line bg-panel""><div class=""flex justify-between items-center gap-2 mb-2""><h2 class=""text-sm font-semibold"">"]) (goo_html/escape (goo_pages/meta_text meta "title" name)) (str/cat_all ["</h2><a href=""/?example="]) (goo_html/escape name) (str/cat_all [""" class=""text-accent text-xs"">Open in inspector</a></div>"]) (goo_pages/note meta "oracle") (str/cat_all []) (goo_pages/note meta "notes") (str/cat_all ["<pre class=""gallery-source m-0 p-3 bg-canvas font-mono text-xs rounded border border-line"">"]) (goo_html/escape source) (str/cat_all ["</pre></td><td class=""text-left align-top p-4 border-b border-line bg-panel""><div class=""flex flex-wrap items-center gap-2 mb-2""><label>Width <select class=""case-width border border-line rounded px-2 py-1 bg-panel"" aria-label=""Content width for "]) (goo_html/escape name) (str/cat_all ["""></select></label><span class=""case-settings text-xs text-muted""></span></div><p class=""case-status text-xs text-muted"" role=""status"">Waiting to render…</p><div class=""gallery-preview mt-2""></div></td></tr>"])]
```

</details>

## 17 Small syntax probes

The named parity core follows the existing even/odd mutual-recursion fixture; sibling calls use :/even and :/odd. `duplicate` is a new small probe for directive placement, a single `! a` binder, and a tuple result. Four call declarations expose the chosen currying equivalence. The tagged core uses unparenthesized `!! a tag=nat`; its item types must differ between tagged[nat 1] and tagged[nat 2], even though tag is unused in their fields. Repeated tagged[nat 1] specialization of the same definition must give the same item type, including through import aliases. Runtime checks and reflection must preserve both identity rules via an overlay recorded in the branded application. `tagged[nat 1]/pair[str]` supplies core arguments before the slash and member arguments after; pair uses `! b`, and its `:/make` call preserves the current core specialization. The nested with core inherits outer parameters and introduces `!! b`; tagged[nat 1]/with[str]/make retains both levels through `:/entry`. Nested cores are allowed, but recursive cycles across core boundaries are excluded. The tagged core also includes empty tuple construction/ascription, singleton construction, and faced singleton destructuring; no automatic wrapping or unwrapping is allowed. Its nested_first member demonstrates nested curly types and faced patterns, while matches_tag uses (* tag tag) to compare both elements against the inherited constant tag. The first_payload member nests a faced tuple pattern inside a curly some constructor; matches_some_tag uses a parenthesized some pattern to compare its payload with the constant tag. The matches_constant, type_only, and bind_scalar members demonstrate standalone constants, wildcard, type-only tests, and explicitly typed faced bindings. The infer_scalar member and the nested/singleton destructuring examples use name=_ where the input determines the type.

`~ specialise` requests semantics-preserving optimization; the compiler may decline without error. This probe shows placement, not evidence that specialization happened. `~ specialise` is local; `~~ specialise` extends through nested definitions or the whole file at top level, remaining optional for every member. The request partially evaluates known constant arguments, including constant lambdas, saturated calls, and currying, leaving residual code for dynamic arguments. Function arguments qualify as constant only when both code and captured environment are known constant; runtime captures remain dynamic. Constant discovery and optimizer budgets are implementation choices; compile-time gas/failure policy remains explicitly deferred. No `strict` directive is added to the production rewrites. This supplementary probe is not part of the production corpus.

New-style file: [17-syntax-probes.foil](foil-1.0-specimens/17-syntax-probes.foil).

```foil
+ parity
  |>
    + even
      \ n=nat
      ^ nat
      ? n
        = next dec(n)
        :/odd(next)
      1
    + odd
      \ n=nat
      ^ nat
      ? n :/even(dec(n))
      0
  |<

+ duplicate
  ~ specialise
  ! a
  \ value=a
  ^ {* a a}
  * value value

+ add
  \ left=nat right=nat
  ^ nat
  ? eq(left 0) right
  | _ dec(left) inc(right)

+ calls_tall
  | add 3 4
+ calls_adjacent
  add(3 4)
+ calls_curried
  add(3)(4)
+ calls_parenthesized
  (add 3 4)

+ tagged
  !! a tag=nat
  |>
    + item
      @ value=a
    + make
      \ value=a
      ^ :/item
      | :/item value
    + pair
      ! b
      \ value=a extra=b
      ^ {* :/item b}
      * (:/make value) extra
    + empty_tuple
      ^ {*}
      (*)
    + singleton
      \ value=a
      ^ {* a}
      * value
    + unwrap
      \ tuple={* a}
      ^ a
      > {* value=_} tuple
      value
    + with
      !! b
      |>
        + entry
          @ left=a right=b
        + make
          \ left=a right=b
          ^ :/entry
          | :/entry left right
      |<
    + nested_first
      \ tuple={* a {* a a}}
      ^ a
      > {* first=_ {* second=_ third=_}} tuple
      first
    + matches_tag
      \ tuple={* nat nat}
      ^ bool
      ? tuple
        > (* tag tag) ./true
      ./false
    + first_payload
      \ value=maybe[{* a a}]
      ^ maybe[a]
      ? value
        > {./some {* first=a second=a}} | ./some first
      ./none
    + matches_some_tag
      \ value=maybe[nat]
      ^ bool
      ? value
        > (./some tag) ./true
      ./false
    + matches_constant
      \ value=nat
      ^ bool
      ? value
        > tag ./true
        > _ ./false
    + type_only
      \ value=nat
      ^ nat
      > {nat} value
      value
    + bind_scalar
      \ input=nat
      ^ nat
      > value=nat input
      value
    + infer_scalar
      \ input=nat
      ^ nat
      > value=_ input
      value
  |<
```

## 18 Production child and sibling anchors

Child references use `,/`, sibling references use `:/`, and every declaration retains `+`. Type bodies use `@`.

`&` is selected as the sum-body rune. A lone `@` is selected for zero-field records; distinct declarations retain distinct nominal identities. Relative sum constructors such as `./some` in the other specimens are not child anchors and are left unchanged.

New-style file: [18-relative-anchors.foil](foil-1.0-specimens/18-relative-anchors.foil).

```foil
+ tag_kind
  & ,/type
    ,/slot
    ,/role
    ,/action
    ,/norm
    ,/sewn
    ,/tree
    ,/view
    ,/pane
    ,/stencil
  + type
    @
  + slot
    @
  + role
    @
  + action
    @
  + norm
    @
  + sewn
    @
  + tree
    @
  + view
    @
  + pane
    @
  + stencil
    @
+ read_tag_kind
  \ text=str tree=rex
  ^ either[:/error :/tag_kind]
  = err | :/error/syntax tree.span "Unknown tag_kind."
  (:/tag_kind/read_str text).ok_or(err)
```

<details>
<summary>Original production code</summary>

Source: [src/foil/stdlib/runtime/grove/syntax.foil](../src/foil/stdlib/runtime/grove/syntax.foil), starting at line 46.

```foil
  + tag_kind
    & #/type
      #/slot
      #/role
      #/action
      #/norm
      #/sewn
      #/tree
      #/view
      #/pane
      #/stencil
    + type
      :
    + slot
      :
    + role
      :
    + action
      :
    + norm
      :
    + sewn
      :
    + tree
      :
    + view
      :
    + pane
      :
    + stencil
      :
  + read_tag_kind
    \ text=str tree=rex
    ^ either[;/error ;/tag_kind]
    = err | ;/error/syntax tree.span "Unknown tag_kind."
    (;/tag_kind/read_str text).ok_or(err)
```

</details>

## What to review next

- Do the expanded bindings make the stateful examples readable enough, or is
  the repetition still asking for a library-level record-update API?
- Is multiline array/call layout comfortable for UI and JSON construction
  without a builder DSL?
- Does `row[{* str nat}]` read clearly beside `row/fold[{* str nat} nat]` and
  tuple patterns?
- Does the core declaration make the compilation boundary and child selector
  paths clear, including when declarations move beneath a newly named core?
- The generated call is now inspectable but remains thirty positional
  arguments. Changing that API belongs to its generator, not to currying.

The full typed/effectful comparisons still need the target Foil implementation.
In particular, test equivalent curried calls with marked operands and partial
application; the reference parser alone cannot prove the selected semantics.
