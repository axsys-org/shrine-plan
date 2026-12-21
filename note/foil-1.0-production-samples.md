# Foil 1.0 production syntax corpus

Target constructor binding patterns use curly types and faced payloads, such as
`{./some value=nat}`; `(./some limit)` in a pattern compares a constant payload.
The source excerpts below retain their exact original spelling. See the
[rewritten specimens](foil-1.0-new-style-specimens.md) for the selected notation.

**New:** [rewritten specimens with originals alongside](foil-1.0-new-style-specimens.md).

This is the awkward-code companion to [the focused syntax workbook](foil-1.0-syntax-samples.md).
It contains **16 production specimens**, including explicitly labelled generated
code. Start with **5, 6, 9, 10, and 14** for the broadest contrast: a build
transaction, state updates, ordinary UI calls, a large generated API, and
Unicode tuple processing. The remaining samples isolate other sources of friction.

All fenced Foil below is copied exactly from the working tree at collection,
against implementation baseline `2297414a6f9e07d7624fb83c8677821c0e60b015`.
Original indentation, long lines, awkward expressions, and string contents are
retained. Source links and starting lines identify each excerpt. Unless stated
otherwise, these are contextual declaration excerpts, not standalone modules:
imports, parent namespaces, and dependent declarations must accompany execution.
They have **not been compiled or run** during collection; `wisp` is unavailable.
The generated and string-heavy examples are observations of checked-in source,
not proof that every current file is accepted by the compiler or reference Rex.

Builder activation and its DSL are **outside 1.0**. Ordinary library calls that
construct UI nodes are still valuable core-language examples. Expression `|>`
pipelines are removed from the target language. `|>` opens a mutually
recursive declaration group and `|<` closes it. All declarations use `+`;
`@` defines a type in the body. `! a` binds bare `a`; negation uses `not`.
Directives come first in declaration bodies, and `f(a b)`, `f(a)(b)`, and
`(f a b)` are equivalent by currying. The
[spec](../FOIL_1_0_SPEC.md) and [decision register](../FOIL_1_0_DECISIONS.md)
separate selected syntax from the remaining choices.

These samples deliberately mix syntax friction, formatting, API repetition,
and generator output. For comparison, make separate trial copies for:

1. Layout and equivalent call spellings, preserving the same expression tree.
2. Selected rune changes, marking unresolved sum/alias, tuple, and generic-scope grammar.
3. Library/API refactoring or generator improvements, if useful.

This makes it possible to tell what the language changes actually improve.
The preservation notes below describe review and future test obligations; they
are not claims that new tests have passed.

