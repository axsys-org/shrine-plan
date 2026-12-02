# Foil 1.0 decision register

Status: final audit, 2026-11-27. The previous decision queue is complete. The
[implementation-readiness audit](note/foil-1.0-final-audit.md) tracks seven clarifications: **A01 is deferred, A04–A07 are selected, and
A02 pattern demand and A03 recursion are selected**. The narrower named-constant
pattern eligibility question remains an unselected A02 follow-up. Unselected recommendations are not rules. Explicitly deferred policies and features remain deferred. This is
not a claim of compiler conformance or a shipped release.

The [specification](FOIL_1_0_SPEC.md) is the consolidated language contract.
This register indexes decisions instead of duplicating the full specification.
The [Rex/literal profile](note/foil-1.0-rex-literal-profile.md) is selected and
incorporated into that contract. Implementation evidence uses baseline
`2297414a6f9e07d7624fb83c8677821c0e60b015`.

## Review disposition

| ID | Area | Status | Contract |
| --- | --- | --- | --- |
| D01 | Release scope | Selected | Language contract only |
| D02 | Source grammar and Rex | Selected | Pinned reference, new syntax only, source restrictions |
| D03 | Literals and auras | Selected profile; runtime aura validation deferred | Canonical non-floating codecs and expected-type-directed literals |
| D04 | Imports | Selected | Three revision modes, ordered transitive overlays, atomic units |
| D05 | Identity and brands | Selected | Versioned normalized schemas, canonical arguments, fixed registry |
| D06 | `any` | Selected | Implicit entry, checked category extraction, container widening |
| D07 | `pail` | Selected with explicit aura limitation | Nominal membership, NF before recursive validation, first mismatch |
| D08 | Patterns and propagation | Selected | Nested patterns, guards, ordered coverage, builtin-only propagation |
| D09 | Generics and inference | Selected bounded feature set | Declaration parameters, complete lists, limited inference |
| D10 | Evaluation | Selected; runtime gas/failure policy deferred | PLAN, callee conventions, explicit shallow demand, protected NF |
| D11 | Lookup and generated names | Selected | Normal bare-name resolution, ordered methods, collision errors |
| D12 | Reflection and conformance | Selected; API standardization excluded | Static reflection and documented conformance environment |
| D13 | Compatibility | Selected | New syntax only; system breach without data migration |
| D14 | Cores | Selected | Closed public groups, compile-time parameters, specialization identity |
| D15 | Rune and directive grammar | Selected | Target forms, directive placement/scope/validation |
| D16 | Recursive brand omission | Explicitly deferred | No omission rule selected |

The final four review bundles are complete: generated helper naming is selected;
API standardization is excluded; static reflection is selected; the Rex/literal
profile is selected. Old “release gate,” “remaining grammar,” and “remaining core
semantics” labels have been retired. Compiler algorithms, byte encodings,
optimization strategy, and conformance cases are engineering work rather than
additional design approvals.

## D01 Scope of the release

Language syntax, resolution, types, evaluation, generated members, the specified
imports/publication rules, nominal identity, reflection, and selected primitive
behavior form the contract. Host APIs and application libraries are outside it.
No minimum API catalogue or separate runtime API specification is required.
Builder activation is excluded; ordinary UI/tree library calls remain ordinary
language use. See [scope](FOIL_1_0_SPEC.md#1-scope-and-conformance).

## D02 Source grammar and Rex version

Use Haskell/reference `Rex.Tree2`, repository `liam-fitzgerald/rex`, revision
`6df2a8916d636f1314deacc3ca89b4383b0eba3e`, already in `flake.lock`.
Reference grouping, lexical boundaries, comments, and text layout apply subject
to Foil's restrictions. Compatible implementations are allowed; the local
`haskell` mode still needs parity verification.

Require valid UTF-8; normalize CRLF to LF including multiline literal contents;
use spaces for syntax, preserving tabs in literal text. Word identifiers are
ASCII-only matching `[A-Za-z_][A-Za-z0-9_]*` with bare `_` reserved; natural
literals use canonical decimal spelling (reject leading zeros);
literal/documentation text may be Unicode. Keep separated-tick
documentation and the doctest marker. Add no new comments or escapes.
Use only the new syntax. See [source rules](FOIL_1_0_SPEC.md#2-source-text-and-rex-structure)
and the [selected profile](note/foil-1.0-rex-literal-profile.md).

## D03 Literals, auras, and boolean conventions

The complete canonical non-floating profile is selected, including timestamps,
durations, and path codecs. Reject malformed/reserved forms, floating-point
literal codecs, and deprecated percent text aliases; retain canonical dollar
forms. `f` uses yes=1/no=0. Accept reference cords, tapes, spans, and pages with
literal backslashes.

Literals use expected types; existing values require explicit conversion.
Defaults are natural singleton types, `str`, `sym`, and `path`; natural
singletons widen to `nat` in joins and when inferred for generic type
parameters, unconstrained row literals, or anywhere inside `%` loop
initializers. `bool` is a distinct built-in type (`./false` = `0`, `./true` =
`1`) strictly disjoint from `nat` and `nat/f`, with exhaustive matching and
`0`/`1` projection validation; `?` conditions and guards accept either `bool`
or `nat`. Floating-point aura types and fixed brands
remain despite their literal exclusion. **Runtime aura validation is deferred**:
codec acceptance does not choose representation-only checks or per-aura predicates.
See [literals](FOIL_1_0_SPEC.md#4-values-and-literal-forms).

## D04 Import precedence and transitive visibility

`-@` pins an absolute revision; `-*` floats an absolute path against the fixed
namespace snapshot; `-~` resolves `:/`-anchored sibling paths (single or
multi-segment; `,/` rejected) relative to the file's publication path,
checking the current publication unit first and the snapshot second. Imports
are allowed at module top level only (reject nested imports inside `+`
declarations or `|>` cores). Compiled artifacts retain exact dependencies.
Different revisions may coexist.

Transitive imports are ordered top to bottom, with later imports overriding
earlier ones. Prefix the full transitive namespace without leakage. Lexical
bindings outrank own declarations, which outrank imports, which outrank shadowable
builtins. Publication units are atomic; failures consume no type versions.
The namespace snapshot is fixed except for intended child publication; no race
retry protocol is required. See [imports](FOIL_1_0_SPEC.md#32-imports-and-visibility).

## D05 Nominal identity, sums, and compatibility

Types publish at their public path, starting at version 1. Unchanged normalized
schemas retain versions; changes increment versions. Mutually dependent type
groups compare with stable internal references and receive versions atomically.
Sum order and duplicate occurrences do not change normalized membership; field
order, declared generic parameter order, and nominal record invariant
predicates (`@ ... \ r=_ BODY`) do matter. Kernel path/version
uniqueness is relied on, not re-specified by Foil.

Canonical descriptors cover builtin types (including distinct `bool`), constant
types, and nominal types, resolving aliases and retaining nominal identity,
version, and all specialization arguments, including unused ones. Finite nominal
references avoid recursively embedded schemas. Identity comparison requires no
runtime schema lookup; namespace-backed `any` to `pail` validation is deferred
separately under A01. Branded generics are invariant. Valid sums flow implicitly
into `pail`. Core specialization distinctions
survive reflection and runtime checks through the branded-application overlay.

The fixed brand allocation and payload schemas are selected; the full reserved
interval is protected, the registry is append-only, and retired numbers are never
reused. Generic system types support `any`, `pail`, and `nat` as minimum
runtime/conformance targets under the general applied-brand model, including all
nine `either` combinations. Concrete byte encodings are implementation work.
Function identity uses the same public definition/version/specialization model,
retaining unchanged normalized definitions across republication and versioning
mutually recursive function groups and core members per strongly connected
component; constant closures also compare captures.
See [identity, registry, and schemas](FOIL_1_0_SPEC.md#64-nominal-identity-brands-and-publication).

## D06 The safety contract of any

Implicit entry into `any` neither wraps nor forces. Extract via `any/to_nat`,
`any/to_pin`, and `any/to_pail`, returning the specified `maybe` types after
category checks for nat/pin. The `any` to `pail` validator is deferred pending
an injected whole-namespace-reading syscall that can obtain the pail type and
validate the value. This supersedes the earlier brand-only entry promise.
There is no unchecked general extraction or function
contract inference. Rows, pins, and same-arity tuples widen covariantly without
copying or forcing; tuples may widen to rows when every component fits. This
must not bypass nested branded-generic invariance or checked narrowing.
See [the dynamic boundary](FOIL_1_0_SPEC.md#54-the-dynamic-boundary).

## D07 Pail membership and erased generic projections

Carrier entry requires a valid Foil nominal-record brand and specialization
overlay, not just a nonzero tag; valid sums also flow implicitly into `pail`.
Typed projection (`pail/as[T]` and generated `T/try_from_pail` for records and
named sums) accepts concrete nominal records and valid sums, statically
rejecting non-record/non-sum targets. It demands the entire pail to PLAN
NF before checking identity, specialization, arity, and fields (checking exact
values for constant types and `0`/`1` for `bool`). Validate depth
first, in field declaration order and left-to-right element order; stop at the
first mismatch. For nominal records declaring an invariant predicate
(`{\ T ^ bool}`, nominal `@` records only), run the predicate bottom-up after
all fields pass (`./false` yields `./none`; predicate errors propagate). Success
preserves the original value; evaluation failures propagate. Validate pinned
contents except where `pin[any]` promises only a pin.
Finite recursive data is supported through generated validators.

Reject projection targets requiring function validation. `any` and `pail`
fields retain their respective weak contracts. Runtime aura predicates remain
explicitly deferred, with no inferred default from codecs or old casts.
See [projection](FOIL_1_0_SPEC.md#65-pail-and-record-projection).

## D08 Pattern coverage and propagation protocol

Try arms top to bottom; the first complete match wins. Support nested tuple and
constructor patterns, refutable `row[T]`-to-tuple length/element matching, all
non-floating literal families (with expected-type-directed elaboration), named
constants, type-only patterns, faced bindings, inferred `name=_`, and wildcards.
Value-pattern equality covers finite data and `pin[T]` (rejecting functions,
`any`, and `pail`). Reject unchecked static narrowing, computed patterns,
duplicate bound names, provably unreachable arms, and possible fallthrough
without a fallback (`> ./true` and `> ./false` exhaust `bool`). Unguarded
introductions (`>`), `=` destructuring, `<` payload patterns, and function
parameters must be provably irrefutable.

Test ordinary refutable patterns left to right, depth first, stopping at the
first mismatch. Wildcard fields add no demand. Keep unused irrefutable
destructuring lazy, subject to strictness (in strict bodies, `> PAT value`
forces `value` shallowly like `=`) and explicit demand. Full-NF checked
projection remains a separate boundary. Named-constant reference eligibility
was not additionally selected by this demand-order decision.

`PAT&(guard)` is allowed on `?` match arms and `> PAT&(guard) value ELSE`: it
checks the pattern before evaluating the `bool`/`nat` guard once. False tries
the next arm (or selects `ELSE`); errors propagate. Guards do not establish
coverage. `<` supports only builtin `either`/`maybe` identities, including
aliases; the optional `{\ E1 ^ E2}` error mapper is `either`-only and evaluates
only on `./err`, and failure reconstruction uses the destination specialization.
See [patterns and control flow](FOIL_1_0_SPEC.md#9-control-flow-and-patterns).

## D09 Generic parameters and inference boundaries

`!` is body-local and `!!` is inherited through declarations (`!!` precedes `!`
when both appear). Preserve all parameters and their order. Reject generic
shadowing and duplicate binders. Explicit argument lists are complete (with the
sole syntax-sugar exception of prefix partial application on plain transparent
type/core alias declarations without explicit `!`/`!!` binders, which eta-expands
remaining parameters under `!!` without introducing higher-kinded parameters or
`_` holes); non-core `!!` children and generated helpers use parent-before-slash
explicit spelling (`box[nat]/value`, `maybe[nat]/some`) and allow omitted-bracket
call inference.
Ordinary inference uses argument and expected-result types only when unique,
widening natural singletons to `nat`. Constant parameters are explicit unless
fixed by the enclosing specialization. Method inference treats the receiver as
the last argument. External core arguments remain explicit, to revisit after
implementation.

Function types distinguish arity (`{\ A B ^ C}` vs. `{\ A ^ {\ B ^ C}}`);
currying equivalence governs application chains, not function-type equality.
Recursive functions require signatures unless trivially supplied by context.
`%` loops have the selected limited initializer/nonrecursive-exit inference,
widening natural singletons anywhere inside inferred initializers; re-entry
checks established types. Self references select the nearest lexical
function/loop. Branch and row joins widen natural singletons to `nat` and
require annotations when unresolved rather than inventing `any`/`row[any]`.
First-class polymorphism and higher kinds are excluded. Recursive function/type
dependencies must retain all resolved compile-time arguments, including value
parameters and inherited core arguments; runtime arguments may change. See [bindings](FOIL_1_0_SPEC.md#10-bindings-and-recursion),
[generics](FOIL_1_0_SPEC.md#11-generics), and
[inference](FOIL_1_0_SPEC.md#53-expected-types-and-joins).

## D10 Laziness, effects, failure, and optimization

Follow PLAN evaluation semantics as defined by the runtime profile. A strict
callee forces arguments left to right on body entry and forces its result; a
lazy callee controls argument demand even when called from strict code. A strict
caller forces the lazy callee's result. Function values preserve conventions,
which are absent from function types. Declaration values evaluate to NF at
compile time, including specialized core values, and must satisfy all reachable
nominal record invariants bottom-up before publication succeeds. Strict locals
are eager in source order; lazy locals are shared and demand-driven. `~ strict` governs the
declaration's own body (including `%` loops and inline lambdas inside it) but
not nested `+` declarations or cores; `~~ strict` propagates into nested
declarations, cores, and generated record/sum constructors and helpers. Retain
explicit strict parameters, operands (forced left to right at their call
boundary, including inner call boundaries on chained returned functions), both
strict-local spellings, left-to-right element demand, sequencing, and terminal
demand with their distinct shallow boundaries. Equivalent curried spellings
preserve demand; `#` reverses arguments across curried spellings while forcing
marked operands left to right in source order.

`specialise` optionally requests partial evaluation using known constants;
constant functions require both code and captured environment to be known.
Declining is allowed; transformations must preserve behavior and identity.
Explicit specialization still performs required pure compile-time evaluation,
with purity enforced by runtime sandboxing. Gas/failure policy is deferred.

Keep internal bottom without a source spelling. Retain the `try` primop (current
binding `Try`), lazy in its input argument so input failures are caught inside
the protected region even from strict callers, with NF of the result inside its
protected region. Runtime-owned catchable failures and sandbox mechanisms are
not new Foil decisions.
See [evaluation](FOIL_1_0_SPEC.md#12-evaluation-and-explicit-demand).

## D11 Lookup and generated names

Bare names resolve normally; there is no implicit field lookup. Methods search
the receiver's alias/type namespace, then the underlying type, with no global
fallback or retry after incompatible arguments. Competing visible paths use
semantic precedence (`own declarations > later imports > earlier imports >
builtins`), reporting an ambiguity error when distinct paths at the same
priority provide different competing methods. UFCS on a core-headed type (`ordered_map[A]`) or a specialized core member
type (`core[A]/item`) uses the receiver's known specialization. Direct field
access `recv..field` bypasses UFCS (including alias methods) and targets
exclusively the underlying nominal record's generated field accessor `T/field`,
so `| recv..fn x`, `recv..fn(x)`, and `(recv..fn x)` read the field first and
call the stored function; parenthesizing a single-dot head (`| (obj.get_fn) x`)
still calls a function returned by a zero-extra-argument UFCS method.

Reject every generated-name collision, reporting both origins (including
generated `T/valid` predicates for nominal records with invariants). Sum helper sets
are generated once per distinct resolved member (`S/try_case` returns the single
field or the nominal case record `C` for multi-field cases). Helper suffixes and
enum-reader strings use that member's own declared unqualified name through
aliases, nested sums, and import prefixes; distinct members with colliding names
(including distinct specializations of the same record) still fail in named `+`
sum declarations and require wrapper records.
See [methods](FOIL_1_0_SPEC.md#8-fields-and-methods) and
[generated operations](FOIL_1_0_SPEC.md#62-sums-and-generated-operations).

## D12 Reflection and conformance artifacts

Static `(^ expression)` (the one-operand parenthesized form) elaborates and
checks its operand strictly in value position without executing it at runtime,
even in strict code. Reflect the assigned static type (`any` remains `any`) and
preserve selected nominal/version/specialization identities.
No reflection API catalogue, concrete descriptor encoding, or universal runtime
schema resolver is required.

API standardization is excluded; the [API inventory proposal](note/foil-1.0-required-api-review.md)
is withdrawn. Document the environment used by executable conformance cases
without freezing its exports. See [reflection](FOIL_1_0_SPEC.md#13-reflection-and-runtime-operations)
and [implementation acceptance](FOIL_1_0_SPEC.md#16-status-deferrals-and-conformance).

## D13 Alternate spellings and compatibility policy

Only new syntax is accepted. Reject legacy imports, nested imports, anchors,
bare constructors, generic binders, glued-return function types, expression
pipelines, `##`, executable `?=`/`!?=`, `||`/`&&`, structural variants, and
empty bracket rows. Keep the
documentation doctest marker and ordinary lazy boolean functions. Builder
activation is excluded. Move system types to the selected fixed nominal brands
through a system breach: no old-data migration or dual-format support is required.
Source converters and compatibility preprocessors are not required deliverables.
See [diagnostics and exclusions](FOIL_1_0_SPEC.md#15-diagnostics-and-unsupported-forms).

## D14 Cores for mutual recursion and joint optimization

`|>` appears directly inside a `+` declaration—either as the sole body of a
pure core namespace or following the owning declaration's own body (`@`, `&`,
alias, function, or value) to wrap its child declarations—and `|<` closes it
(without mixing loose `+` children outside `|> ... |<`). The owning
declaration, its generated helpers, and its `|> ... |<` children form one
closed mutually recursive core unit, with members exposed as public selectors
beneath the owning path. Cores are closed, allow nested cores, and expose all
members regardless of declaration order. Infer acyclic definitions by dependency
order. Recursive value initialization (including static cycles passing
transitively through function bodies, `x -> f -> x`) and recursion across core
boundaries are excluded; ordinary namespace reopening and sequential local
bindings are separate.

Parameters are compile-time only. Equal definition/arguments give equal member
types; different arguments give distinct types. Equality uses resolved types,
typed data, and function code identity plus constant captures, before optional
optimization. Use `core[A]/member[B]`; sibling references (`:/member`) and bare
enclosing-core references (`core` and `core/member` lexically inside `core`)
retain the enclosing specialization. Plain declaration bodies may also define
compile-time transparent aliases to specialized cores (`+ my_map
ordered[nat cmp]`), aliasing both any owning body and its child core namespace
without introducing runtime whole-core values. Individual members (and an
owning declaration's own record constructor/value/function) may be runtime
values; whole-core namespaces may not. No particular joint optimization or
internal core representation is mandated.
See [cores](FOIL_1_0_SPEC.md#34-cores).

## D15 Selected rune grammar and compiler directives

All declarations use `+`; record bodies use named `@` fields, sums use nonempty
`&`, and plain type bodies are aliases. Sums allow duplicates and nesting while
rejecting indistinguishable distinct alternatives and sum/alias-only cycles.
Use curly tuple types and faced constructor/tuple bindings; parentheses construct
or compare constants. Empty/singleton tuples retain arity without wrapping rules.

Directives precede documentation, then generic binders, then the body. `~` is
local; `~~` is inherited/file-wide. Nearest scope wins; local overrides do not
change descendant defaults. Reject same-scope strict/lazy conflicts and unknown
flags; identical flags are idempotent. Separate flags with commas and no spaces;
reject missing, empty, and trailing entries. The selected `specialise` request
uses these same scopes. Preferred specimen style is tall calls, aligned
continuation runes, single-line wide forms, and at most four backsteps.
See [form reference](FOIL_1_0_SPEC.md#23-foil-form-reference),
[directives](FOIL_1_0_SPEC.md#121-compiler-directives), and
[style](FOIL_1_0_SPEC.md#selected-source-style).

## D16 Recursive types and repeated brands — deferred

Revisit whether expected types can avoid repeating brand information during
recursive construction. Clarify source notation, descriptor sharing, and runtime
representation separately. Finite nominal descriptors alone do not omit runtime
brands. Any future rule must preserve identity, matching, reflection, checked
projection, and passage through `any`/`pail`; no implicit existing-value conversion
or brand elision is selected now.

## Final audit clarifications

These are concrete gaps found by the final pass, not reversals of selected rules.
The [audit](note/foil-1.0-final-audit.md) gives examples, affected sections, and
dispositions. Unselected recommendations remain proposals.

| ID | Disposition | Related decisions |
| --- | --- | --- |
| A01 | Deferred: inject a syscall to read the whole namespace and obtain the pail type for validation on `any` to `pail` entry; dynamic narrowing details remain deferred | D06–D08 |
| A02 | Selected: left-to-right depth-first tests, stop at mismatch, no wildcard-field demand, lazy unused irrefutable bindings; named-constant eligibility remains an unselected follow-up | D08, D10 |
| A03 | Selected: reject recursion through changing resolved compile-time arguments, including types, values, and inherited core arguments | D05, D09, D14 |
| A04 | Selected: function identity follows the same definition/version/specialization model as type identity, retaining closure capture equality | D05, D14 |
| A05 | Selected: declaration values evaluate to NF at compile time, including specialized core values; local bindings retain their conventions | D10, D14, D15 |
| A06 | Selected: exclude zero-argument functions and their types; retain ordinary values, zero-field records, and empty tuples | D09, D10, D15 |
| A07 | Selected: sums discriminate only between concrete nominal record cases (pails), not bare or structural values | D05, D08, D09 |

## Deferred topics and next work

The [specification's deferral table](FOIL_1_0_SPEC.md#explicit-deferrals-and-exclusions)
is the consolidated list. In particular, namespace-backed `any` to `pail` validation, runtime aura validation, recursive
brand omission, and compile-time gas/failure policy remain deliberately unsettled.
Manifest-provided imports and the excluded feature families are not additions
to the current review queue. Explicit external core arguments are a selected
rule with a post-implementation usability revisit.

Next work is implementation and conformance: parser/profile parity, elaboration,
identity/publication, checked validation, and demand traces, followed by the
compiler-facing documentation update. The specimen checks establish grouping
and static preservation only; they do not establish Foil typechecking/execution.
If implementation exposes a new semantic gap, state that concrete gap explicitly.
Do not reopen already selected rules merely because their algorithms or tests
still need to be written.