| Sample | Main friction |
| --- | --- |
| [1. Recursive namespace traversal](#1-recursive-namespace-traversal) | Nine arguments, self capture, tuple patterns, mixed layout |
| [2. Continuations inside match arms](#2-continuations-inside-match-arms) | Higher-order types, resumptions, lambdas as operands |
| [3. A record full of callback types](#3-a-record-full-of-callback-types) | Function types, recursive types, closure capture, setters |
| [4. Validation hidden in nested predicates](#4-validation-hidden-in-nested-predicates) | JSON patterns, repeated lambdas, negation, typed loops |
| [5. An entire build transaction](#5-an-entire-build-transaction) | Nested lambdas, propagation, tuples, shadowing, publication state |
| [6. State updates and explicit demand](#6-state-updates-and-explicit-demand) | Long setter chains, path construction, sequencing, shadowing |
| [7. JSON construction and conditional fields](#7-json-construction-and-conditional-fields) | Deep constructors, option specialization, shadowed rows |
| [8. Nested mapping inside string assembly](#8-nested-mapping-inside-string-assembly) | Two lambda levels, call grouping, text output |
| [9. UI construction with ordinary calls](#9-ui-construction-with-ordinary-calls) | Nested arrays, attributes, child lists, core call layout |
| [10. A generated 30-argument API call](#10-a-generated-30-argument-api-call) | Large positional signatures, record forwarding, generated output |
| [11. Nested optional decoding](#11-nested-optional-decoding) | Propagation, type annotations, local blocks, repeated names |
| [12. A wide recursive record and its wire encoder](#12-a-wide-recursive-record-and-its-wire-encoder) | Twenty fields, option types, specialization, repeated lambdas |
| [13. Numeric code with error fallbacks and negation](#13-numeric-code-with-error-fallbacks-and-negation) | Typed sequencing, fallback values, Boolean expressions |
| [14. Unicode data, tuples, and a typed loop](#14-unicode-data-tuples-and-a-typed-loop) | Tuple arrays, destructuring, specialization, text slicing |
| [15. A staircase of parenthesized receivers](#15-a-staircase-of-parenthesized-receivers) | Dotted calls, construction order, redundant-looking grouping |
| [16. HTML assembled from string fragments](#16-html-assembled-from-string-fragments) | Embedded text, quoting, escaping, repeated concatenation |

## 1 Recursive namespace traversal

The index traversal mixes a captured self reference, type-directed parenthesized blocks, partially applied folds, and a recursive call spread across five lines. The declaration lives inside `idx`; its imports and enclosing declarations are required.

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

**Syntax trial:** Try the selected equivalent call spellings on `names.fold`, `signs.kid_tap.fold`, and the recursive call. Separate a layout-only rewrite from any change to grouping or arguments. Use `*` for tuple values, `{* ...}` for tuple types everywhere, and faced entries for tuple bindings; keep arrays distinct.

**Preserve:** Keep argument order, captured recursion, declaration scope, traversal order, and rebuild eligibility. The accumulated work and queued declarations must remain identical.

## 2 Continuations inside match arms

A small declaration with substantial nesting: a function-typed argument, a sum match, a continuation wrapping another continuation, and a guard inside a trailing lambda. This is `graph/op/bind`, not a standalone top-level `bind`.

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

**Syntax trial:** Compare wide and tall application with a lambda as the last operand, including the lambda whose body begins with `>`. Make the boundary between constructing a continuation and calling it visible. Group decoration must not change what `./need` resolves to.

**Preserve:** Forward reads and failures unchanged, invoke `next` with the same tree, and keep the same resumption and demand boundaries.

## 3 A record full of callback types

The reader record packs several callback signatures onto each line; its freezing callback recursively returns another reader. The adjacent wrapper captures the original callback and installs a new one. These are two complete top-level declaration excerpts, with imports and dependencies omitted.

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

**Syntax trial:** Try `+ namespace_reader` with an `@` type body on a real callback record, then decide how its value-producing companion belongs in a declaration unit. Check function-type readability independently of the declaration rune. Preserve the distinction between the captured `freeze` and the installed callback.

**Preserve:** Every callback retains its signature. Freezing must carry the transient signing context into the returned reader; member setters must resolve identically.

## 4 Validation hidden in nested predicates

The path-input decoder repeats large field-count predicates, nests typed lambdas inside method calls, and interleaves validation with a typed accumulator loop. It is a child declaration of `goo_paths`.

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

**Syntax trial:** Replace expression `!` negation with the existing `not` function and test tall calls containing predicates. Compare formatting with extracting a field-validation helper: the latter is a library/program change, not an automatic consequence of the new runes.

**Preserve:** Retain size limits, duplicate-field rejection, version checks, path/care decoding, duplicate-path rejection, error order, and output order.

## 5 An entire build transaction

This complete `change_workbench/build` body is deliberately left large. Ownership checks nest `any` calls inside lambdas; compilation sits inside a bound loop; propagated results reuse names; a review string nests maps and concatenations; state is threaded through repeated `next` bindings. Here “activation” means application publication, not the excluded builder DSL.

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

**Syntax trial:** Use a full-function trial to expose interactions the short fixtures miss: tuple rows beside homogeneous arrays, `<` propagation under local bindings, multiline lambda arguments, and long qualified names. Compare a layout-only version before splitting helpers or introducing a declaration unit; those are separate changes.

**Preserve:** Preserve ownership checks, early failures, output and dependency lists, removals, candidate construction, and state-transition order. A prettier rewrite must not publish a candidate earlier or skip validation.

## 6 State updates and explicit demand

The agent command handler has long `.put` chains, repeated typed `row/snoc` calls, guard fallbacks with `Seq`, assertion statements, and several successive bindings named `card`, `selected`, and `next`. The literal instruction text is application data; this is an excerpt from `shuin_agents`.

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

**Syntax trial:** Compare dotted-call layout and child-path construction, but distinguish runtime path values from the selected `,/` and `:/` declaration-name anchors. This is also a real test for `~ strict`: blanket strictness may change which validation or error runs, so it cannot be applied as a cosmetic rewrite.

**Preserve:** Keep validation and explicit-demand order, field overwrite order, previous-turn interruption behavior, and the state passed to each update. Preserve string contents and path values.

## 7 JSON construction and conditional fields

The prepared-node encoder puts thirteen JSON field constructors on one line, then conditionally extends the same row twice. The optional parent identifier introduces an explicitly specialized helper and a conversion lambda. Enclosing namespace: `goo_prepared`.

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

**Syntax trial:** Test a tall layout for rows of nested calls, mixed with short dotted expressions. Decide where parentheses are essential under reference Rex. Use tall `*` for the multiline `row[jkv]` value while retaining its homogeneous type.

**Preserve:** Keep field keys, conversions, order, option encoding, image-only `src`, and the conditional editing contract.

## 8 Nested mapping inside string assembly

The snapshot formatter compresses an outer map, an inner diagnostic map, string assembly, and a JSON result into two expression lines. Enclosing namespace: `goo_production`.

Source: [extras/mounts/goo/production.foil](../extras/mounts/goo/production.foil), starting at line 82.

```foil
  + pass_text
    \ value=json
    ^ json
    = parts (goo_display/array (goo_display/get value "snapshots")).map((\ snapshot=json (str/cat_all ["──── " (goo_views/txt snapshot "name") " ── " (goo_views/txt snapshot "summary") (str/snoc_byte 10 "") (str/cat_all (goo_display/array (goo_display/get snapshot "diagnostics")).map((\ d=json (str/cat_all [(goo_production/diagnostic_text "  " d) (str/snoc_byte 10 "")])))) (goo_views/txt snapshot "output") (str/snoc_byte 10 "")])))
    | json/obj [(jkv "ok" (json/boo .true)) (jkv "success" (goo_display/get value "success")) (jkv "crash" (goo_display/get value "crash")) (jkv "text" (json/str (str/cat_all parts)))]
```

**Syntax trial:** Use the call-equivalence rule to lay out the maps and string assembly. In particular, decide where `.map(...)` attaches around `str/cat_all`; do not infer that visually similar groupings have the same receiver.

**Preserve:** Preserve the exact text, separators, snapshot and diagnostic order, and result JSON fields. This is a call-association test as well as a formatting test.

## 9 UI construction with ordinary calls

An entire reply form is one ordinary `weft/el` call with nested attribute and child arrays. No builder activation is involved. Enclosing namespace: `codex_ui`.

Source: [extras/mounts/codex/codex_ui.foil](../extras/mounts/codex/codex_ui.foil), starting at line 94.

```foil
  + effect
    \ url=str key=iota record=myth
    ^ weft/node
    | weft/el "form" [(weft/att "method" "post") (weft/att "action" url) (weft/att "data-effect" (path_show [key]))] [(codex_ui/hidden "action" "reply") (codex_ui/hidden "effect" (path_show [key])) (weft/leaf "h3" [] record.txt_at(codex_slots/method)) (weft/leaf "pre" [] record.txt_at(codex_slots/payload)) (weft/leaf "p" [] "Submit the JSON result required by this request, or a JSON-RPC error.") (weft/el "select" [(weft/att "name" "reply_kind")] [(weft/leaf "option" [(weft/att "value" "result")] "Result") (weft/leaf "option" [(weft/att "value" "error")] "Error")]) (weft/leaf "textarea" [(weft/att "name" "reply") (weft/att "required" "required") (weft/att "aria-label" "JSON reply")] "") (weft/leaf "button" [] "Submit reply")]
```

**Syntax trial:** Find a readable core-language layout for nested library calls and arrays. Keep this example in 1.0 review even though `~ namespace` and its DSL are excluded. Do not introduce a replacement builder spelling to make the example shorter.

**Preserve:** Keep the form action, hidden inputs, control names, option values, required textarea, accessibility attribute, and child order.

## 10 A generated 30-argument API call

This file explicitly identifies itself as generated by schemagen from the OpenRouter swagger. The first excerpt is only the `url_get_models` signature: a base string plus 29 optional parameters, with its body omitted. The second is the complete `fetch_for` declaration, forwarding a request record into that positional API. These are corpus specimens, not instructions to edit generated output.

Source: [extras/mounts/openrouter/open_router_api_hand.foil](../extras/mounts/openrouter/open_router_api_hand.foil), starting at line 45.

```foil
+ url_get_models
  \ u0=str
    offset=maybe[nat]
    limit=maybe[nat]
    category=maybe[str]
    supported_parameters=maybe[str]
    output_modalities=maybe[str]
    sort=maybe[str]
    q=maybe[str]
    input_modalities=maybe[str]
    context=maybe[nat]
    min_price=maybe[str]
    max_price=maybe[str]
    arch=maybe[str]
    model_authors=maybe[str]
    providers=maybe[str]
    distillable=maybe[str]
    zdr=maybe[str]
    region=maybe[str]
    min_output_price=maybe[str]
    max_output_price=maybe[str]
    min_age_days=maybe[nat]
    max_age_days=maybe[nat]
    min_intelligence_index=maybe[str]
    max_intelligence_index=maybe[str]
    min_coding_index=maybe[str]
    max_coding_index=maybe[str]
    min_agentic_index=maybe[str]
    max_agentic_index=maybe[str]
    min_tool_success_rate=maybe[str]
    max_tool_success_rate=maybe[str]
  ^ str
```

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

**Syntax trial:** Try multiline calls against the real arity and optional types. Compare that with a generator/API change that accepts a request record directly. A different call rune alone cannot remove the repeated field forwarding. Do not silently add named arguments or record spreading to the 1.0 grammar.

**Preserve:** Keep the parameter-to-field mapping, GET/POST selection, URL generation, payload encoding, timeout, authorization header construction, and empty-row fallback. Changes to generated structure should ultimately come from its generator/schema.

## 11 Nested optional decoding

The host decoder contains a local `maybe[row[...]]` computation, two nested propagation steps, and a later propagation whose binder and operand are both `operations`. Enclosing namespace: `goo_wire`.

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

**Syntax trial:** Check that the `<` body and the surrounding `=` binding have an unambiguous layout under reference Rex. Compare spelling and indentation separately from renaming intermediate variables or extracting a helper.

**Preserve:** Any failed field or operation decode must still fail the whole result; preserve decoding order and operation order.

## 12 A wide recursive record and its wire encoder

A twenty-field record sits on one line; its binary encoder repeats specialized optional helpers and tiny lambdas, including recursive children and nested profile/context/display types. These are sibling declarations inside `goo_wire`.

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

**Syntax trial:** Keep `+ pane`, use `@` for its field body, and try tall field layout plus delimited recursive groups for the type and codecs. Use this to ask whether repeated specializations are readable without adding inference promises to the spec. The row of byte fragments remains an array, not a tuple.

**Preserve:** Preserve all twenty field types and wire field numbers, omitted option behavior, recursive child encoding, and concatenation order. Grouping must not change the record’s nominal identity.

## 13 Numeric code with error fallbacks and negation

These `goo_fp` declarations combine scalar arithmetic with typed `Seq` error expressions that still supply a scalar fallback. The comparison includes `!(!(eq a 0) || !(eq b 0))`, a particularly useful pressure test when `!` moves to type variables.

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

**Syntax trial:** Try ordinary `not` on the actual nested condition. Keep any proposal for a polymorphic error/nonreturning expression separate: the rune changes do not themselves remove the typed fallback. Use this sample when deciding what `strict` forces.

**Preserve:** Preserve zero handling, sign comparison, overflow/division failures, and demand timing. Keep the bit constants and arithmetic unchanged during a syntax-only trial.

## 14 Unicode data, tuples, and a typed loop

The gematria function combines a table of Hebrew letters and numeric values with tuple type syntax, tuple patterns in two lambdas, explicit fold specialization, and a loop. This is production application code, not a tuple-only fixture; its enclosing declarations are omitted.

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

**Syntax trial:** Try `*` construction on the table while keeping the outer homogeneous array distinct. Use `{* ...}` for tuple types and faced bindings, keeping parenthesized tuples for values and constant patterns. Check how generic arguments containing tuple types are delimited. Keep Unicode literals unchanged.

**Preserve:** Preserve the lookup table, text slicing and loop bounds, treatment of final forms, ignored characters, and accumulated values. Do not mix algorithm changes into the syntax comparison.

## 15 A staircase of parenthesized receivers

A four-element renderer list is expressed through deeply parenthesized `.cons` receivers. It looks small but is a good test of whether the selected call equivalences yield a simpler, unambiguous spelling.

Source: [src/foil/stdlib/runtime/goo/model.foil](../src/foil/stdlib/runtime/goo/model.foil), starting at line 23.

```foil
  + html_types
    ' The caller supplies the canonical namespace of the value codecs.
    \ root=path
    ^ list[goo/renderer]
    ((((list/one (goo/renderer root.snoc('duration) "duration")).cons((goo/renderer root.snoc('time) "time"))).cons((goo/renderer root.snoc('path) "link"))).cons((goo/renderer root.snoc('text) "text")))
```

**Syntax trial:** Compare prefix application, a dotted chain, and a tall layout under the reference parser. Test the resulting call tree rather than merely removing parentheses that look redundant. No pipeline syntax is needed.

**Preserve:** Keep the receiver and operand of each `cons` unchanged, including list order and codec paths. Textual constructor order is not automatically final list order.

## 16 HTML assembled from string fragments

The gallery row is a single very long concatenation of HTML fragments, escaped dynamic values, nested singleton concatenations, and an empty concatenation. The original quoting is preserved literally. Enclosing namespace: `goo_pages`.

Source: [extras/mounts/goo/pages.foil](../extras/mounts/goo/pages.foil), starting at line 21.

```foil
  + row_markup
    \ name=str source=str meta=json
    ^ str
    | str/cat_all [(str/cat_all ["<tr data-example="""]) (goo_html/escape name) (str/cat_all [""" data-case="""]) (goo_html/escape (show (goo_pages/sorted_json meta))) (str/cat_all ["""><td class=""text-left align-top p-4 border-b border-line bg-panel""><div class=""flex justify-between items-center gap-2 mb-2""><h2 class=""text-sm font-semibold"">"]) (goo_html/escape (goo_pages/meta_text meta "title" name)) (str/cat_all ["</h2><a href=""/?example="]) (goo_html/escape name) (str/cat_all [""" class=""text-accent text-xs"">Open in inspector</a></div>"]) (goo_pages/note meta "oracle") (str/cat_all []) (goo_pages/note meta "notes") (str/cat_all ["<pre class=""gallery-source m-0 p-3 bg-canvas font-mono text-xs rounded border border-line"">"]) (goo_html/escape source) (str/cat_all ["</pre></td><td class=""text-left align-top p-4 border-b border-line bg-panel""><div class=""flex flex-wrap items-center gap-2 mb-2""><label>Width <select class=""case-width border border-line rounded px-2 py-1 bg-panel"" aria-label=""Content width for "]) (goo_html/escape name) (str/cat_all ["""></select></label><span class=""case-settings text-xs text-muted""></span></div><p class=""case-status text-xs text-muted"" role=""status"">Waiting to render…</p><div class=""gallery-preview mt-2""></div></td></tr>"])]
```

**Syntax trial:** Compare layout-only changes with library helper extraction. This also tests the chosen Rex string grammar against real source; do not silently repair quoting while claiming a byte-for-byte syntax migration. Interpolation or a markup DSL would be separate proposals, not assumed 1.0 features.

**Preserve:** Keep literal text, attribute values, escaping, dynamic insertion order, and resulting markup. Builder activation remains out of scope.

## Decisions exposed by this corpus

- **Call grouping and layout (D02, D10, D15):** trailing lambdas, nested maps,
  multiline dotted chains, and lambdas beginning with guards need explicit
  reference-Rex parse cases. Curried `f(a b)`, `f(a)(b)`, and `(f a b)` must
  normalize to equivalent behavior, while argument expressions retain their
  grouping. Test demand consistently across those equivalent spellings.
- **Tuple grammar (D15):** the Unicode table and build transaction require
  tuple construction, tuple types, tuple patterns, and arrays of tuples to be
  distinguishable. Curly `{* ...}` types/faced bindings and parenthesized
  `(* ...)` values/constant patterns are selected;
  multiline array values also use tall `*`, with homogeneous typing retained.
  Single-line arrays and type specialization keep brackets.
- **Negation and demand (D10, D15):** the numeric functions and command handler
  expose real expression `!` uses and typed error fallbacks. Use existing
  `not` for negation; define `strict` before claiming it preserves behavior.
- **Types and declaration units (D14, D15):** callback records and recursive
  codecs exercise `+` declarations with `@` type bodies and `|>` / `|<`
  recursive group delimiters. Directives attach as the first declaration-body
  item. Complete group layout, visibility, inheritance, and name/identity rules.
- **Library and generator work:** positional API forwarding, repeated JSON
  wrappers, record updates, and string assembly remain verbose after rune
  changes. Named arguments, spreading, interpolation, or update sugar would
  need separate decisions; this corpus does not silently add them to 1.0.

For each eventual target-syntax trial, first compare the reference-Rex tree,
then the elaborated call structure and types, then values and relevant demand
traces. Keep the baseline excerpts here unchanged so those comparisons have a
stable source.
