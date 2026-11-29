# Foil 1.0 language specification

Status: consolidated language contract under final audit, 2026-11-27. The prior
decision queue is complete; the [implementation-readiness audit](note/foil-1.0-final-audit.md)
tracks the final clarifications: A01 is deferred; A04–A07 are selected;
A02 pattern demand and A03 recursion are selected. The narrower question of
named-constant pattern eligibility remains unselected; recommendations are not rules. Explicit deferrals remain in section 16. This document does
not assert that a Foil 1.0 compiler has shipped or conforms to the contract.
Implementation evidence refers to baseline
`2297414a6f9e07d7624fb83c8677821c0e60b015`.

Foil is an expression-oriented language with static type checking, checked
dynamic boundaries, lazy shared evaluation by default, and a Rex surface
syntax. It targets PLAN. Requirements in this document describe Foil 1.0;
implementation notes identify gaps and are not alternative language rules.
Examples use target syntax unless explicitly labeled historical. Schematic
fragments require an enclosing environment.

The [decision register](FOIL_1_0_DECISIONS.md) indexes settled decisions,
explicit deferrals, and implementation work. The selected
[Rex/literal profile](note/foil-1.0-rex-literal-profile.md) forms part of this
contract. Historical source excerpts remain in the sample workbooks.

## Selected changes for 1.0

| Area | Contract | Details |
| --- | --- | --- |
| Source | Pinned Haskell/reference Rex; UTF-8, LF normalization, spaces-only syntax, ASCII identifiers, new syntax only | Section 2 and the Rex/literal profile |
| Declarations | All headers use `+`; `@` records, `&` sums, plain type bodies as transparent aliases | Sections 3 and 6 |
| Names and imports | `,/` children, `:/` siblings, `./` constructors; ordered transitive imports using `-@`, `-*`, `-~` | Section 3 |
| Cores | Closed, public, declaration-body `\|>` / `\|<` groups; compile-time specialization and child selectors | Section 3.4 |
| Literals and collections | Canonical non-floating codecs; `{* ...}` tuple types, faced patterns, `*` construction; `row[T]/empty` | Sections 4–6 |
| Identity | Versioned nominal definitions, normalized schema comparison, canonical specialization arguments, fixed system brands | Section 6.4 |
| Calls and inference | Equivalent curried spellings; receiver-last methods; declaration-level generics with `!` and `!!` | Sections 7, 8, and 11 |
| Patterns | Nested typed and constant patterns, guards, first complete match, coverage checks | Section 9 |
| Evaluation | Callee-driven argument convention; strict entry/result forcing; explicit shallow demand and shared locals | Section 12 |
| Directives | Local `~` and inherited/file `~~`; `strict`, `lazy`, optional `specialise`; comma lists without spaces | Section 12.1 |
| Reflection | Static, non-evaluating `(^ expression)` with specialization-aware identity | Section 13 |
| Scope | Language contract only; no API catalogue or builder activation | Sections 1 and 14 |

The selected call equivalences are:

```foil
| foo.bar baz
foo.bar(baz)
(foo.bar baz)
```

and:

```foil
| foo bar
foo(bar)
(foo bar)
```

Currying also makes these equivalent:

```foil
f(a b)
f(a)(b)
(f a b)
| f a b
```

Each set must resolve the same callable, pass the same operands, and have
the same typing and evaluation behavior. These are notation examples, not an
executable module.

A declaration with a `|>` body compiles to a named mutually recursive core;
`|<` closes the body. Nested declarations become public selectors beneath that
core. Section 3.4 specifies membership, specialization, visibility, and recursion
boundaries; section 6.4 specifies identity and publication.

[The syntax sample workbook](note/foil-1.0-syntax-samples.md) collects real
source excerpts for trying these changes, with the behavior each should preserve.
[The production sample corpus](note/foil-1.0-production-samples.md) adds the
awkward cases: dense callbacks, state updates, codecs, UI calls, generated APIs,
and deeply nested expressions.
[The rewritten specimens](note/foil-1.0-new-style-specimens.md) now show the
selected syntax on those production cases, with original code alongside.

Start with [scope](#1-scope-and-conformance),
[modules](#3-modules-and-names), [literals](#4-values-and-literal-forms),
[types](#5-types-and-compatibility), and
[records and identity](#6-records-sums-aliases-and-identity).
The later sections cover [application](#7-functions-and-application),
[control flow](#9-control-flow-and-patterns), [generics](#11-generics),
[evaluation](#12-evaluation-and-explicit-demand), and
[conformance and deferrals](#16-status-deferrals-and-conformance).

## 1 Scope and conformance

**Release boundary:** Foil 1.0 is the language contract only. It covers
source structure, resolution, types, expressions, evaluation, compiler-generated
members, the selected import/publication semantics, nominal identity and brands,
reflection identity, and selected primitive semantics. It relies on the PLAN evaluation semantics defined by the runtime profile. It does not freeze the complete native environment or require a
separate runtime API specification as a 1.0 deliverable. The current implementation
combines language facilities with host APIs; conformance must distinguish them.

**API non-standardization.** Foil 1.0 does not standardize an API
inventory or require a minimum builtin/library surface. The proposed minimum
API catalogue is withdrawn, not a release gate. Runtime and library exports
and their API versions are outside this language specification. This does not
revoke already-selected language semantics, syntax, compiler-generated member
rules, or particular behavioral decisions recorded in this spec; it rejects
turning those decisions into a separate standardized API catalogue. Conformance
cases may use an explicitly documented test environment without freezing that
environment as the Foil 1.0 API.

The complete `stdlib/base` and `stdlib/runtime` libraries, Shrine transactions,
Helm protocols, Grove, Goo, source mounts, editor protocols, and compilation
caches are outside the language release boundary. Their APIs may depend on Foil 1.0 without
being frozen by it. Builder activation and its associated
DSL are excluded from this release. Ordinary calls to tree/UI construction
libraries remain ordinary Foil; they require no builder language extension.

A conforming implementation must preserve the accepted programs, static
rejections, values, and explicit demand behavior of the agreed core. It may
choose different internal representations except where the selected language
contract fixes an observable representation or depends on PLAN semantics. Optimizations must preserve
explicit demand boundaries. Diagnostic wording, speed, and memory use are not
part of the language contract.

The form grammar below operates on Rex grouping. Its byte-level grammar is
fixed by the reference revision and Foil restrictions in the selected
[Rex/literal profile](note/foil-1.0-rex-literal-profile.md). Conformance also needs
executable cases with a documented test environment; no standardized API
inventory is required. See section 16.

## 2 Source text and Rex structure

### 2.1 Tokens and layout

Source follows Haskell/reference `Rex.Tree2` at revision
`6df2a8916d636f1314deacc3ca89b4383b0eba3e` of `liam-fitzgerald/rex`, already
locked in [flake.lock](flake.lock). Reference grouping, lexical boundaries,
comments, and text-form layout apply subject to the Foil restrictions below.
Compatible parser implementations are permitted; Haskell execution is not a
language requirement. The local parser's `haskell` mode needs conformance
verification against this revision.

Words, literals, bracketed forms, adjacent forms, and rune-led forms are
distinct. Parentheses do not make indentation irrelevant outside their extent.
The production compiler's local `reaver` mode is implementation evidence, not
the 1.0 grammar.

**Word identifiers:** Restrict word identifiers to ASCII letters,
digits, and underscore matching `[A-Za-z_][A-Za-z0-9_]*` for 1.0 (identifiers
cannot start with a digit, so unquoted forms such as `0x1f` or `2d` are
rejected). Names are case-sensitive. Bare `_` is reserved for wildcards,
type-inference holes, and self-calls, and cannot name a declaration or record
field. Natural-number literals use canonical decimal spelling (`0` or
`[1-9][0-9]*`); reject non-canonical leading zeros such as `00` or `007`.
Unicode is allowed in literal text and documentation, subject to valid UTF-8
and the selected Rex literal rules, but not in word identifiers. This
introduces no Unicode identifier normalization or character-category rules.
Rune characters and qualified-path separators retain their separate grammatical
roles.

`snake_case` is a convention; hyphens are rune characters, not name characters.
Adjacent rune characters form one token, so adding or removing whitespace can
change a program's parse. `/` separates path components; `.` introduces field
or method syntax.

A rune with separated operands introduces an open form, sometimes called a
poem. Its horizontal position, child indentation, and continuation layout
determine its extent. A **body continuation** is the rest of the body consumed
by a form such as `=`, `^`, or `?`; the implementation calls it the *heir*.
It is not an implicit statement sequence.

```foil
+ count
  \ n=nat
  ^ nat
  ? (eq n 0)
    0
  | inc (_ (dec n))
```

This declares a function, checks its result against `nat`, and selects either
`0` or the recursive expression. The final expression is the result.

**Spaces-only syntax.** Use spaces for indentation and token separation.
Reject tab characters used as syntactic whitespace, even if the underlying Rex
lexer accepts them; editor tab-width settings must not affect Foil grouping.
Tabs that belong to literal text remain data and are preserved according to
the selected Rex literal form. Apply the restriction at the syntax boundary,
not as a blanket replacement or rejection of every tab byte in a source file.
This is a 1.0 language rule, not merely a formatting recommendation.

**Source encoding and line endings.** Source must be valid UTF-8;
reject invalid byte sequences rather than silently replacing them. Accept LF
and CRLF line endings, normalizing CRLF to LF before Rex parsing. Normalization
also applies to physical line breaks inside multiline text literals, so LF and
CRLF versions of the same source yield the same literal contents and grouping.
Do not normalize literal tabs away; the selected syntax/content distinction
for tabs remains unchanged.

Reference-parser integration and parity testing are implementation work under **D02**.

### Selected source style

Prefer explicit `|` application on single lines as well as in tall layout:

```foil
= text | render item
= packet | json/str | render item
| f (g a) b
```

When parentheses are needed to bound an operand, use plain `(f a b)`,
without a leading call rune, as with `(g a)` before `b` above. Constructor patterns, tuple syntax, and type grouping are not
function calls. The other selected equivalent call spellings remain valid;
they are retained in the equivalence probes rather than used as the default
specimen style.

Wide parenthesized forms stay on one line. Multiline collection literals use
tall `*`, including homogeneous rows; do not spread `[...]` across lines.
Nonempty single-line arrays, `row[T]` types, and `[T]` specialization keep
brackets. Empty rows use `row[T]/empty`; the literal `[]` is removed.
Use tall forms or named lazy intermediates for expressions that need several
lines. Within a continuation chain, consecutive runes share a margin; this also applies inside a let initializer:

```foil
= encoded
  | bat_concat
  | values.map
  \ value=_
  | encode value
```

Independent call-valued elements can instead step back one column per element,
so each is a separate child of the collection rather than the next call’s
operand. For example:

```foil
= dependencies=row[change_workbench/stamp]
  *
      | change_workbench/stamp_at ./z [state.self 'gov] state
     | change_workbench/stamp_at ./z [state.self 'lib] state
    | change_workbench/stamp_at ./x registration.adapter state
```

Use this backstep for short runs of consecutive call-valued elements, with
a maximum of four one-column backsteps. If a run would need more, use plain
parenthesized calls for the whole run, aligned at the collection’s child margin.
A following non-call element returns to the collection’s child margin, ending
the preceding call. Inline operands that still need grouping use plain wide
application, as in `(g a)` above.

A lambda argument followed by further arguments is indented one column beyond
the call margin. Its body may use inline tall runes; returning to the call
margin ends that lambda argument:

```foil
= context_bytes
  | goo_wire/optional[goo_wire/context]
   \ item=_ | wire_proto/message 17 | goo_wire/context_bytes item
  value.context
```

Here `value.context` is an argument to `goo_wire/optional`, outside the lambda.
A trailing lambda may still form an aligned continuation chain, as in the
preceding `values.map` example.

The initializer is indented under `=`; consecutive continuation runes inside it
remain aligned. When runes of different widths share a sibling or heir margin
(for example, 1-character `~`, `'`, `@`, `&`, `\`, `^` alongside 2-character
`~~`, `!!`, `|>`, `|<`), align them on their **right** edge so every rune in
the margin ends at the same column (matching `Rex.Tree2`'s right-anchored rune
column):

```foil
+ ordered_map
  ~ specialise
  ' Parameterized map core.
 !! k v cmp={\ k k ^ ordering}
  & ,/leaf ,/branch
 |>
    + leaf
      @
 |<
```

Arguments and nested branches retain the indentation needed for their
roles. Static path values use `'/foo/bar`, rather than arrays such as
`['foo 'bar]`. Dynamic paths still require expressions for their components.
These conventions govern the authored 1.0 specimens and their style checks.

**New-syntax-only parsing.** Foil 1.0 accepts only the selected new
syntax, with no automatic dialect detection or fallback to legacy parsing.
Reject plain `-` imports in favor of `-@`, `-*`, and `-~`; reject replaced forms
such as `#/` and `;/` anchors, bare `.name` constructors, `?>`, legacy generic
binders, and the old glued-return function-type syntax. Do not reinterpret a
rune according to an older allocation when its 1.0 meaning does not fit.
Previously removed executable pattern predicates and structural variants remain
rejected; the documentation doctest marker stays supported.

Where a retired form is recognizable, diagnostics should identify the replacement.
Any legacy parser, source converter, or compatibility preprocessing is outside
the 1.0 language contract and is not a required release deliverable. Generic Rex
recognition of a token/tree does not make that legacy Foil form accepted syntax.

### 2.2 Comments and documentation

A separated leading tick introduces slug/documentation text:

```foil
+ square
  ' Multiply a natural number by itself.
  ' ?= ((square 4) 16)
  \ n=nat
  ^ nat
  | mul n n
```

Declaration documentation is collected independently of value elaboration.
A documentation slug beginning `?=` carries a doctest for the tools. This
marker is retained in 1.0; executable `?=` and `!?=` predicates are removed.
Evaluation does not execute comments. Comment syntax follows the pinned Rex
profile, with the separated leading-tick Foil documentation form retained. No
new comment or escape syntax is added. Metadata encoding and the doctest
harness are tooling matters, not a standardized API catalogue.

### 2.3 Foil form reference

This is a form inventory after Rex grouping, not a flat precedence grammar.
`BODY` denotes a body continuation; `T` and `U` denote type expressions.

| Form | Meaning |
| --- | --- |
| `+ name BODY` | Declaration |
| `-@ '/path REV`, `-* '/path`, `-~ :/name` | Pinned absolute, floating absolute, floating relative import |
| `[at=prefix]` on an import | Prefix its full transitive namespace |
| `@ x=T y=U` / lone `@` (optional `\ r=_ BODY`) | Named record body / zero-field record, with optional boundary-checked invariant predicate (`{\ T ^ bool}`) |
| `& A B` | Sum body with at least one member |
| Plain type-expression body | Transparent alias |
| `! a` / `!! a` | Body-local / declaration-tree generic scope |
| `\ x=T BODY` | Lambda; `x=_` requests inference |
| `^ T BODY` | Type ascription |
| `(f a b)`, `f(a b)`, `f(a)(b)`, `\| f a b` | Equivalent curried application |
| `f[T]` | Complete explicit specialization |
| `{* T U}` / `(* a b)` | Tuple type / construction or constant pattern |
| `{* x=T y=U}` | Faced tuple binding pattern |
| `[a b]` / tall `*` at a row goal | Nonempty row literal / row construction |
| `row[T]/empty` | Explicitly typed empty row value; `[]` is rejected |
| `{\ T U ^ R}` | Function type |
| `recv.field` / `recv.method(a)` | Field or UFCS receiver-last method call |
| `recv..field` / `\| recv..fn a` | Direct generated record field access (bypasses UFCS) / call field-stored function |
| `? cond YES` followed by `NO` | Truthy conditional |
| `? value` with `> PAT BODY` arms | Ordered match |
| `> PAT&(guard)` | Guarded match-arm head |
| `> PAT value ELSE` followed by `BODY` | Introduction with fallback |
| `> PAT value` followed by `BODY` | Irrefutable local introduction |
| `< PAT value [MAPPER]` followed by `BODY` | Builtin `either`/`maybe` propagation (`MAPPER` for `either` only) |
| `= name value` / `= name=T value` / `= PAT value` followed by `BODY` | Sequential local binding (single or multi-binding pairs; irrefutable `PAT`) |
| `% x=T initial` followed by `BODY` | Loop |
| `(_ args...)` / `(_)` | Self call / self function |
| `\|>` / `\|<` | Open / close a declaration's core body |
| `(#f a b)` / `\| #f a b` / `#f(a b)` | Saturated reverse-argument call (`##` is rejected) |
| `./tag` / `\| ./tag args` | Expected-type-directed constructor |
| `{./tag field=T}` / `(./tag constant)` | Constructor binding / constant pattern |
| `;expr` / `; expr` followed by `BODY` | Shallow demand / demand before continuation |
| `~ strict,specialise` / `~~ lazy` | Local / inherited or file directive |
| `(^ expression)` | Static, non-evaluating type reflection |

## 3 Modules and names

### 3.1 Declarations

All declarations use `+`, whether they define a value, function, type, or
namespace. A type body uses `@ foo=bar baz=qux`; `@` does not replace `+`.
A module contains imports and declarations. A filename chooses a loader unit;
it does not automatically prefix its declarations. Nested declarations extend
the enclosing path. A bodiless declaration introduces a namespace without a
value or type at its root. Ordinary namespaces may be reopened to add
members; cores are closed and cannot be reopened.

```foil
+ point
  @ x=nat y=nat
  + total
    \ p=point
    ^ nat
    | add p.x p.y
```

This creates `point` and `point/total`. A declaration body may define a type,
function, or value. A non-function value is referenced by its name. It does
not become a zero-argument function merely because it is declared at top level.

**Declaration-value evaluation.** Evaluate non-function declaration values to
PLAN normal form at compile time, including values declared inside cores.
An unused declaration is not exempt. For generic values, perform this evaluation
when their compile-time specialization arguments are available; the rule does
not demand enumeration of all possible specializations. Use the established
acyclic dependency order. Selection uses the compiled value rather than rerunning
its initializer at runtime. After normalizing a non-function declaration value
to PLAN normal form, validate every reachable nominal record value whose type
declares a record invariant (section 6.1) bottom-up against its invariant
predicate. Failure to produce the required value or satisfy an invariant
prevents that compilation/publication from succeeding; gas and resource-limit
policy remain deferred. Local `=` bindings retain their strict/lazy rules.
Normalizing a function value does not invoke its body on hypothetical arguments.

Two source declarations defining the same path within one module are an error.
Reopening an ordinary namespace with distinct child paths is allowed. This
does not permit adding selectors to an existing core. Names and signatures
are established before bodies elaborate, permitting forward references and
annotated mutually recursive top-level functions. Recursive function signatures
must be explicit or trivially determined by context as specified in section 7.
This does not permit recursive local `=` bindings or general inference through
unannotated recursive cycles.

### 3.2 Imports and visibility

**Import modes.** Foil 1.0 has three revision-selection
modes: pinned revision at an absolute namespace path, floating revision at an
absolute namespace path, and floating relative path. Relative floating imports
must support files published together as one unit. Manifest-supplied parametric
module imports are explicitly deferred. This extends revision selection without
changing the selected transitive visibility, ordered overlay, prefixing, or
shadowing rules.

**Import forms and resolution.**

| Mode | Source example | Selection |
| --- | --- | --- |
| Pinned absolute | `-@ '/lib/text 42` | Exactly module publication revision 42 at the absolute path |
| Floating absolute | `-* '/lib/text` | The current revision at the absolute path in the compilation's namespace snapshot |
| Floating relative | `-~ :/text`, `-~ :/sub/text` | Resolve the `:/`-anchored sibling path (single or multi-segment; `,/` is rejected) from the importing file's publication path; select the current publication-unit target first, otherwise the snapshot target |

For a file published at `/app/main`, `-~ :/text` targets `/app/text`. All floating
selection happens at compilation, not during execution. Use one consistent
namespace snapshot for the compilation. Relative selection prefers a target
being compiled in the same publication unit; when absent there, use the same
namespace snapshot as floating absolute imports. This supports files compiled
and published together as one unit. Absolute floating imports use the snapshot,
not the relative-import publication-unit preference.

Compiled artifacts retain the exact dependency revisions selected. Already
published artifacts do not follow later namespace updates at runtime or get
silently republished because an imported path changes. Imported publication
revisions are distinct from per-type schema versions: a newer module publication
may expose unchanged type identities. Existing transitive visibility, ordered
overlays, and `[at=prefix]` behavior apply to all three forms. Manifest-supplied
parametric imports remain deferred.

**Atomic publication units.** Compile and validate every file in a
publication unit against the unit and its consistent namespace snapshot. Prepare
type versions and internal references together, then publish all resulting
bindings in one atomic commit. If any file fails, publish none of the unit.
Readers must not observe a partially published unit.

Version assignments are provisional until commit. Failed attempts consume no
type versions and do not advance existing type bindings or their stored schemas.
A subsequent attempt derives versions from its supplied namespace snapshot,
not from numbers tentatively assigned by a failed compilation or publication.
This includes coordinated version assignments for recursive type groups.

**Fixed compilation view.** The namespace snapshot visible to the
compiler is fixed, with child publication being the intended exception. Do not
model publication as racing with concurrent replacement of the compiler's
snapshot. Publishing the unit's children does not invalidate its compilation view. Preserve
atomic publication and the rule that failed attempts consume no type versions.

**Revision coexistence.** Different revisions of the same module may
coexist in one compilation, including when selected through different transitive
dependency paths. Each imported artifact retains its exact resolved dependencies
and definition/type identities. Do not automatically upgrade, unify, or rebind
one revision to another. Prefixes may expose both revisions directly; visible-name
collisions still follow the selected top-to-bottom import overlays, own-declaration
priority, and lexical shadowing rules. Import precedence changes which binding
is visible, not the dependencies captured by an already compiled artifact.

Repeated imports of the same artifact do not freshen its identities. Different
module revisions may still expose the same type identity when that type's schema
and assigned version are unchanged; module revision difference alone does not
force a nominal type difference.

Imports resolve before bodies elaborate, regardless of their textual position.
Missing modules and import cycles are errors. Repeated imports and diamond
dependencies do not create new nominal identities.

Retain transitive imports. If A imports B and B imports
C, C's visible names can reach A through B. Read each module's imports from
top to bottom: later imports override earlier imports wherever they introduce
the same visible name. Imported name sets include their transitive bindings,
so this is an ordered overlay rule, not just a source-order tie breaker after
shortest-distance ranking. Resolve an imported module's own import environment
by the same rule before applying its visible bindings at the importing site.

For example, if an earlier import provides `parse` directly and a later import
provides another `parse` through one of its dependencies, the later import's
binding wins. Names not supplied by a later import retain their earlier binding.
Explicit local bindings still shadow imported names normally, and prefixes can expose
both alternatives under different names. Import selection does not merge
nominal identities; repeated/diamond imports do not create fresh types.

**Own-declaration priority:** the current module's own declarations
override imported bindings of the same visible name, regardless of source
position. The top-to-bottom override rule orders imports against other imports;
a later import does not replace an own declaration. Function parameters and
local bindings retain normal lexical shadowing. A prefixed import can keep
the imported alternative available under a different name. This does not
permit duplicate own declarations or generated-name collisions.

**Builtin priority:** builtins are shadowable and have the lowest
lookup priority. From highest to lowest: lexical bindings and parameters,
the module's own declarations, imported bindings (later imports win), then
builtins. A user binding named `add` or `not` resolves normally and must not
receive builtin-specific lowering or optimization merely because of its name.
Such treatment must use the resolved builtin identity; an alias that still
resolves to that builtin retains its identity.

Import shadowing does not relax generated-name collision checks when defining
a module or core. Implementation evidence includes the
[visibility tests](src/reaver/foil-new-env-visibility-tests.rvr).

**Prefix scope:** `[at=prefix]` prefixes the full resolved transitive
namespace of the imported module. First resolve that module's imports with
the selected top-to-bottom override rule; then prefix all resulting imported
names before applying them to the importing scope. No unprefixed names leak
from that import, whether directly owned or inherited through dependencies.

For example, `-* '/toolkit [at=t]` exposes a visible dependency name `parse` as
`t/parse`, not bare `parse`. Names independently supplied by other imports or
local declarations are unaffected. The prefix changes lookup spelling, not
the imported definition's identity or the environment in which its body was
defined. Imports are allowed at module top level only; reject nested imports
inside `+` declarations or `|>` cores (use `[at=prefix]` on a top-level import
to mount an import under a nested namespace prefix). Prefixes are local to the
importing module.

`[order=...]` is not part of the import syntax. Historical loader annotations
and compatibility preprocessing are outside the language contract.

### 3.3 Local and anchored references

Bare names use ordinary name resolution only. Lexical
locals take precedence over global references, and in-scope constant parameters
are available by name. If no ordinary binding, parameter, or visible global
resolves a bare name, report an undefined-variable error. Do not search fields
of in-scope records or rows as a fallback, even when only one field matches.

Access fields explicitly as `record.field`, or use a destructuring pattern
that explicitly introduces the desired binding. Explicitly bound pattern
variables are ordinary locals. The baseline's `local-face-reference` fallback
in [the elaborator](src/reaver/foil-new-elab.rvr) is excluded from 1.0; hidden
row or match bindings must not implicitly inject field names into scope.

`:/name` anchors a reference at the parent of the current
declaration; `,/name` anchors it at the current declaration. For
example, inside `tree/walk`, `:/step` denotes `tree/step` and `,/step` denotes
`tree/walk/step`. Legacy `;/name` and `#/name` spellings are rejected. Neither anchor searches ancestors if
the exact target is missing. They work in values, types, and specializations.
An imported function retains its defining anchors. Within a specialized core,
`:/member` retains that core specialization. Explicit brackets on the sibling,
as in `:/member[T]`, supply only member-specific parameters; they do not
replace the enclosing core arguments. At the module root, both
anchor forms refer to that root.

Compiler namespaces `/ty-ap` and `/ty-var` are reserved. Internal storage keys
are not a public source namespace or a nominal-identity format.

### 3.4 Cores

`|>` must appear directly inside a `+` declaration—either as the sole body of
a pure core namespace (such as `parity` below) or immediately following the
owning declaration's own body (`@` record, `&` sum, transparent alias,
function, or value) to wrap its child declarations in a closed mutually
recursive **core**. The owning declaration, its generated helpers, and all
declarations directly inside `|> ... |<` form one mutually recursive core unit
at the owning declaration's namespace path. Declarations inside `|> ... |<`
still use `+`; their names live beneath that path as public selectors on the
core. `|<` closes the core. Do not mix loose `+` child declarations outside
`|> ... |<` on the same owning declaration. A standalone `|>` group between
sibling declarations is not a target-language form.

```foil
+ parity
  |>
    + even
      \ n=nat
      ^ nat
      ? n | :/odd | dec n
      1
    + odd
      \ n=nat
      ^ nat
      ? n | :/even | dec n
      0
  |<
```

Here `parity` names the core, and `parity/even` and `parity/odd` name its
selectors. Inside `parity/even`, `:/odd` names the sibling selector
`parity/odd`. The core's owning declaration supplies the namespace boundary;
the delimiters do not introduce an additional anonymous path segment.

Members can mutually recurse and be optimized as one compilation unit.
Core parameters are compile-time only in 1.0, bound with unparenthesized `!!`
on the owning declaration. Runtime-parameterized cores and runtime captures
are outside this release. Members share the owning core specialization. Types
declared within different specializations of that core are distinct, even
when their fields have the same types. A parameter unused by a particular
member must not be pruned from the identity of its owning core specialization.
Repeated specialization of the same core definition with the same arguments
gives the same member types, regardless of reference site or import alias.
Specialization does not generate fresh type identity on each occurrence.

**Argument equality:** compare compile-time values, not source spelling.
Type arguments compare by resolved type identity, so transparent aliases of the
same type count as equal. Data arguments compare as typed values; separately
constructed equal copies count as equal. Function arguments compare by code
identity and their constant captured environments, comparing captured values
by these same rules. Two references to the same comparator with equal captures
therefore count as equal; separately defined comparators are not identified
merely because they compute the same results. This is not behavioral function
equivalence. The function's code and captured environment must be known constant.
Determine specialization identity before optional specialization optimizations;
turning `specialise` on or off must not change member type identity. The concrete
canonical representation and identity encoding remain implementation work.

Runtime type checks and reflection must distinguish different specializations
and recognize repeated equal specializations as the same member types. The
selected implementation direction records a specialization overlay in the
branded application. Concrete encoding and persistence are implementation/runtime matters; the
observable identity rules above are fixed by this contract.
This does not make an alias of an external type into a fresh declared type.

**Selector spelling:** core arguments precede the slash; arguments
for parameters introduced by the selected member follow that member:

```foil
ordered[nat comparator]/item
ordered[nat comparator]/insert
ordered[nat comparator]/map[str]
```

The last form specializes `ordered` with `nat` and `comparator`, then selects
`map` and supplies its own `str` argument. It does not rebind the core parameters.
Inside a member, `:/insert` resolves to the sibling in the same core
specialization. `:/map[str]` retains the core arguments and supplies only the
member argument. These are notation examples, not additional builtin APIs.

**External specialization:** external selection from a parameterized
core requires explicit core arguments. Do not infer them from the selected
member's call arguments or expected result type. For example, use
`collection[nat]/insert` rather than asking a call to `collection/insert` to
infer the core's type argument. Sibling references such as `:/insert` retain
the current specialization without repeating its arguments. The selected
member's own type parameters can still use ordinary-call inference. Nested
external selection supplies the required core arguments at each level, as in
`outer[A]/inner[B]/member`.

**Enclosing-core prefix:** lexically inside a parameterized core `C`—including
inside its own body, nested types, methods, and nested cores—bare `C` denotes
the currently enclosing specialization of `C` (the owning type in type position,
or the owning record constructor/value/function in value position when `C` has
its own body), and bare `C/member` without brackets selects `member` from that
enclosing specialization without repeating its arguments. Selecting a
*different* specialization of `C` from inside `C` still supplies explicit
brackets (`C[...]` or `C[...]/member`), and external selection outside `C`
still requires explicit core arguments.

**Transparent core-specialization aliases:** a declaration whose body is a
specialized core path (such as `+ user_map ordered_map[str user cmp_str 1]` or,
inside a core, `+ right_map ordered_map[k w cmp domain_tag]`) defines a
compile-time transparent alias to that core specialization. When the aliased
core has its own owning body (such as a record or sum), the alias transparently
aliases both that owning type/binding and its child core namespace (for
example, `right_root=:/right_map` and `:/right_map/empty`). Selecting through
the alias preserves all nominal member identities without creating a runtime
whole-core value, freshening types, or reopening the aliased core. Core aliases
obey the same acyclic alias rules as transparent type aliases (section 6.3).

**Revisit after implementation:** requiring explicit external core arguments is
the current 1.0 design choice. Reassess its usability and possible inference
once the implementation is finished; this note does not presently permit
omitting required core arguments.

**Member values:** individual value and function members may be
passed, stored, and returned according to their ordinary types. An extracted
function such as `ordered[nat comparator]/insert` retains its owning core
specialization and recursive environment, including when called as a callback
outside the core. Its sibling references still resolve within that same core
specialization; selection does not require passing the core as an extra source
argument.

Whole-core runtime values are deferred beyond 1.0. A core name or specialization
may be used for namespace/member selection (and, when the owning declaration
has its own `@`/`&`/function/value body, carries that owning declaration's
ordinary type or value/constructor binding), but a core namespace cannot itself
be passed as a runtime argument, stored in a record, or returned as a value.
This also applies to nested cores. Selecting a type member remains a type
operation; this decision does not introduce runtime-dependent type selection.
The compiler may use an internal core representation to support member functions.

**Membership:** cores are closed in 1.0. The owning declaration (including any
generated helpers on its own `@` or `&` body) together with the declarations
directly between `|>` and `|<` fixes membership as one closed core unit;
recursion between the owning declaration and its `|> ... |<` children is
intra-core recursion rather than cross-core recursion. Later declarations,
whether in the same source or elsewhere, cannot reopen the core or add
selectors, and loose `+` child declarations may not be mixed alongside
`|> ... |<` on the same declaration. A change to membership requires a change
to the core definition. External functions may still consume its types and call
its public selectors without becoming members. Ordinary namespace reopening is
unaffected.

**Core declaration-order independence.** All members of a core
are visible throughout its owning body regardless of declaration order. Types,
functions, and acyclic value definitions may reference later members. Establish
member names before checking bodies, and infer nonrecursive definitions in
dependency order rather than requiring source-order dependencies. Recursive
functions retain the selected explicit-signature requirements and contextual
exceptions; forward visibility does not authorize inference through a recursive
cycle.

Recursive value initialization and recursive cycles across core boundaries
remain errors. Local `=` bindings remain sequential and do not gain forward or
recursive scope. Closed membership, namespace lookup, generic-binder scope,
import precedence, and directive scope remain unchanged. Declaration-order
independence governs member visibility and type checking; it does not introduce
a new runtime evaluation order or override selected demand rules.

**Nesting:** a core may contain nested core declarations. Each nested
core is a separate closed unit, inherits the outer `!!` parameter scope, and
may introduce its own compile-time parameters. Selection composes as
`outer[A]/inner[B]/member[C]`. Within `inner`, `:/member` names a sibling
there and retains both the enclosing outer specialization and the current
inner specialization.

Recursive cycles across core boundaries are excluded from 1.0. Mutual
recursion is confined to declarations owned by the same core; a cycle through
an outer and inner core, or between sibling cores, is rejected. One-way
dependencies across cores are permitted. Containment alone is not recursion.
For example, a call from `outer/f` to `outer/inner/g` is permitted, but a
recursive return dependency from `outer/inner/g` to `outer/f` is not.

**Value initialization:** recursive initialization of ordinary values
is excluded from 1.0, including potentially productive cyclic lazy data.
Value-initialization dependencies must be acyclic. A core does not grant an
exception to this rule. The following core is rejected:

```foil
+ invalid
  |>
    + x
      | add :/y 1
    + y
      | add :/x 1
  |<
```

A value may be computed by calling a recursive function; that alone is not
recursive value initialization. The prohibited case is a static initialization
dependency cycle passing through any value declaration, including a value
depending on itself directly (`x -> x`), through other values (`x -> y -> x`),
or transitively through functions it calls (`x -> f -> x` where `f` references
`x`). Build the static dependency graph by following value and function
references through function bodies, and reject any strongly connected component
that contains a non-function value declaration (while permitting a value to
call a recursive function whose strongly connected component contains no value
declarations). Recursive functions and supported recursive type definitions
remain separate from this exclusion. This static rule requires neither treating
every call to a recursive function as a cyclic initializer nor deciding
arbitrary program termination.

**Visibility:** all core members are public selectors in 1.0. There
are no private core declarations or selective core export lists. Optimizations
must preserve every exposed selector's behavior, including members unused by
other members. Ordinary local bindings do not become core selectors. This
choice does not change import lookup or grant namespace access across runtime
authority boundaries.

Core typing, selectors, imports, directives, and publication follow the rules
in this specification. Internal representation, dependency analysis, and joint
optimization are implementation work; no particular optimization is required.
Expression `|>` pipelines are rejected. The baseline's shared member-row
lowering is supporting machinery, not proof of named-core conformance.

## 4 Values and literal forms

### 4.1 Naturals and truth

**Literal defaults:** Without an expected type, infer `str` for a
string literal such as `"hello"`, `sym` for a symbol literal such as `'hello`,
the singleton natural constant type for a natural literal such as `42`, and
`path` (the transparent alias of `row[iota]`) for a path literal such as
`'/foo/bar`. Natural singleton types widen to `nat` when required by typing or
joins, and also when inferred for a generic type parameter (section 11), an
unconstrained row literal element (section 5.3), or anywhere inside an inferred
`%` loop parameter initializer (section 10); singleton types are preserved when
explicitly requested by an annotation or expected constant type. An unconstrained
string must not default to the singleton natural type of its packed payload.
These defaults do not override selected expected-type-directed construction or
permit implicit conversion of existing values. Other aura-literal codec rules
and deferred aura validation remain separate.

`nat` denotes unbounded nonnegative integers within the host's resource limits.
`uint` unfolds transparently to unrefined `nat` and does not imply a fixed
machine width.

**Boolean type (`bool`):** `bool` is a distinct built-in type that does not
unfold to `nat` and is strictly disjoint from `nat` and aura refinements such
as `nat/f` (neither `bool -> nat` nor `nat -> bool` is implicit). Its exact
values are `./false` (runtime natural `0`) and `./true` (runtime natural `1`).
`./false` and `./true` are built-in `bool` literals usable without an expected
sum context and valid patterns on a `bool` scrutinee, where `> ./true` and
`> ./false` together exhaust `bool` without a fallback (`./true` and `./false`
are not `nat` patterns). `bool` has its own canonical type descriptor (so
`maybe[bool]` and `maybe[nat]` are distinct), and typed projection validates a
`bool` value as a natural equal to `0` or `1`. Conditions (`? condition` and
match guards) accept either `bool` or `nat` (including aura refinements that
widen to `nat`), treating `./false` and `0` as false and `./true` and nonzero
values as true. The selected constructor spelling is always `./name`, including
`./none`. Bare `.name` is rejected.

Natural literals, including `0`, initially carry constant types; inference and
joins can widen them to `nat`. An ascription such as `^ nat` requests the general
type.

Arithmetic operations are supplied by the builtin environment. Their API inventory and runtime exceptional cases are not standardized by
Foil 1.0; conformance tests document the environment they use. No signed arithmetic or floating-point
semantics follow merely from the existence of an aura tag.

### 4.2 Auras and tagged values

**Expected-type-directed literals:** Retain literal elaboration using
the expected type. For example, `= label=str "hello"` produces a packed text
atom, while `= segment=iota "hello"` constructs the corresponding text iota
using its selected fixed nominal brand. An expected type may guide literal
construction; an already elaborated value does not silently change representation.
Converting an existing `str` (or another atom value) into an iota requires an
explicit constructor or conversion function. This does not settle deferred
aura validation. Literal defaults are specified in section 4.1. Related questions
about avoiding repeated brands in recursive types are deferred under **D16**.

An aura is a type-level interpretation of a natural-number payload.
`nat/AURA` denotes a refined natural. The recognized aura names are
`dm dr ds f r rd rs s ta ts tu u w x`. `sym` aliases `nat/ts`; `str` aliases
`nat/tu`. Refined naturals flow to `nat`; plain naturals do not implicitly flow
to a refinement. Different aura refinements do not implicitly cross-flow.

`iota` is a sum carrying both the aura tag and a natural payload. A quoted
literal is goal-directed: with an expected `iota` type it constructs that tagged
value; otherwise it normally produces a bare payload with an aura-refined type.
An already elaborated atom is not automatically boxed into `iota`.

The complete canonical non-floating codec inventory is part of the selected
[Rex/literal profile](note/foil-1.0-rex-literal-profile.md). In addition to ordinary
naturals and text forms, it includes:

| Source | Interpretation |
| --- | --- |
| `'name` | Symbol aura `ts`; tagged when checked as `iota` |
| `'31` | Decimal aura `u` |
| `'0x1f` | Hexadecimal aura `x`, canonical lowercase hex |
| `'0wQQ` | Binary aura `w`, unpadded base64url |
| `'0s5`, `'0s-5` | Zigzag-encoded signed payload, aura `s` |
| `'$text` | Printable non-space ASCII aura `ta` in value position |
| `'$!aGk` | Encoded text aura `tu` |
| `'0.y`, `'0.n` | Aura `f`, payloads `1` and `0` |
| `'@...`, `'@@...` calendar forms | Timestamp codecs `dm` and `ds` |
| `'@h1.m30`, `'@ms250` | Duration codec `dr` |
| `'#3` in the codec/path grammar | Existing `r` path-arity marker |
| `'/foo/bar`, `'/` | Path and empty path |

Detailed lexical validation and canonical rendering follow the baseline kernel
codec identified by the profile, with the selected `f` polarity override.
Reject malformed/reserved codec spellings and deprecated percent text aliases
(`'%text`, `'%!BASE64URL`); use the canonical dollar forms. This does not remove
the `%` loop rune. Codec acceptance does not establish runtime aura validation.

**`f` polarity:** Align `f` literals with Foil truth: `'0.y` has
payload 1 and `'0.n` has payload 0. Their bare aura-refined payloads therefore
agree with `./true` and `./false` in conditions; no inverted truth convention or
implicit polarity conversion remains. When an expected `iota` causes tagged
construction, retain the `f` case's nominal brand with that same selected
payload. This does not unwrap an iota implicitly or erase the distinction
between aura-refined atoms and tagged iotas. Codec parsing and rendering must
agree on the new polarity. The old zero-for-yes encoding is baseline only;
the selected system breach requires no legacy-data migration. General aura
validation remains deferred.

**Deferred floating-point literals.** Floating-point literal codecs are outside
Foil 1.0. Reject unsupported `0fs...` and `0fd...` spellings with a clear diagnostic.
Retain the `rs` and `rd` aura types and their selected fixed-brand iota cases;
those types do not imply available literal codecs or floating-point arithmetic.
Do not remove their registry assignments. This exclusion is separate from the
deferred general aura-validation question.
Temporal and path-segment codec details are incorporated through the versioned
[Rex/literal profile](note/foil-1.0-rex-literal-profile.md); they do not require
calendar or duration arithmetic APIs.

### 4.3 Text and paths

`"text"` is a cord literal backed by a little-endian packed natural. At a
`str` goal it has the text aura; at an `iota` goal it constructs a text-tagged
value. **Default:** without an expected type it infers `str`, retaining
its text interpretation. The baseline instead synthesizes a constant payload
type for an unconstrained cord; that behavior must change. Text operations in
the current library count byte offsets. The packed atom representation by itself supplies no UTF-8 validity check;
the runtime aura-validation policy remains deferred under section 6.5. An atom has no independent byte length, so trailing
zero bytes cannot be preserved by the packed value alone.

**Reference-Rex text forms:** Accept tape, span, and page string forms
in addition to ordinary quoted cords. Use the Haskell/reference Rex rules for
their contents and layout. All are text literals: without an expected type they
infer `str`; at an expected `iota` type they construct the text iota using its
fixed nominal brand. Apply the same expected-type-directed literal rules as for
ordinary quoted strings.

Keep backslashes literal according to the reference syntax; do not introduce
C-style escape processing or reinterpret `\n`/`\"` as escapes. In particular,
this does not add escaped double quotes to ordinary cord syntax. Adding Foil
elaboration for these already recognized Rex forms does not select a different
Rex grammar or change packed-text representation. Existing restrictions on
conversion of already elaborated values remain unchanged.

**Implementation gap:** current Foil elaboration rejects tape, span, and page
nodes even though Rex recognizes them. Implement their selected text-literal
elaboration before claiming 1.0 conformance.

`'/foo/bar` constructs a row of `iota` path segments. `'/` is the empty path;
write `('/)` in argument positions where grouping is necessary. The library's
`path` is an alias for `row[iota]`. A bare `'foo` is a symbol literal, not a
one-segment path. `'$name` in a **type** position denotes a constant symbol
type; it must not be confused with its value-position aura spelling.

## 5 Types and compatibility

### 5.1 Type forms

The core type vocabulary includes naturals and their auras, constant types,
fixed rows, homogeneous arrays, functions, pins, sums, named references, generic
applications, `pail`, and `any`. The checker uses an internal bottom type for
known non-returning expressions, including builtin `error`. There is no source
spelling for bottom in 1.0.

**Internal bottom:** Type known non-returning expressions, including
the builtin `error`, with the compiler's internal bottom type. Such an expression
is compatible with any expected result type and contributes no returning
alternative when inferring a branch result. A returning branch determines the
result type when the other branch has bottom type. If every branch is bottom,
the expression remains internally bottom and may check against any expected
result type.

Foil 1.0 has no source spelling for bottom (including no new `never` type).
This changes typing, not runtime failure behavior: it adds neither exception
catching nor a failure value, and does not require proving arbitrary programs
non-returning. Identify the builtin by resolved identity rather than a shadowable
name. Existing recursive-signature annotation requirements remain unchanged;
an annotated function can have a bottom-typed body without introducing a
source-level bottom annotation.

| Type form | Meaning |
| --- | --- |
| `nat`, `uint`, `str`, `sym` | Natural scalar types described above (`uint` unfolds to `nat`) |
| `bool` | Distinct built-in boolean type (`./false` = `0`, `./true` = `1`); disjoint from `nat` |
| `nat/ts` | Aura refinement |
| `unit` | Fixed-brand named zero-field record (`0x1000E`), distinct from `{*}` |
| `{*}` | Empty tuple type; `(*)` constructs or matches the empty tuple value |
| `{* T}` | One-element tuple type, distinct from `T`; no automatic wrapping or unwrapping |
| `{* T U}` | Two-element tuple type; braces distinguish it from a tuple value |
| `{* x=T y=U}` | Faced tuple type pattern, binding `x` and `y` in pattern position |
| `row[T]` | Homogeneous array of arbitrary length |
| `{\ T U ^ R}` | Two-argument function returning `R` |
| `pin[T]` | Pinned value with element type `T` |
| `box[T]` | Generic type application |
| `maybe[T]` | `some` or `none` |
| `either[E T]` | `err` or `ok`, error type first |
| `list[T]` | `cons` or `nil` |
| `pail` | Open record carrier described in section 6 |
| `any` | Runtime-checked extraction via `any/to_pin`, `any/to_nat`, and `any/to_pail` |

Function types keep arguments and result inside the
braces, separated by mandatory `^`: `{\ nat nat ^ nat}`. A function returning
a function is written `{\ nat str ^ {\ bool ^ either[str row[{* nat str}]]}}`.
The implementation baseline attaches the result after the closing brace:
`{\ nat nat}nat`; that legacy form is rejected in 1.0.
**Function-type convention.** Strictness is not part of a function's
type. Strict and lazy functions with the same argument and result types share
the same function type, such as `{\ nat ^ nat}`; compatibility and canonical
type descriptors do not distinguish them by calling convention. The convention
belongs to the function value and is preserved through passing, returning,
storing, and partial application, including callbacks and extracted core members.
A type annotation or assignment does not change the callee's convention or
insert a conversion between conventions. Calls through function values obey
the same argument and result demand rules as direct calls. This does not make
strict and lazy function values equal or permit optimizations to change demand.

Faces such as `x=T` attach names to types. `=T` is an autonamed face;
for a path-shaped type, the parser derives its name from the first segment.

### 5.2 Static compatibility

Static compatibility has these rules:

- Aliases unfold transparently. Equal nominal references are compatible.
  Otherwise the checker compares their unfolded forms, preserving record
  constructor identity.
- A constant natural flows to unrefined `nat`. Aura refinements widen to
  unrefined `nat`, not to a different aura. `bool` is strictly disjoint from
  `nat` and aura refinements (including `nat/f`); neither flows implicitly to
  the other.
- Anonymous tuples require equal arities and compatible components position
  by position. Nominal records require the same nominal constructor identity,
  including specialization; branded generic types remain invariant. Faces do
  not change assignability. There is no width subtyping that discards fields.
- An anonymous fixed row flows to `row[T]` if every field flows to `T`.
  The reverse does not establish an array's length.
- Array elements and pinned contents are covariant.
- Function arities must match; arguments are contravariant and results are
  covariant. Multi-argument function types such as `{\ A B ^ C}` and nested
  curried function types such as `{\ A ^ {\ B ^ C}}` have different arities and
  are distinct, incompatible types.
- A member flows to a sum containing a compatible option. A sum flows to a
  target when all its options do (including flowing into `pail`, since every
  valid sum option is a concrete nominal record).
- Recursive types are compared coinductively: revisiting the same pair closes
  that comparison rather than unfolding forever.

These rules do not promise unrestricted inference. The dynamic boundary below
permits entry into `any`, not unchecked extraction. Sections 5.3, 6.4, and 11
specify inference and nominal restrictions. The
[current type kernel](src/reaver/foil-new-types.rvr) is implementation evidence.

**Function subtyping.** Retain ordinary function subtyping with
matching arities: parameter types are contravariant and result types covariant.
A function may accept broader inputs and return narrower outputs than the
expected function type requires. For each parameter, the expected input type
must be compatible with the supplied function's parameter type; the supplied
result type must be compatible with the expected result type.

For example, `{\ any ^ nat}` is usable where `{\ nat ^ any}` is expected;
the reverse is rejected. Apply ordinary compatibility recursively, including
alias resolution and the selected nominal and branded-generic restrictions.
This selects assignability, not equality of those function types or values.
Subtyping adds no runtime type checks and does not change the function value's
callee convention or explicit strict-parameter behavior. Function types continue
to omit strictness; deferred runtime validation of function values is unchanged.

### 5.3 Expected types and joins

Annotations, function arguments, record fields, and result types provide
expected types. Relative member construction (`./name`) requires an expected
type context and resolves constructors or static member values of that expected
type (such as `./some`, `./none`, `./nil` for `list[T]`, `./empty` for `row[T]`
or a type declaring `empty`, and `./leaf` for a sum). When inference is
insufficient, the compiler must reject the program or request an annotation
rather than silently select an arbitrary member.

**Branch result inference.** When branches have no expected result
type, use the limited join rules: choose a compatible wider branch type when
available; widen differing natural constants, such as `0` and `1`, to `nat`;
otherwise infer a sum only when its distinct alternatives are concrete nominal
record types (pails) distinguishable by their nominal runtime identities. Apply the selected sum membership, alias-resolution, duplicate,
and specialization-identity rules. If these rules do not determine a result
type, require an annotation; do not invent `any` as an inference fallback.
This is not a promise of a general least-upper-bound algorithm.

The selected internal-bottom rule still applies: a non-returning branch adds
no returning alternative, and all-bottom branches remain bottom. If an expected
result type is supplied, check the branches against it using ordinary compatibility
and expected-type-directed elaboration. Explicitly expecting `any`, or using an
already-typed `any` branch as a compatible wider branch type, remains allowed;
that is distinct from silently defaulting failed inference to `any`.

**Nonempty row literal inference.** Nonempty bracket literals are
homogeneous rows. With an expected `row[T]`, check every element against `T`
using ordinary compatibility and expected-type-directed elaboration. Otherwise,
combine element types using the selected branch join rules, widening any
remaining natural singleton element type to `nat`, and infer `row[T]` from the
resulting element type. For example, `[1]`, `[1 1]`, and `[1 2]` all infer
`row[nat]`.
If those rules cannot determine an element type, require an annotation; do not
silently fall back to `row[any]`. An explicitly expected `row[any]` remains valid,
as does an element join that legitimately yields an already-present `any` type.

This supersedes the implementation baseline's positional type synthesis for
unconstrained bracket literals. Tuple construction with `*` preserves individual
element types without a row context; when an expected `row[T]` selects row
construction, check its elements against `T`. The empty bracket literal remains
removed in favor of `row[T]/empty`. These are typing rules and introduce no
additional element forcing or changes to explicit-demand behavior.

**Empty rows.** Remove the empty row literal `[]` from Foil 1.0.
Use the explicitly specialized value `row[T]/empty` (for example,
`row[nat]/empty`, which has type `row[nat]` and needs no call arguments), or
`./empty` when an expected `row[T]` type is supplied by context.
Reject `[]` even when an expected row type is available; diagnostics should
point to `row[T]/empty` or `./empty`. Nonempty bracket row literals and generic argument brackets remain supported.
The empty tuple `(*)` with type `{*}` is unchanged and remains distinct from
an empty homogeneous row.

`^ T BODY` checks the body against `T`. It is not a general runtime conversion.
Existing values require explicit conversion when changing representation; an
ascription does not perform formatting or boxing. Historical unchecked aura
casts do not settle the explicitly deferred runtime aura-validation policy.

### 5.4 The dynamic boundary

Extract from `any` by inspecting the actual runtime value
through `any/to_pin`, `any/to_nat`, and `any/to_pail`. The current unchecked
compatibility escape hatch is not retained. General function-type checking is
deferred; this does not introduce arbitrary `any/as[T]` or function contracts.

`any/to_nat` checks for a natural value. `any/to_pin` checks for a pin without
claiming a type for its contents or a function signature. The `any` to `pail` boundary is deferred under A01: the intended design reads
the whole namespace through an injected runtime syscall, obtains the pail's type
from its identity, and validates the value on entry. The earlier shallow,
brand-only `any/to_pail` contract is superseded by that direction. Its detailed
validation and demand rules are not settled here. Valid nominal brands,
including specialization overlays, remain required (section 6.5). These are checked
extractions, not numeric parsing, pin construction, or arbitrary record coercion.

**Signatures:**

| Operation | Type |
| --- | --- |
| `any/to_nat` | `{\ any ^ maybe[nat]}` |
| `any/to_pin` | `{\ any ^ maybe[pin[any]]}` |
| `any/to_pail` | `{\ any ^ maybe[pail]}` |

`any/to_nat` and `any/to_pin` return `./some` on a category match and `./none`
on a category mismatch. `any/to_pail` retains its maybe result, with the complete
entry-validation outcome deferred under A01. Pin extraction leaves the contents typed as
`any`. The results can be consumed with builtin `maybe` propagation via `<`.
Category mismatch is recoverable; it does not imply that evaluation errors or
nontermination are converted into `./none`.

**Category-check demand:** `any/to_nat` evaluates only enough to identify a
natural; `any/to_pin` checks for a pin without forcing its contents. These two
operations do not demand the entire value to NF. Evaluation errors propagate
rather than becoming `./none`; category mismatch produces `./none`. They run
when demanded under the selected strict/lazy rules. The result signatures above
remain selected, but the demand and validation contract for `any/to_pail` is
now deferred with the namespace-reading syscall work. Do not apply the old
outer-category-only promise to that operation. Typed projection retains the
separately selected NF-before-validation contract in section 6.5.

**Implicit entry:** Any typed value may flow implicitly into `any`.
This forgets static type information without wrapping, copying, or forcing the
value, and introduces no runtime type-evidence package. Existing strict/lazy
demand rules still apply to the surrounding expression; the conversion itself
adds no demand. Functions may be carried as `any`, but cannot be extracted as
typed functions in 1.0. Recovering a more specific type requires the selected
checked operations; implicit entry does not authorize unchecked extraction.

**Container widening:** Allow `row[nat]` to flow into `row[any]`,
`pin[nat]` into `pin[any]`, and `{* nat str}` into `{* any any}`. More generally,
rows and pins are covariant in their element types, and tuple widening checks
corresponding elements at the same arity, using ordinary subtyping recursively.
Widening adds no wrapping, copying, or demand. Reading a widened element exposes
only its widened type. The reverse conversions require checks; a nested `any`
must not bypass them. This is not arbitrary substitution of `any` inside every
type, and does not equate distinct core-specialized nominal identities.

**Tuple-to-row widening.** Allow an already-typed tuple to flow
implicitly into `row[T]` when every tuple element type is compatible with `T`.
For example, `{* nat nat}` may be used where `row[nat]` is expected. Apply
ordinary compatibility to each position, including aliases, permitted widening,
and nominal/branded-generic restrictions. The widened type forgets the fixed
length and individual positional types; the underlying value is unchanged.
This adds no copying, wrapping, or forcing, and does not equate tuple and row
types. It also applies to existing tuple values, not only tuple construction
in an expected row context.

The reverse is not implicit: obtaining a fixed tuple from a homogeneous row
requires a checked length-and-element match establishing the requested arity
and element types. A type annotation alone cannot establish a row's length or
bypass element checks. Existing restrictions on dynamic type validation remain
in force; this does not introduce unrestricted extraction from `any`.

A type annotation or nested
occurrence of `any` must not permit unchecked extraction. Selecting runtime
inspection does not require eager traversal of all contained values.

**Implementation gap:** the baseline admits unchecked `any` compatibility in
both directions. Replace that behavior with these checked extraction rules;
host declarations must also satisfy their declared types. Static specimen
checks alone cannot establish this safety boundary.

## 6 Records, sums, aliases, and identity

### 6.1 Named and anonymous rows

All declarations use `+`. Inside a declaration,
`@ foo=bar baz=qux` defines a type with fields `foo` of type `bar` and `baz`
of type `qux`. This is a body form, not an `@ name` declaration header.
A lone `@` defines a named zero-field record:

```foil
+ none
  @
```

It retains nominal identity: distinct zero-field record declarations define
distinct types, despite having the same empty field layout. A zero-field record
declaration `+ U` `@` defines both the nominal type `U` and a constant value at
`U` of type `U` (not a zero-argument function); it may be referenced directly by
its path `U`, or constructed with `./U` when an expected type supplies the
context. Such records can serve as payload-free sum members, constructed with
`./none` when the expected type supplies the context. The sum-body rune `&` and plain type-expression
bodies for transparent aliases are selected. Every field in an `@` record
must have a name: use `@ x=nat y=nat`, not `@ nat nat` or a mixture of named
and unnamed fields. Lone `@` remains the zero-field case. Use tuples such as
`{* nat nat}` for unnamed positional aggregates. Requiring field names does
not introduce named call arguments or change the constructor's positional
argument order. Sum compatibility is member-based, and sums require at least
one member. Duplicate members are allowed, including after alias resolution
and nested expansion; distinct runtime-indistinguishable alternatives are rejected. All generated-name collisions are rejected with both source origins reported;
validation diagnostics still need implementation.
**Tuple delimiters:** use `{* ...}` for tuple types everywhere,
including annotations, function results, and generic arguments such as
`row[{* str nat}]`. In a pattern, `{* T U}` matches element types; faced entries
bind their elements, as in `{* number=nat label=str}`. Nested type patterns may
contain further curly tuple patterns, such as `{* x=nat {* y=nat z=nat}}`.

Parenthesized `(* ...)` forms construct tuples in value position and match
constant values in pattern position. For example, `(* limit value)` as a pattern
compares against the named constants `limit` and `value`; it does not introduce
bindings. Literal elements also work, such as `(* 1 "one")`. Computed-expression
patterns remain excluded. A missing constant name is an error, not a fresh binder.
This replaces legacy `(* T U)` type spelling and
`(* x y)` destructuring convention.

Empty and singleton tuples preserve their arity. `{*}` is the empty type and
`(*)` its value/constant pattern. `{* T}` is a singleton type, distinct from `T`;
`(* value)` constructs a singleton or matches a singleton constant, while
`{* value=T}` binds its element. There is no automatic wrapping or unwrapping.
An empty tuple is anonymous, unlike a named zero-field record declared with `@`.

Specimen 17 demonstrates empty/singleton forms, faced singleton destructuring,
nested type patterns, and named-constant tuple patterns. Tall `*` still constructs
multiline tuple and homogeneous row values: an initializer annotated `row[T]`
uses `*` for its elements. This shared value notation does not turn a homogeneous
row type into a fixed tuple type. Single-line arrays and generic argument lists
retain square brackets. See **D15**.

Record fields are ordered, and constructor arguments follow that order. A
non-empty record declaration `+ T` `@ f1=A f2=B` defines both the nominal type
`T` and a first-class constructor function at `T` of type `{\ A B ^ T}` (lazy by
default, or CBV when governed by `~ strict`/`~~ strict`). For each field `x` of
`T`, generate `T/x`, `T/set_x`, and `T/over_x`. Method forms are `value.x`,
`value.set_x(replacement)`, and `value.over_x(function)`; `value..x` bypasses
UFCS and targets the generated field accessor `T/x` exclusively (section 8).
Updates produce a new record; they do not mutate the original. `.#` and `.%`
are rejected.

**Record invariants:** a nominal `@` record declaration (including lone `@` or
core-headed `@ ... |> ... |<`) may attach an optional invariant predicate as a
one-argument lambda `\ r=_ BODY` immediately after the `@` body (and before any
`|> ... |<` or child `+` declarations):

```foil
+ account
  @ debits=nat credits=nat
  \ acc=_
  | gt acc.credits acc.debits
```

Invariants are restricted to nominal `@` records; reject invariant predicates
on sums (`&`) and transparent aliases. The predicate must have type
`{\ T ^ bool}`, must be pure (enforced by the same runtime sandbox as
compile-time specialization), and may reference in-scope `!!` compile-time
parameters (such as a core's `width`). For a record declaring an invariant,
generate `T/valid : {\ T ^ bool}` (subject to the generated-name collision
rules of section 6.2 and governing directive conventions).

Record invariants are **boundary-checked**, not constructor-checked: ordinary
record construction (`T ...`) and updates (`set_*`, `over_*`) do not run the
predicate, preserving laziness and allowing transient intermediate states during
multi-field updates. Invariants are enforced automatically at:

- **Publication** (section 3.1): all reachable nominal records in published
  non-function declaration values must satisfy their invariants bottom-up, or
  publication fails atomically.
- **Checked dynamic boundaries** (`pail/as[T]`, `T/try_from_pail` in section
  6.5, and the deferred A01 `any/to_pail` boundary): after PLAN NF and recursive
  field validation succeed, run the invariant predicate bottom-up (`./false`
  yields `./none`; evaluation errors propagate).
- **Explicit in-memory checks:** user code may call `value.valid` via UFCS at
  any time.

Because constructors and updates do not execute the predicate, static type `T`
in memory guarantees shape and nominal brand, while invariant satisfaction is
guaranteed for published values and values validated via `pail/as`,
`T/try_from_pail`, or `T/valid`. The normalized invariant function participates
in `T`'s normalized schema comparison and version assignment (section 6.4).

Anonymous tuples do not become nominal records with the same fields. They have
no generated named field/update methods; use explicit positional bindings.
Container operations apply where static compatibility permits them.

### 6.2 Sums and generated operations

**Pail-only discrimination.** Sum alternatives are concrete nominal record
cases: sum discrimination occurs only between pails, using their nominal runtime
identities, including specialization. Resolve aliases and expand nested sums
to these cases. Do not form discriminated sums of bare naturals, strings,
anonymous tuples, rows, pins, or functions, nor discriminate tuple alternatives
by their field values. The open carrier `pail` does not itself identify a
concrete alternative. This restriction applies to explicit sums, inferred
branch/row-element sums, and exhaustiveness. Other ordinary widening rules still
apply; when no allowed join exists, require an annotation rather than inventing
`any`. Literal and tuple patterns remain available for matching values of their
ordinary types; they do not introduce non-pail sum cases.

Retain `&` for sum types. All declarations still use `+`;
`&` is a declaration's type body (not an inline anonymous type expression), and
`@` defines its record members. Unnamed sums inferred by branch joins
(section 5.3) do not introduce a sum declaration or generate sum helpers:

```foil
+ outcome
  & ,/ok ,/err
  + ok
    @ value=nat
  + err
    @ message=str
```

This declares `outcome` as the sum of `outcome/ok` and `outcome/err`.
**Compatibility:** sums are compatible by their member types, not
by the name of the sum declaration. Two named sums with the same member types
are interchangeable. More generally, a source sum is assignable to a target
when every source option is compatible with an option admitted by the target;
this permits widening to a sum with additional options, not unchecked narrowing.
The members' own compatibility rules still apply: distinct nominal record
members do not become compatible merely because their fields match.

Declared/reflected type identity and assignability are separate. Distinct sum
identities, including identities associated with different core specializations,
do not themselves prevent assignment when the member sets are compatible.
Reflection and identity-sensitive runtime operations retain the selected
specialization distinctions; sum-membership checks use member compatibility.
This does not merge or erase the runtime identities of specialized record
members.

**Arity:** a sum must contain at least one member. `& T` is valid
and remains member-compatible with `T`. It is an explicit one-member sum
form, not a new wrapper around its member. A bare `&` is rejected in 1.0;
it does not introduce a source-level empty or uninhabited type. For example:

```foil
+ status
  & ,/ready
  + ready
    @
```

This one-case enum is valid and can use the generated sum APIs described
below. A declaration whose entire type body is bare `&` is invalid.

**Nested sums.** A sum may include another sum as an alternative.
Recursively expand nested sums for membership checking, compatibility, and match
exhaustiveness. For example, if `recoverable` contains `missing` and `timeout`,
then `& recoverable forbidden` admits `missing`, `timeout`, and `forbidden`.
This expansion introduces no runtime wrapper and does not erase named-sum
identities used by reflection or identity-sensitive operations. Preserve nominal
member identities and their specializations throughout expansion.

**Sum/alias cycle restriction.** Reject direct and indirect cycles
made entirely of sum-membership expansion and transparent-alias references.
A sum with a path back to itself through only sums and aliases is invalid even
if it also has other, nonrecursive alternatives. Pure alias cycles are also
invalid. Do not interpret these cycles as fixed-point unions or silently stop
expansion and accept them. Diagnose the cycle rather than expanding forever.

Recursion through nominal record fields remains allowed under the existing core
boundary rules. Sum expansion stops at a record member and does not follow its
fields; a list sum may therefore include a `cons` record whose tail refers back
to the list. Checking those fields remains part of ordinary recursive type
checking and typed projection. This permits recursive type definitions, not
recursive value initialization, which remains excluded from 1.0.

**Recursive specialization arguments.** When a recursive type cycle returns
to the same declaration, require the same resolved compile-time arguments,
including both type and value arguments and inherited core arguments. Allow
`tree[T]` to contain recursive occurrences of `tree[T]`; reject a recursive
occurrence of `nest[row[T]]` within `nest[T]`. Apply the rule to direct and
mutual recursion, including changes hidden behind aliases or intermediate type
declarations. Compare arguments after transparent alias resolution using the
selected type-identity rules. Independent nonrecursive uses may instantiate the
same declaration at different types.

Enforce this restriction during type checking rather than relying on optional
specialization or attempting unbounded instantiation. Explicit annotations do
not exempt a definition. This keeps recursive data-type validation within the
selected model of generated validators and finite nominal references, without
requiring a general runtime schema resolver. Sum/alias-only cycles remain
invalid, recursion through record fields remains supported, and the existing
cross-core recursion and recursive value-initialization exclusions still apply.
The same restriction covers compile-time value arguments: recursion through
`node[(inc n)]` from `node[n]` is rejected. Compare resolved values using the
selected specialization equality rules, not source spelling.

**Member validation:** allow duplicate members and remove
sum duplicate checking. Repetition
may be direct, hidden by transparent aliases, introduced by generic instantiation,
or exposed by nested-sum expansion. If `scarlet` aliases `red`, `& red scarlet`
is accepted; if `recoverable` includes `missing`, `& recoverable missing` is
also accepted. Repeated occurrences of the same resolved member are not runtime
ambiguity. Continue rejecting distinct alternatives that runtime dispatch cannot
distinguish. Distinct nominal record members remain valid when their runtime
identities distinguish them, even with matching field layouts; core members
retain specialization-aware identities. Adding/removing duplicate occurrences
does not change normalized schemas or type versions when membership is unchanged.

Sums add no runtime wrapper around a member value. Runtime dispatch distinguishes concrete nominal record alternatives by their
identities, including specialization; it does not inspect payload values to
choose a sum alternative.

Reject structural variants such as `$tag` and payload-bearing
`($tag T)` forms in type, pattern, and expression positions. Their existing uses
in system code are implementation baseline only. Migrate iotas and selected
other system types to fixed nominal brands as described in section 6.4;
ordinary cases use named nominal records. See **D05** and **D13**.

`S/is_case` tests a case (returning `bool`). For payload-bearing cases,
`S/try_case` returns `maybe[payload]`: the single field's type for a one-field
case, otherwise the nominal case record type `C` (preserving its fields and
methods). Explicit sums consisting entirely of zero-field cases also get
`S/read_str : {\ str ^ maybe[S]}`, including explicit one-case enums. It compares
exact, case-sensitive unqualified member names. Unknown names return `./none`;
payload-bearing sums do not get this reader. Named sums also receive generated
`S/try_from_pail : {\ pail ^ maybe[S]}` (section 6.5).

**Once-per-member sum helper generation.** Generate one helper set
per distinct resolved member of a sum. Repeated alternatives, including those
exposed by alias resolution, generic instantiation, or nested-sum expansion,
do not generate repeated declarations. For `& A A B`, generate the helpers for
`A` once and those for `B` once; repeated `A` is not a generated-name collision.
Apply the existing collision rule to the resulting generated declarations:
distinct members that produce the same generated name still cause an error,
with both originating sources reported, as do generated-versus-user collisions.
This does not introduce source-order precedence or merge distinct member
identities. Helper and enum-reader names follow the underlying member naming
rule below.

**Sum helper and enum names.** Use the underlying resolved member's
own declared unqualified name for generated helper suffixes and enum-reader
strings. Follow transparent aliases and nested sums to that member; neither an
alias spelling, an import prefix, nor an intervening sum name renames its cases.
If `crimson` aliases the member `red`, including `crimson` generates `S/is_red`
and, when applicable, `S/try_red`; an eligible enum reader recognizes `"red"`,
not `"crimson"` merely because the alias appears in the sum. Enum names remain
exact and case-sensitive. Nested sums expose their leaf members' declared names.

Generate helpers once per distinct resolved member as selected above. Distinct
members with the same unqualified name still fail generated-name collision
checks; aliasing a member does not avoid that collision or introduce another
reader spelling. In particular, a named `+` sum combining distinct
specializations of the same record or core member (such as `& box[nat] box[str]`
or `& tagged[nat 1]/item tagged[nat 2]/item`) or distinct records from different
namespaces sharing a leaf name (`& a/err b/err`) fails collision checking; wrap
such alternatives in distinct named records when a named sum declaration is
needed. Member identities and specialization distinctions are unchanged.

**Generated-name rule:** reject every collision involving a generated
declaration at the same qualified namespace path. This includes user-versus-
generated and generated-versus-generated collisions, covering field accessors,
setters, update helpers, generated record invariant predicates (`valid`), sum
case helpers, `read_str`, and `try_from_pail`.
There is no silent replacement or declaration-order precedence. For example,
fields `x` and `set_x` conflict when one generates a setter at `T/set_x` and
the other generates an accessor at that same path.

The diagnostic must report the conflicting name and both source origins.
For a generated declaration, identify the field, type, or sum declaration
that produced it; do not report only a synthetic generated location. This
concerns competing declarations at one qualified path, not identical short
spellings in different namespaces. The baseline implements only some of these
checks; the uniform rule requires verification under **D11**.

**Distinction:** named sums have declaration names and metadata,
but compatibility is determined by their unfolded options. The sum name does
not add a nominal assignment barrier. The baseline uses member constructors
for runtime dispatch rather than an additional wrapper for each sum name.
The specialized-core identity representation remains tracked under **D05**.

### 6.3 Transparent aliases

A plain type-expression body defines a transparent alias,
without an additional rune:

```foil
+ names
  row[str]
```

`names` is interchangeable with `row[str]`. It creates no new constructor,
wrapper, nominal type identity, or runtime brand. For a new nominal record,
use `@` instead:

```foil
+ names
  @ values=row[str]
```

These are alternative declarations illustrating the distinction, not duplicate
names in one module. An alias inside a core follows its target's identity;
it does not create a new nominal type merely because it is a core member.
Aliasing a specialized core's member type preserves that member's specialization
identity. A plain declaration body may likewise transparently alias a
specialized core path at compile time (section 3.4); such an alias is a
compile-time namespace abbreviation, not a runtime whole-core value.

**Partial-application alias sugar:** a plain transparent alias declaration with
no explicit `!` or `!!` generic binders may supply a non-empty prefix of a
generic type's or parameterized core's compile-time arguments:

```foil
+ vm_res
  either[vm_err]
```

This desugars transparently by eta-expanding the remaining declared parameters
(preserving their kinds and order) under `!!` scope (`+ vm_res !! p0
either[vm_err p0]`), so `vm_res[val]` unfolds transparently to
`either[vm_err val]` with identical canonical descriptor, applied brand, and
normalized schema. The same sugar applies to parameterized core aliases (for
example, `+ str_map ordered_map[str]`). This sugar is restricted strictly to
plain alias declaration bodies with no explicit `!`/`!!` binders: reject mixing
explicit generic binders with partial application, reject `_` placeholders in
specialization lists, and continue rejecting unsaturated type or core
applications in annotations, fields, signatures, and generic arguments (higher-kinded
parameters remain deferred under section 11).

An alias can have its own namespace members;
method resolution considers those before following the target's methods.
Lookup does not fall back to an ordinary visible global function. See section 8.


### 6.4 Nominal identity, brands, and publication

Ordinary nominal identity uses the public definition path, positive type
version, and applicable specialization arguments. Import prefixes, loader names,
private storage paths, and cache keys do not define identity. Importing the same
definition twice retains its identity. Runtime brands and reflection must preserve
these distinctions; the baseline's erased generic brands do not meet this rule.

**Function identity.** Functions use the same identity model as types:
public definition identity and a positive version, with applicable specialization
arguments retained. Reuse identity for an unchanged normalized definition;
changes receive the next version under the same publication rules. For functions,
compare the normalized function definition, not just its function type: changes
to executable body, calling convention, or resolved dependencies (including
referenced type or function versions) participate, while formatting, comments,
transparent alias substitutions, and consistent binder renaming do not.
Unrelated file edits or republication alone do not freshen identity. Mutually
recursive function groups use the same atomic group-versioning rule as
mutually dependent type groups below; members of a core version per strongly
connected dependency component, so editing an unrelated function inside a core
does not increment the version of an unchanged type declared in that core.
Identity is determined before optional optimization and is not inferred from
behavioral equivalence. Distinct function origins remain distinct. Anonymous
function origins must be preserved within the owning definition; their concrete
internal identifiers are an implementation matter. Constant closures
additionally compare their captured environments by the already selected
equality rules. This replaces treating function code identity as an unrelated
compiler-local or emitted-code identity.

**Path-based type publication.** When a file is compiled to namespace
path `P` and `+ foo` declares a type, publish that type at `P/foo`. A new type
starts at version 1. An unchanged type retains its existing version; a changed
type gets the existing version at that path plus one. Version 0 never exists. Versions are assigned
from the namespace's existing type binding, not written explicitly in the source
declaration. No explicit source-version annotation is required.

Ordinary nominal brands include the type's public path and assigned version.
Different versions at the same type path have distinct nominal identities.
Canonical nominal references and specialized brands retain that versioned
identity. The fixed system-brand registry remains separate and immutable.

**Namespace/kernel guarantee.** The kernel guarantees that a namespace
path/version pair is never published twice. Foil relies on this guarantee;
version uniqueness across deletion and reintroduction is namespace semantics,
not a separate Foil language decision. No Foil-specific tombstone, retained
version counter, or deletion/reintroduction allocation policy is required here.
Reusing an unchanged type identity means retaining a reference
to the existing published identity, not publishing that path/version pair again.
Foil's selected schema-comparison and atomic-publication rules remain in force.

**Unchanged-type reuse.** Republishing a file does not itself increment
its type versions. Compare each type with the existing definition at its own
path and reuse the version when unchanged. Unrelated changes elsewhere in the
file must not regenerate that type's identity. Canonical references and applied
brands preserve the reused identity. Use the normalized schema comparison
selected below; no explicit source version annotation is required.

**Normalized schema comparison.** Determine type changes by comparing
normalized, elaborated schemas rather than source text. Changes to record field
names, field order, resolved field types, or the presence/normalized definition
of a record invariant predicate (compared under the function-identity
normalization rules above) increment the type version. Changes
to sum membership or generic parameter count, order, or kinds also increment it.
A change to the version or specialization of a nominal type referenced by the
schema counts as a schema change.

Formatting, comments, documentation, consistent renaming of generic binders,
and replacement by transparent aliases of the same resolved type do not change
the normalized schema. Changes to ordinary helper functions outside the type
definition do not themselves increment its version. For example, replacing
`name=str` with `name=text` where `text` transparently aliases `str` preserves
the version; adding `age=nat` increments it. Preserve declared generic parameter
order and kinds while normalizing bound names.

**Order-independent sum schema comparison.** Compare sum membership
without regard to alternative declaration order. Reordering `& success failure`
to `& failure success` in the same declaration, with no other schema change,
preserves its version and identity. Adding or removing a distinct member still changes
the schema, as does changing a referenced nominal version or specialization.
Duplicate members are allowed; distinct runtime-indistinguishable alternatives
remain errors. Reordering alone also leaves
an otherwise unchanged mutually dependent type group unchanged. This rule is
for schema comparison: match arms still use source order and first complete
match wins; record field order and declared generic parameter order remain
significant. It does not identify separately named sum declarations or freeze
the presentation order of reflection metadata.

**Duplicate-insensitive sum schema comparison.** Ignore repeated
occurrences of the same resolved alternative in normalized schema comparison.
For the same declaration, `& A B`, `& A A B`, and `& B A` have the same normalized
membership and retain the type version when nothing else changes. This also
applies to duplicates revealed by transparent aliases, generic instantiation,
and nested-sum expansion. Duplicate occurrences remain valid source syntax;
normalizing them is not a duplicate-rejection check. Repetition alone does not
change the versions of an otherwise unchanged mutually dependent type group.
Adding a distinct member, removing the last occurrence of a member, or changing
a referenced nominal identity still changes the schema. Named-sum identities
and nominal member identities remain intact; this does not collapse separate
sum declarations or change match-arm ordering.

**Atomic recursive-type versioning.** Version each mutually dependent
type group atomically. Compare normalized schemas with stable references to
members within the group, rather than expanding definitions or feeding newly
assigned versions back into the comparison. If the group is unchanged, preserve
all versions. If anything in the group changes, increment every existing member's
version once; new members start at 1. Then resolve internal references to the
assigned versions together. Do not repeatedly increment versions while chasing
internal reference updates.

The group is the mutually dependent component (strongly connected component) of
the definition dependency graph, not every type or function in a file or core.
Self-recursive definitions and mutually recursive function groups follow the
same atomic rule, so an edit to an unrelated function in a core does not bump
the version of an unchanged type declared in the same core. External references retain their resolved nominal identities during
comparison, so changes to external dependency versions still count as schema
changes. The existing exclusion of recursion across core boundaries remains.
Concrete comparison and publication implementation remain conformance work.

The ordinary brand codec and implementation of the selected schema comparison
and atomic version assignment remain under **D05**.

**System brands:** Remove structural `$tag` variants from Foil 1.0,
including payload-bearing structural variants in type, pattern, and expression
positions. Migrate iotas and selected other system types to hardcoded nominal
brands in the reserved `[2^16, 2^32)` range. The initial constructor set,
numeric allocation, and payload schemas are selected below; other system types
are not automatically included. Generic specialization targets and the applied-brand model are selected below;
the concrete encoding is implementation/runtime work. The transition uses the selected system breach. This selects fixed system identities without settling deferred aura
validation semantics.

**Initial fixed-brand set.** Allocate distinct fixed system brands to
every iota case, `unit`, `maybe/some`, `maybe/none`, `either/ok`, `either/err`,
`list/cons`, and `list/nil`. Brands identify constructors; sums do not acquire
an additional runtime wrapper. Generic instantiations use distinct applied
constructor brands retaining all declared arguments. Typed projection
still validates payloads against the requested type. The separate identity rules
for types declared in specialized cores remain unchanged.

`nat`, `row`, and `pin` retain their existing runtime representations. Rex and
reflection-descriptor constructors require a separate inventory before inclusion
or assignment. The current iota case inventory is `dm`, `dr`, `ds`,
`f`, `r`, `rd`, `rs`, `s`, `ta`, `ts`, `tu`, `u`, `w`, and `x`; selecting their
fixed identities does not settle deferred aura-validation semantics.

**Numeric allocation.** Record each assignment explicitly; declaration
or enumeration reordering must never renumber an existing entry. The role of
generic entries in specialized brands follows the applied-brand model below.

| Number | Constructor |
| --- | --- |
| `0x10000` | `iota/dm` |
| `0x10001` | `iota/dr` |
| `0x10002` | `iota/ds` |
| `0x10003` | `iota/f` |
| `0x10004` | `iota/r` |
| `0x10005` | `iota/rd` |
| `0x10006` | `iota/rs` |
| `0x10007` | `iota/s` |
| `0x10008` | `iota/ta` |
| `0x10009` | `iota/ts` |
| `0x1000A` | `iota/tu` |
| `0x1000B` | `iota/u` |
| `0x1000C` | `iota/w` |
| `0x1000D` | `iota/x` |
| `0x1000E` | `unit` |
| `0x1000F` | `maybe/some` |
| `0x10010` | `maybe/none` |
| `0x10011` | `either/ok` |
| `0x10012` | `either/err` |
| `0x10013` | `list/cons` |
| `0x10014` | `list/nil` |

All other numbers in the reserved interval remain unassigned.

**Generic specialization targets.** As minimum runtime and conformance targets
under the general applied-brand model below, generic system types must support
specializations for `any`, `pail`, and `nat`. For single-parameter families this
includes `maybe[any]`, `maybe[pail]`, `maybe[nat]`, and the corresponding `list`
specializations. This does not restrict source-level generic arguments to these
three types or allocate separate numeric brands for them.

**`either` combinations.** Specialize each parameter independently over
`any`, `pail`, and `nat`, preserving error-first, success-second parameter order.
Support all nine combinations:

| Error type | Success `any` | Success `pail` | Success `nat` |
| --- | --- | --- | --- |
| `any` | `either[any any]` | `either[any pail]` | `either[any nat]` |
| `pail` | `either[pail any]` | `either[pail pail]` | `either[pail nat]` |
| `nat` | `either[nat any]` | `either[nat pail]` | `either[nat nat]` |

This selects supported specializations, not nine additional numeric brands.
The constructor allocation and payload schemas remain unchanged; exact
specialization encoding is implementation/runtime work.

**Applied-brand model.** A specialized constructor brand is the
allocated base brand applied to all declared type arguments in their declared
order. Retain arguments even when the constructor payload does not use them.
Schematically (not new source syntax):

```text
maybe/some[nat]     = apply-brand(0x1000F, nat)
maybe/none[nat]     = apply-brand(0x10010, nat)
either/ok[pail nat] = apply-brand(0x10011, pail, nat)
```

`none` and `nil` retain their element argument despite having no payload fields;
both `ok` and `err` retain both `either` arguments. The same base brand applied
to the same resolved arguments produces the same identity; different argument
lists produce distinct specialized brands. This allocates no additional numeric
brands and adds no payload fields or sum wrappers. These retained arguments
belong to constructor identity, not to the payload schema.

**Branded-generic invariance.** Branded generic types are invariant
for 1.0. Different resolved type arguments produce distinct specialized brands
and do not permit implicit widening, even when their payload types have a
subtyping relationship. For example, `maybe[nat]` does not implicitly become
`maybe[any]`. Convert explicitly by matching and reconstructing at the destination
type, preserving the destination's applied brand. This also applies to nullary
constructors and unused arguments. Transparent aliases resolving to the same
type do not create a different specialization.

The selected no-copy widening of rows, pins, and same-arity tuples remains valid;
it must not bypass an invariant branded type nested inside those containers.
Member-based sum compatibility remains valid but does not identify differently
branded members. Existing `<` propagation explicitly reconstructs a failure in
the expected result type; this is not implicit branded-generic widening.

**Canonical type arguments.** Represent type arguments in applied
brands with canonical type descriptors, shared with the type-identity information
used by reflection. Builtin types such as `any`, `pail`, `nat`, and `bool`, as well as
constant types (such as singleton naturals and constant symbol types `'$name`),
have stable descriptors. Transparent aliases resolve to the same descriptor as
their target.
Nominal descriptors preserve exact nominal identity and specialization; nested
type constructors encode their arguments recursively. Source spelling, import
aliases, and compiler-local IDs must not affect descriptor identity. The same
resolved type must produce the same canonical descriptor.

This selects a canonical representation contract, not the current reflection
encoding unchanged. Canonicalization and descriptor validation require
implementation, including types beyond the three initial specialization targets.
Function types may have descriptors without enabling the deferred runtime
validation or extraction of function values.

**Deferred recursive brand repetition:** the user wants a later decision on
recursive types not repeating their brands at every recursion, connected to
expected-type-directed construction. **D16** tracks the scope (source spelling,
descriptor sharing, and/or runtime representation) and its identity/validation
implications. No brand-elision behavior is selected by this note.

**Finite nominal references.** Canonical descriptors represent nominal
types by exact identity plus their canonical arguments, without recursively
embedding the nominal definition. Resolve transparent aliases before forming
that identity. Structural descriptors, such as tuples, contain their component
descriptors directly; nominal references keep recursive lists and trees finite.
Comparing nominal descriptor identities does not require loading their schemas.

Canonical descriptor comparison does not require fetching type definitions.
For statically targeted checked projection, generate
validators from definitions available to the compiler; recursive data types use
recursive validators. Descriptor equality and brand comparison do not depend
on a universal runtime registry of schemas. Reflection can expose definition
information available to the compiler without promising arbitrary runtime schema
lookup as part of reflection. Separately, A01 defers the namespace-reading
syscall and dynamic type lookup needed to validate `any` to `pail` entry. The
selected statically targeted field-validation rules remain in force.

**Implementation work.** Implement application/descriptor encodings and
brand validation that preserve the selected canonical identity rules. This
contract does not standardize their concrete byte layout.

**Initial payload schemas.** Preserve the existing ordered payload
layouts when assigning fixed system brands:

| Constructor | Payload fields, in order |
| --- | --- |
| Each iota case | One `nat` |
| `unit` | None |
| `maybe/some[T]` | One `T` |
| `maybe/none` | None |
| `either/ok[E T]` | One `T` |
| `either/err[E T]` | One `E` |
| `list/cons[T]` | Head `T`, then tail `list[T]` |
| `list/nil` | None |

Changing the brands adds no payload fields or sum wrappers. The constructor
schema includes field order and arity; generic substitution determines payload
types without adding type-argument payload fields; arguments are retained in
the applied brand. These schemas are covered
by the permanent registry policy. Iota payloads remain naturals; this does not
settle deferred aura validation.

**Reserved interval.** System brands occupy the half-open range
`2^16 <= brand < 2^32`: 65,536 through 4,294,967,295 inclusive. Reserve the
entire interval for system allocation, including currently unassigned entries;
ordinary brand allocation must not use any number in it. An unassigned number
within the interval is not a valid registered brand. The lower endpoint is
included and the upper endpoint excluded.

**Registry evolution.** The fixed system-brand registry is permanent
and append-only. Once assigned, a numeric brand retains its constructor identity
and payload schema across releases. Incompatible schema changes require a fresh
brand; additions use previously unassigned numbers. Retired assignments remain
reserved forever and their numbers must never be reused or given a new meaning.
Retain their identity/schema history in the registry. This policy does not
require every future runtime version to decode every historical brand. Future
historical decoding support remains separate from identity permanence. The
initial transition is the system breach selected below, with no data migration.

**1.0 transition: system breach.** Adopt the new fixed-brand system
through a clean system reset, not migration of existing persisted state. No
legacy-data migration tool, old-brand decoding path, or dual-format compatibility
is required for this transition. Rebuild/reinitialize the system using the new
constructor identities and selected schemas. Source and implementation updates
are still required. This one-time transition does not relax the permanent,
append-only registry policy once the new assignments are established; future
retired brands remain reserved and cannot be reused.

Brand validity must recognize registered system nominal brands as well as
ordinary valid Foil nominal-record brands, including specialization overlays
where applicable. Being numerically within the reserved range is not enough
to establish a valid brand. Keep ordinary brand allocation from colliding with
reserved system assignments. Reconcile the existing framed-brand encoding with
this system-brand registry; do not require a fixed system brand to use the
ordinary published-definition encoding merely because the baseline does.

### 6.5 Pail and record projection

`pail` is an open carrier for records. Any declared named record—and any valid
sum, since every valid sum option is a concrete nominal record under section
6.2—can flow implicitly into `pail`. An anonymous tuple or homogeneous row
cannot flow into `pail` merely because its elements have suitable shapes. An
open match requires a fallback.

**Typed projection:** `pail/as[T]` and generated `T/try_from_pail`
return `maybe[T]`. Valid targets `T` (after resolving transparent aliases) are
concrete nominal records and valid sums (which consist of concrete nominal
record alternatives); statically reject non-record, non-sum targets such as
`nat`, `bool`, anonymous tuples, `row[T]`, `pin[T]`, `any`, or `pail`. Named
records and named sums both receive generated `T/try_from_pail`. Check the
expected nominal identity (including the core
specialization overlay, or matching one of the sum's resolved concrete record
alternatives), arity, and fields recursively against their declared
types after substituting generic arguments and resolving transparent aliases;
for a constant type (a singleton natural or constant symbol type `'$name`),
verify that the runtime value is a natural equal to that exact constant; for
`bool`, verify that the runtime value is a natural equal to `0` or `1`.
A brand and arity match alone is insufficient. Return `./none` on a discovered
shape or field-type mismatch; successful projection preserves the record.

For 1.0, reject a typed projection whose validation requires checking a function
type, including through nested fields, containers, aliases, or substituted
generic arguments. This is an unsupported projection target, not a runtime
value mismatch and not a ban on declaring records with function fields. It must
not silently fall back to a shallow check. An `any` field still promises only
`any`; accepting it does not validate or expose a function signature hidden in
that value. A `pail` field promises carrier membership rather than an invented
concrete record type.

**Implementation baseline:** the current projection checks constructor and arity
only, without validating fields or erased generic arguments. Replace that
behavior with the selected validation. Generic arguments must guide field
checks and participate in the applied constructor identity. Core-specialization
identity must additionally be checked through the branded-application overlay.
**Validation demand:** when a typed projection is evaluated, first
demand the entire input pail to PLAN normal form, then validate it. Normalization
must finish before any validation can return `./none` or `./some`. Stop validation
at the first mismatch. A mismatch does not short-circuit the preceding demand
to normal form, even if it could be detected from the outer brand or an early
field. This applies in both strict and lazy bodies; it does not make an unused
projection eager in an otherwise lazy context. Normalization uses PLAN semantics,
not a type-directed traversal that skips fields typed as `any`. Failure or
nontermination during normalization cannot be bypassed by an eventual mismatch.

**Validation traversal order.** After the entire input has reached
PLAN normal form, validate nominal identity, specialization, and arity before
record fields. Visit record fields in declaration order, and tuple and row
elements from left to right. Complete validation of each nested value before
moving to the next field or element: traversal is depth-first. For pins, check
the pin category and validate contents where required by the selected `pin[T]`
rules before continuing to the next sibling. Apply these rules recursively and
stop at the first mismatch. When a nominal record `T` declares an invariant
predicate (section 6.1), run that predicate after all of `T`'s fields (including
any nested records and their invariants) have passed validation: `./true`
succeeds, `./false` counts as a validation mismatch returning `./none`, and
evaluation errors inside the predicate propagate rather than becoming `./none`.
Fields typed as `any` or `pail` retain their selected
validation contracts; traversal adds no more specific type claim.

This order governs validation only, after normalization. PLAN continues to
determine normalization order, and validation cannot bypass that normalization
because an early identity, arity, or field mismatch is apparent. Successful
validation preserves the original value; demand and evaluation failures retain
the already-selected behavior.

**Pinned-content validation:** When typed projection encounters
`pin[T]`, check that the field is a pin, then validate its contents against `T`.
Preserve the original pin on success; do not rebuild or replace it. For
`pin[any]`, checking the pin category is sufficient because the contents retain
type `any`. Reject projections requiring function-type validation inside pins,
including through aliases or generic substitution, under the existing
function-validation exclusion. These rules apply recursively to pins nested
in supported data types and do not strengthen the shallow `any/to_pin` check.
They supplement the selected normalization-before-validation rule rather than
allowing content mismatches to bypass normalization.

**Recursive data-type validation:** Support checked projection into
records containing recursive data types, including finite lists and trees.
After the selected full normalization step, follow the actual value: check each
encountered constructor and its fields, recursively applying the relevant type
checks, and stop at the first mismatch. A reference back to a type definition
is not by itself an unsupported projection target and does not establish that
a value has passed validation. Finite values terminate the structural traversal
at their base cases. The function-type validation exclusion still applies
through recursive definitions. This does not permit recursive value initialization
or promise normalization of divergent values.

**Deferred:** how typed validation treats aura-refined naturals such as `str`
and `sym`. Neither a representation-only check nor per-aura validation predicates
is selected. Do not infer the 1.0 rule from current unchecked aura casts or
literal codecs; revisit under **D03** and **D07**.

Validation implementation and conformance cases remain under **D07**. Aura
validation is explicitly deferred; do not describe the current shallow checker
as a conforming checked decoder. This demand rule is for typed pail projection; the demand
contract for `any/to_nat` and `any/to_pin` is the outer-category check in
section 5.4. The `any/to_pail` boundary is deferred under A01.

**Carrier membership:** require a valid Foil nominal-record brand,
including the specialization overlay where applicable. This applies to
`any/to_pail`: return `./none` for anonymous tuples, arbitrary nonzero-tagged
rows, malformed brands, or malformed specialization overlays. Successful
extraction preserves the nominal identity and specialization overlay. Brand
validity alone does not establish valid record fields. The planned `any` to
`pail` validation must read the corresponding type from the namespace through
an injected syscall; A01 defers its detailed semantics and its interaction with
dynamic narrowing patterns. Do not treat brand checking alone as the completed
entry validator.

**Implementation gap:** the low-level subtype rule currently accepts any nonzero
row constructor for entry into `pail`; replace this with the selected nominal
membership contract. Concrete brand/overlay encoding and validation are runtime
profile work under **D05** and **D14**. Implement the selected field-validation
contract and function-type rejection under **D07**.

## 7 Functions and application

Ordinary `foo(bar)`, `(foo bar)`, and `| foo bar`
denote the same application. Similarly, `foo.bar(baz)`, `(foo.bar baz)`, and
`| foo.bar baz` denote the same receiver-last method call: they resolve `bar`
by the same method rules and apply the resolved callable to `baz` and then
`foo`. Parenthesizing the whole call as `(foo.bar baz)` must retain `baz` as a
method operand rather than evaluating `foo.bar` alone. By contrast, `foo..bar`
bypasses UFCS to read the generated record field accessor `T/bar` directly
(section 8), so `foo..bar(baz)`, `foo..bar(a)(b)`, `(foo..bar baz)`, and
`| foo..bar baz` evaluate `foo..bar` as `(T/bar foo)` first and apply the
resulting field-stored function to the operands. To evaluate a
zero-extra-argument UFCS method first and then call the returned function,
parenthesize the dotted head itself: `(foo.bar)(baz)`, `((foo.bar) baz)`, and
`| (foo.bar) baz` all evaluate `foo.bar` as `(resolved_bar foo)` and apply the
resulting callable to `baz`, obeying the same curried call equivalence as other
function values.

**Currying rule:** `f(a b)`, `f(a)(b)`, `(f a b)`, and `| f a b`
are equivalent applications. Grouping successive arguments into separate
parentheses does not introduce a distinct semantic call boundary. This
equivalence governs application chains, not function-type equality: calling a
two-argument function `f : {\ A B ^ C}` via `f(a)(b)` or `(f a b)` passes both
arguments to `f`, while calling a one-argument function returning a function
`g : {\ A ^ {\ B ^ C}}` via `g(a b)` or `g(a)(b)` saturates `g` with `a` first
and applies the returned function to `b`. It does not reassociate an argument
expression: `f(g(a) b)` still passes `g(a)` as its first argument rather than
passing `g` and `a` separately.

Normalization must retain source spans and preserve lookup, typing, and demand
behavior across equivalent spellings. Marked operands and strict parameters follow section 12 consistently across
these spellings. Historical application-boundary restrictions must not override
this equivalence.

This equivalence includes generic inference: use the operands of the complete
application chain and its expected result, regardless of how adjacent argument
groups are split. For a declaration with signature `! a` and
`{\ nat a ^ a}`, `pick(0 "text")` and `pick(0)("text")` must infer the same
`a=str`; checking the first parenthesized group in isolation must not make only
the second spelling fail. A separately bound partial application still needs
a uniquely determined monomorphic type at its binding; this does not introduce
first-class polymorphism or infer through unrelated later uses.

**Recursive-function typing:** self-recursive and mutually recursive
functions require explicit parameter and return types, except where the types
can be derived trivially from context. For example, a callback whose expected
function type is already determined by `row/map` or a similar operation may
omit redundant parameter and return annotations, even when it calls itself.
The exception applies to whichever types the context actually determines;
merely passing a callback to `row/map` does not guarantee its result type is
known. Any missing part of a recursive signature must still be annotated.

The intended boundary is that the signature is available from annotations or
straightforward contextual information without solving the recursive cycle
to discover it. Nonrecursive functions use ordinary inference, with annotations
where needed to resolve ambiguity. Public selector status does not itself
require additional annotations. Implement and test this contextual-typing boundary under **D09, D14**.

**No zero-argument functions.** Functions and lambdas must have at least one
parameter. Reject zero-argument function types such as `{\ ^ R}` and nullary
lambda definitions. Ordinary declaration values, zero-field records, and empty
tuples remain supported; they are not nullary functions. Grouping/reference
forms do not introduce a zero-argument invocation or execute a function body.

A lambda is written `\ parameters BODY`. Parameter types may be explicit
faces or inferred from an expected function type. A single `\ x=A y=B BODY`
constructs a two-argument function of type `{\ A B ^ C}`, whereas nested
`\ x=A \ y=B BODY` constructs a one-argument function returning a one-argument
function (`{\ A ^ {\ B ^ C}}`); arity determines saturation and when strict or
marked parameters fire. Nested tuple/constructor parameter patterns are allowed only when proven
unable to fail for the parameter type; see section 9.3. A closure captures
lexical bindings. Function application is prefix and positional;
commas and named arguments are not part of the application syntax.

`(f a b)` applies `f`. Partial application is supported when the function
type and supplied arguments determine a valid remaining function type.
Type inference may require an annotation for a partial or higher-order call.
Arguments can continue into a returned function according to the selected
curried application equivalence; reject arguments that cannot be consumed by
a callable result. A pinned
function can be applied through its pin in the PLAN profile. A zero-operand
parenthesized reference to a non-function preserves that value and type; it
does not change the declaration into a nullary function.

The call rune `|` takes a function followed by operands. Its body continuation,
if present, becomes the last operand. With only a function and no operands it
denotes that function. A dotted head appends operands to its last method segment:
`| receiver.method a b` is `receiver.method(a b)`.

`(#f a b)`, `| #f a b`, `#f(a b)`, and `#f(a)(b)` reverse the supplied
arguments across all equivalent curried call spellings (`(#f a b c)` passes
`c`, `b`, `a` to `f`). Reject `##` as a redundant double flip. A flipped
function call must be saturated; a bare flipped function or partial flipped
function call is rejected. Caller-side marked operands (such as `(#f ;a ;b)`)
are forced in left-to-right source order at the call boundary (`;a`, then `;b`),
while strict or marked callee parameters are forced in the callee's declaration
order on body entry (the reversed argument order). The prefix `#` is attached
to the call head (not a dotted method receiver) and is not a standalone
higher-order combinator. This does not add other flip spellings or a general
argument-reordering operator.

## 8 Fields and methods

UFCS calls are receiver-last. `tree.insert(key value)` resolves a method and
applies it as `(resolved_method key value tree)`. Method segments evaluate
conceptually left to right. A name or a parenthesized expression can be the
initial receiver; `(make_point 1 2).x` is supported.

**Direct field access (`..`):** `recv..field` bypasses UFCS method lookup
(including methods attached to transparent aliases and competing-method
resolution) and targets exclusively the generated field accessor `T/field` of
the receiver's underlying nominal record type `T` (unfolding transparent
aliases and preserving any enclosing or receiver core specialization). Reject
`recv..field` if the underlying type is not a nominal record or has no declared
field named `field`, even when a user-defined method `T/field` exists. Chains
such as `a..b..c` project fields left to right. When operands are applied to a
`..` head (`recv..fn(a b)`, `recv..fn(a)(b)`, `(recv..fn a b)`, or
`| recv..fn a b`), `recv..fn` evaluates `(T/fn recv)` first and applies the
resulting function to the operands (not receiver-last). To invoke a function
returned by a zero-extra-argument UFCS *method* (rather than a record field),
parenthesize the dotted head (`| (obj.get_handler) arg`, `(obj.get_handler)(arg)`,
or `((obj.get_handler) arg)`); see section 7.

Resolution first looks in the receiver's named type or
alias namespace. If no member exists there, follow transparent aliases to the
underlying type's methods. There is no fallback to an ordinary visible global
function. If no method is found, report a missing-method error, even when an
ordinary function with that name is in scope. That function remains callable
explicitly, for example `| render config value`.

Once a method is selected, incompatible arguments are an error; do not retry
an underlying type's method or another candidate based on argument fit. Generic
method inference follows ordinary function inference with the receiver as the
final argument: `value.method(arg)` is inferred as
`| resolved_method arg value`. Match declared parameter types against all
arguments, using the expected result type where applicable. Infer only uniquely
determined type parameters; constant parameters remain explicit unless already
fixed by the enclosing specialization.

Generic binder names need not match the receiver type's declaration. Do not
copy receiver type arguments into method generic slots merely by position or
matching parameter counts. A declared receiver parameter `row[element]` matched
against `row[nat]` determines `element=nat`, wherever `element` occurs in the
method's generic parameter list. Complete explicit lists still use that declared
list's order. This rule changes inference after method selection, not lookup
precedence or the requirement for explicit external core arguments.

A method call is not dynamic object dispatch. Import visibility still controls which
extension definitions the caller may use.

**Competing-method precedence:** within a method lookup stage, when
multiple visible paths provide competing methods for the same receiver, rank
candidates by semantic lookup priority: the current module's own declarations
first, then imported bindings ordered by their top-to-bottom import overlays
(later imports override earlier imports), then builtins. Different import
prefixes do not create a separate ranking, and multiple paths resolving to the
same method definition do not conflict. If two distinct paths at the same
priority (such as two own declarations in the same module, or two paths exposed
by the same single import) provide different competing methods for the same
receiver type, report an ambiguity error and require an explicit qualified call.
This does not change the type/alias-before-underlying-type lookup order.

For example, if an earlier import exposes `a/widget/render` and a later import
exposes `b/widget/render` for the same receiver type `widget`, `value.render(config)`
selects `b/widget/render`. Both remain explicitly callable through their visible
qualified paths. If the selected method has incompatible arguments, report an
error rather than retrying an earlier candidate. This lookup rule does not
allow adding members to a closed core or relax generated-name collision checks
during declaration.

**Core-member receivers:** when the receiver has a core-headed type (such as
`ordered_map[nat str cmp 2]`) or a type declared inside a parameterized core
(such as `ordered[nat comparator]/item`), UFCS method lookup uses the
receiver's known core specialization to resolve methods under that type's
namespace (`ordered_map[nat str cmp 2]/lookup`,
`ordered[nat comparator]/item/show`) without requiring explicit core arguments
at the dotted call site. External non-UFCS references still require explicit
core arguments (section 3.4).

Expression `|>` pipelines are rejected. Use ordinary calls or local bindings.

## 9 Control flow and patterns

### 9.1 Conditionals and booleans

`? condition YES` followed by `NO` accepts a `bool` or `nat` condition
(including aura refinements that widen to `nat`), selecting `NO` on `./false`
or `0` and `YES` on `./true` or any nonzero natural. Only the selected branch
is demanded. A three-operand inline conditional is also accepted. Branches
share an expected result type or use the limited join rules in section 5.3.

Use the ordinary `not` function for negation; `!` introduces generic parameters.
Executable `?=` and `!?=` predicates are rejected.
**Boolean functions.** Use ordinary `and`, `or`, and `not`;
reject `||` and `&&` as executable syntax. `and` and `or` are lazy functions:
`and` skips its second argument when the first is false; `or` skips its second
argument when the first is true. They return `bool` (`./false` = `0`,
`./true` = `1`), as does `not`. A strict caller forces the returned result but
preserves the lazy callee's argument convention, so short-circuiting still works.
Explicit eager local bindings can demand operands before the call.

```foil
| and ready | expensive_check value
| or cached | expensive_check value
```

These are ordinary shadowable bindings, with ordinary currying and function-value
behavior, not syntax recognized by their names. See **D10** and **D13** for the decision index and implementation work.

### 9.2 Matching

A match consists of a scrutinee and `>` arms, optionally followed by a fallback.
The scrutinee is shared. The implementation baseline dispatches on constructor
and arity rather than arbitrary field values; the 1.0 target additionally
supports the literal and named-constant value tests selected below. Arm binders
are scoped to that arm.

```foil
+ result_code
  \ r=either[nat nat]
  ^ nat
  ? r
   > {./ok value=nat} value
   > {./err code=nat} code
```

Matches over open `pail` or `any` require a fallback. Dynamic narrowing and
its validation boundary remain deferred under A01; this sentence does not
authorize unchecked typed bindings. Ordinary pattern checking and coverage
follow the rules below, not merely outer constructor/arity dispatch.

**Pattern admissibility:** a pattern must be statically compatible with the
scrutinee's type (or with an alternative of a sum scrutinee). Reject static
narrowing that has no checked runtime test—including narrowing `nat` to an aura
refinement such as `str` or `sym`, narrowing a function type, narrowing
`pin[any]` to `pin[T]`, or unchecked extraction from `any` outside the deferred
A01 boundary.

**Matching homogeneous rows against tuple patterns:** a scrutinee of type
`row[T]` may be matched against tuple patterns `{* p1 ... pk}`, `{*}`, and
constant tuple patterns `(* c1 ... ck)`. Such a pattern is refutable: it checks
that the runtime row has exact length `k`, then tests subpatterns `p1 ... pk`
left to right against element type `T` under the ordinary admissibility and
pattern-demand rules (so matching `row[any]` against `{* a=any b=any}` checks
length without bypassing `any` extraction). Tuple patterns alone never exhaust
`row[T]`; a catch-all arm or fallback is required.

**Pattern demand and test order.** Test ordinary refutable patterns from left
to right, depth first, stopping at the first mismatch. Complete the required
tests for a component before moving to the next component; a failed component
does not demand later components. A wildcard position introduces no demand on
its field. This does not remove demand needed to inspect an enclosing shape,
or demand already required by the selected calling convention or explicit `;`.

Keep irrefutable destructuring lazy when its bindings are unused. Introducing
such bindings alone does not force the value or its fields; strictness and
explicit demand still apply. In a strict body, an irrefutable `> PAT value`
introduction forces `value` shallowly (like `=`) without forcing unused
destructured fields. When a binding is used, demand what is needed to
obtain that component. This applies to irrefutable introductions and function
parameter destructuring. Pattern evaluation failures propagate; they do not
count as mismatches. Guards still run only after the whole pattern succeeds.

These rules do not weaken the separate full-NF-before-validation contract for
typed pail projection. Dynamic narrowing remains deferred under A01. This
selection does not additionally require named-constant references to be known
at compile time; the admissible-reference boundary remains an A02 follow-up.

**Arm order and coverage:** try arms top to bottom; the first complete
pattern match wins. If an inner pattern fails, continue with the next arm.
Arms may share an outer constructor while matching different payload cases.
Once an arm matches, evaluate its body; a failure in that body is not a pattern
mismatch and does not retry later arms.

Reject provably unreachable arms, including arms completely covered by earlier
patterns. Analyze nested patterns, not merely repeated outer constructor keys.
Overlapping arms are allowed when the later arm still covers possible cases.
A match without a fallback must be provably exhaustive for the scrutinee's
type. If any possible input may fall through, or coverage cannot be established,
reject it and require more covering arms or a fallback. With a fallback, failure
to match all arms selects that fallback. These are compile-time requirements;
the recursive coverage algorithm and diagnostics remain implementation work
under **D08**.

Support recursive nesting of tuple and constructor patterns.
For example, `{* x=nat {* y=nat z=nat}}` destructures both tuple levels and binds all three
names. Constructor payloads can themselves contain constructor or tuple patterns;
users need not write a separate match merely to inspect the next level. Check
the pattern structure and types recursively. Successful binders retain the scope
of the containing pattern form; adding nesting does not expose them outside
that scope. Unguarded introductions and function parameters require provably
irrefutable patterns, as specified below.

**Value patterns:** allow named constants and all selected non-floating literal
families from section 4—naturals, `bool` (`./true`, `./false`), text literals
(cord, tape, span, and page), symbols, non-floating aura literals, and path
literals—including inside nested tuple and constructor patterns. Literal
patterns use the scrutinee's expected type under the selected literal
elaboration rules (for example, `"hello"` or `'foo` matches the corresponding
tagged `iota` on an `iota` scrutinee). Match by typed value equality, tested
left to right, depth first, stopping at the first mismatch: equality is defined
for finite data types—`nat` and its aura refinements, `bool`, tuples, nominal
records (comparing nominal brand, specialization, and fields), sums, `row[T]`,
and `pin[T]` (comparing pinned contents) when every component type is also
equality-eligible. Reject value-pattern equality on functions, `any`, `pail`,
and containers whose components include them. The selected source ordering,
reachability, exhaustiveness, and irrefutability rules also apply to these
patterns. `> ./true` and `> ./false` together exhaust `bool`; a finite set of
literals cannot exhaust an unrestricted `nat`, `str`, or `path` input, so add a
covering catch-all or fallback. Equal literal/constant values must be considered
when checking whether an earlier pattern covers a later one.

Computed expressions in patterns are excluded for 1.0: a pattern cannot directly
call a function or perform a calculation to produce its comparison value. Named
constant references in tuple patterns use parentheses: `(* limit value)` matches
constants, whereas `{* x=nat y=nat}` introduces typed bindings. Curly tuple types
are used everywhere. Constructor patterns use the same distinction below.
Standalone pattern spelling and match-guard rules are selected below. Their
implementation and conformance checks are tracked under **D08**.

**Constructor delimiters:** curly constructor patterns describe payload
types and use faced entries for bindings. `{./some value=nat}` matches the
`some` constructor and binds its natural payload as `value`; a qualified head
works too, as in `{goo/semantic/image _ src=str}`. Existing `_` wildcard entries
remain non-binding wildcards. Nested curly tuple/constructor patterns are allowed,
such as `{./some {* first=nat second=nat}}`.

Parenthesized constructor patterns compare against constant payloads:
`(./some limit)` matches `some` containing the named constant `limit`, and does
not introduce a binding. In ordinary value expressions, the same parentheses
still construct values. Direct computed-expression patterns remain excluded.
An unresolved payload constant is an error rather than an implicit binder.
This supersedes constructor binding patterns such as `(./some value)`; use the
curly faced form instead. Nullary constructors such as `./none` keep their
existing spelling because there are no payload bindings to distinguish.

**Implementation gap:** the inspected elaborator rejects nested variant binder
nodes. Recursive nesting is now a required target feature, not evidence of
current compiler support. Implement and test recursive tuple, constructor, and
mixed patterns, plus the selected literal and named-constant tests, before
claiming 1.0 conformance. See **D08**.

**Standalone patterns:** in pattern position, a bare name such as
`limit` refers to a named constant and tests typed value equality. `{nat}` is a
type-only pattern and introduces no name. `value=nat` matches the type and binds
`value`. `_` matches anything without binding. Unresolved constant names are
errors, never implicit new binders. Apply these rules to standalone pattern
positions, including introductions, propagation payloads, and parameter patterns;
function parameters and unguarded introductions still require irrefutability.

For example, write `< value=nat source` to bind a successful natural payload,
and `\ value=nat BODY` to introduce a named parameter. A bare constant parameter
pattern is only admissible when its inability to fail can be established.
Declaration names, generic binder lists, and the explicit local binding form
`= name expression` continue to introduce names directly; those name positions
are not standalone match patterns. This decision does not add computed-expression
patterns or alter value-expression name resolution.

**Inferred binding types:** `name=_` introduces a binding whose type
must be uniquely inferred from the available typing context. It is allowed in
standalone, tuple, and constructor binding patterns, including parameters and
propagation payloads. For example, `{./some value=_}` infers the payload type
from the matched optional, while a callback may use `\ item=_ BODY` when its
expected function type determines the parameter. Reject an unresolved or
ambiguous binding type and require an explicit annotation instead.

The underscore in `name=_` is an inference request, not an `any` type or a
runtime wildcard test. A standalone `_` remains a wildcard that binds nothing.
Existing irrefutability, scope, and recursive-signature rules still apply;
this syntax does not authorize inference through recursive signature cycles.
Complete explicit generic argument lists still cannot contain inference holes.

**Binding uniqueness:** reject duplicate binding names within one
pattern, including across nested tuple and constructor subpatterns, and across
an entire function parameter list. Both explicit and inferred faces introduce
bindings: `{* x=_ x=_}` and `\ x=nat x=nat BODY` are errors. Repetition does
not imply an equality test or a later binding overriding an earlier one.
Repeated `_` wildcards remain valid because they bind nothing. Repeated constant
references, such as `(* limit limit)`, also remain valid and compare each value
against the constant. Separate match arms have separate binding scopes and may
reuse names. This rule does not change ordinary shadowing between distinct
lexical scopes or sequential local bindings.

**Match-guard syntax:** attach a parenthesized guard expression to a
pattern with `&`: `> {./some n=_}&(gt n 10)`. Match the pattern first; its
bindings are in scope in the guard. The guard expression must have type `bool`
or `nat` (including aura refinements that widen to `nat`), using the same
truthiness rule as `?` conditions: true selects the arm/continuation, while
false continues to the next arm (or selects `ELSE` in `> PAT&(guard) value ELSE`).
The guard is an ordinary expression, so function calls are allowed here even
though computed comparison-value patterns are not. Guards are allowed on any
refutable pattern shape in `?` match arms and in `> PAT&(guard) value ELSE`
(never on irrefutable `> PAT value`, `=`, `<`, or function parameters),
subject to pinned `Rex.Tree2` grouping (use grouping such as
`{n=_}&(gt n 10)` if tight `=` and `&` would otherwise misgroup). This
contextual use of `&` does not change sum-type declarations.

```foil
? value
  > {./some n=_}&(gt n 10)
    "large"
  > {./some n=_}
    "small"
  > ./none
    "missing"
```

The Haskell/reference Rex parser groups the curly pattern and parenthesized guard
as the two operands of tight `&`; the arm body stays separate. This confirms
surface grouping, not compiler support.

**Guard evaluation and coverage:** evaluate the guard exactly once each
time its arm is reached and its pattern successfully matches; do not evaluate
it after a pattern mismatch. False continues to the next arm. An evaluation
error propagates rather than being treated as false or retrying another arm.

For coverage, conservatively treat every guarded arm as potentially failing.
Unguarded arms or a fallback must cover every possible input; complementary
predicates do not establish exhaustiveness. A guarded arm does not by itself
make later arms unreachable, although an earlier covering unguarded arm can
make a guarded arm unreachable. The selected rejection of provably unreachable
arms still applies. Implement and test these rules under **D08**.

### 9.3 Introduction and fallback

`> PAT value ELSE` followed by a body selects that body
with the pattern's binders in scope on success; otherwise it selects `ELSE`.
`PAT` may carry a `&(guard)` guard; failing the guard selects `ELSE` just like
a pattern mismatch.
The failure expression is an operand of `>`; the success body follows as its
continuation. The baseline alias `?>` is removed from the target language.

Standalone `> PAT value` followed by a body lowers to local introduction.
Adding an indented failure expression makes it a guarded introduction.
**Irrefutability:** a pattern in an unguarded introduction or a function
parameter must be provably unable to fail for its input type. Check this
recursively through nested tuple and constructor patterns. If irrefutability
cannot be established, reject the binding; do not silently insert a runtime
pattern-match failure. Use a match or an introduction with an explicit fallback
when failure is possible.

For example, `{* x=nat y=nat}` is irrefutable for `{* nat nat}`, while
`{./some value=T}` is refutable for `maybe[T]` because `./none` is possible.
The same rule applies to named functions and lambdas. Irrefutability concerns
pattern mismatch, not whether evaluating the input terminates or raises an error.
The baseline's limited local-binding path must be extended to implement these
recursive checks.

**Predicate removal:** Reject executable `?=` and `!?=` forms in
Foil 1.0. Express pattern tests as ordinary matches returning booleans, or call
ordinary predicate helpers. Negate helper results with `not` when needed.
Preserve the documentation doctest marker `' ?= ...`; it remains tooling
metadata and is not an executable expression. Migration must distinguish
executable syntax from documentation text rather than replacing every `?=`.

For example, a boolean test for an optional payload becomes:

```foil
? value
  > {./some _}
    ./true
  ./false
```

The baseline parser lowers the removed predicates to a match with `1`/`0`
results. Preserve that meaning when migrating existing code; pattern bindings
remain local to their arm.


### 9.4 Failure propagation

`< PAT source` followed by a body binds the success payload and continues,
or reconstructs the failure in the expected result type. It requires a
declared or otherwise supplied result goal at that position.

```foil
+ increment_result
  \ source=either[nat nat]
  ^ either[nat nat]
  < value=nat source
  | ./ok | inc value
```

For `either`, success is `ok` and failure is `err`. `PAT` must be provably
irrefutable for the success payload type under the recursive irrefutability
rules of section 9.3. An optional indented mapper of function type
`{\ E1 ^ E2}` transforms the error payload before reconstruction in the
expected result type:

```foil
< value=nat source
  \ err=nat | nat/show err
| ./ok | inc value
```

The mapper expression is evaluated only on the `./err` path (even in a strict
body). For `maybe`, success is `some`, failure is `none`, and a mapper is
rejected.

`<` is restricted to the builtin `either` and `maybe`
families. An `either` source propagates into an expected `either` result with
a compatible error payload, after applying the optional mapper. A `maybe`
source propagates into an expected `maybe` result. Success payload types may
differ between source and result because the continuation computes the result.
Transparent aliases of these builtin types are accepted. Resolve the builtin
family by type identity, not its visible spelling: shadowing `either` or naming
custom members `ok`/`err` or `some`/`none` does not grant propagation support.
User-defined sums require an explicit match.

**Implementation gap:** the current elaborator recognizes member names in the
viewed sum and checks for a corresponding failure member in the result. Replace
that structural recognition with builtin-family validation for both source and
result; see **D08**. Existing member-based sum compatibility is otherwise unchanged.

## 10 Bindings and recursion

`=` introduces one or more sequential local bindings (`name value`,
`name=T value`, or `PAT value` pairs). Each initializer sees earlier bindings
and the outer scope, not its own new name or later bindings. Reusing a name
shadows the earlier binding in the continuation. The explicit local binding
forms `= name expression` and `= name=T expression` introduce `name` directly.
For destructuring, the target uses curly tuple or single-record type patterns
with faced entries (`_`, wildcards, and nested patterns included) and must pass
the same recursive irrefutability check as unguarded `> PAT value`
introductions (section 9.3). Bracket destructuring and implicit bare-name
pattern binders describe the baseline rather than the selected 1.0 notation.

**Local evaluation:** in a strict body, evaluate each `=` initializer
eagerly in source order before continuing, even if the name is never used.
A failure or divergence prevents subsequent initializers and the continuation
from executing. In a lazy body, defer initialization until demanded and share
the result across uses; an unused initializer need not run. Explicit demand
can force a lazy initializer earlier. Shadowing and lexical visibility are
unchanged by the convention, and repeated references do not re-execute an
initializer in either convention.

```foil
= first 3
  second (inc first)
| add first second
```

**Self-reference forms.** Retain `| _ args` and the equivalent
`(_ args...)` as calls to the innermost lexically enclosing function or `%` loop.
`(_)` obtains that self function as a value. Capturing it in a local before
entering a nested lambda preserves access to the outer self; self references
inside the nested lambda instead refer to that lambda. A captured self value
retains its function's environment, specialization, calling convention, and
explicit strict-parameter behavior under the ordinary function-value rules.

Reject these self-reference forms outside an enclosing function or loop.
Pattern `_` remains a non-binding wildcard, and the `_` in `name=_` remains an
inferred-type placeholder. Retaining self reference does not make local `=`
bindings recursively scoped or relax the selected recursive signature and
generic-recursion restrictions.

`% name=T initial ... BODY` creates a loop with at least one faced parameter.
Initializers are elaborated in the outer scope, as parallel call arguments;
they cannot see the newly introduced loop parameters. Self calls re-enter
the loop.

**Limited loop inference.** `%` loops may infer parameter types
from their initializers and result types from nonrecursive exits using the
selected branch inference rules. This is a limited exception to the general
recursive-function annotation requirement, not inference through a recursive
cycle. Check recursive re-entry arguments against the established loop parameter
types. If the permitted inference does not determine a required type, require
an annotation rather than defaulting to `any`.

A known return type is required when a recursive result is used in further
computation or when `(_)` obtains the loop function as a value. Supply that type
by annotation or an already-known expected type; do not infer it through uses of
the recursive result or the captured self value. Named recursive functions retain
their existing explicit-signature rule and the exception for types trivially
supplied by context. Generic-recursion restrictions remain unchanged.

**Natural-literal loop parameter inference.** When a `%` loop
parameter requests inference from an initializer, widen natural singleton types
to `nat` anywhere they occur within the inferred initializer type (not only for
bare natural literals). For example, `% n=_ 0 ...` establishes `n` as `nat`,
and `% p=_ (* 0 0) ...` establishes `p` as `{* nat nat}`, allowing subsequent
iterations to pass other natural values.
The established parameter type remains fixed: check every recursive re-entry
argument against it rather than widening it from recursive calls. An explicit
parameter annotation takes precedence and may retain a singleton constraint;
re-entry must satisfy that constraint. This loop-initializer rule does not
change the selected singleton default for natural literals in other contexts.

## 11 Generics

**No recursion through changing compile-time arguments.** A recursive dependency
must not return to the same declaration with different resolved compile-time
arguments. This includes type arguments, constant value arguments, and arguments
inherited from an owning core. Apply the rule to direct and mutual recursion,
including paths through different specializations of the same core. A change
hidden behind an alias or another declaration is still rejected. Distinct
nonrecursive instantiations remain allowed, and ordinary runtime arguments may
change on recursive calls.

For example, recursion from `walk[T]` to `walk[row[T]]`, or from `walk[n]` to
`walk[(inc n)]` where `n` is a compile-time value parameter, is rejected.
Recursion with the same resolved arguments is allowed even when their source
spellings differ. Use the selected type/value/function argument equality rules.
This restriction also applies to recursive types as specified in section 6.2.

Check recurrence at the declaration level; generating an endless sequence of
fresh specialization nodes must not evade the rule. Explicit signatures and
potentially terminating specialization sequences do not provide exceptions.
Enforcement is independent of optional `specialise` optimization and the deferred
gas policy. Recursive cycles across core boundaries remain independently excluded.

**Deferred higher-kinded parameters.** For 1.0, a type parameter denotes a
complete type, such as `nat`, `row[nat]`, or a type expression using enclosing
parameters. It cannot denote an unapplied type constructor such as `row` for
later application as `F[nat]`. Reject higher-kinded parameter declarations and
uses; no kind-annotation syntax is introduced. Ordinary generic declarations
such as `row`, `list`, and `maybe` remain available with complete arguments,
as do nested applications such as `row[list[nat]]`. This does not change the
separate support for compile-time value parameters or ordinary function values.

**Declaration-level generics:** Keep generic parameters on declarations
for 1.0, using the selected `!`/`!!` scopes. Defer first-class polymorphism:
function parameters, record fields, and returned or stored function values do
not introduce their own universal generic binders. A generic declaration may
be instantiated independently at different uses, but a passed/stored/returned
function value has one instantiated function type at that use, explicitly or
through ordinary inference. That type may refer to generic parameters of the
enclosing declaration; it need not be a closed concrete type at source level.
The receiver cannot independently specialize that one function value at multiple
types. No hypothetical locally quantified `{! ...}` function-type syntax is
introduced. Ordinary callbacks, curried functions, and generic declarations
remain supported.

For example, a declaration with `! a` may take `f={\ a ^ a}` and `value=a`;
`a` belongs to the enclosing declaration, not to `f`. It cannot use the same
`f` as both a natural and string function within that invocation. This exclusion
is separate from deferred runtime checking of function values obtained from
`any` or `pail`.

The baseline `(@ a b)` binder becomes `! a b`,
scoped to one body. The baseline `(@@ a b)` binder becomes `!! a b`, scoped
over the owning declaration and its descendants. Both use unparenthesized
rune forms. A type variable is referenced as bare `a`, not `!a`. The new `@`
continues to define a type body within a `+` declaration; it is not a generic
binder.

**Generic binder names:** reject lexical shadowing of an in-scope
generic parameter by a new generic binder. An enclosing `!! a` therefore
prevents a nested `! a` or `!! a`; choose a distinct name instead. Reject
repeated names within one binder list, such as `! a a` or `!! a a`. These
rules apply to type and compile-time constant parameters, including collisions
between the two kinds. Inheriting an existing parameter is not a new binding,
and separate scopes may reuse a name when neither binder is in the other's
scope. This restriction does not change ordinary local-value shadowing.

**Generic arity:** preserve declared generic parameters and their
order, even when unused. This applies to type and compile-time constant
parameters introduced by `!` and `!!`; do not shrink a declaration's source-level
generic interface based on which parameters its implementation uses. For example,
a function declaring `! a b` retains two positions for explicit specialization,
such as `keep[nat str]`, even if only `a` occurs in its signature and body.
The compiler may erase unused parameters internally where semantics permit,
but must preserve the source interface and selected specialization identities.
This does not duplicate inherited core arguments after a member's slash:
`core[A]/member[B]` retains the selected separation of core and member parameters.
Unused parameters do not disappear merely because they cannot be inferred.

**Ordinary-call inference:** infer type parameters from ordinary
argument types and the expected result type when those constraints uniquely
determine them. When inferring a generic type parameter from argument types
without a more specific expected constant type, widen natural singleton types
to `nat` (so `| make_maybe 42` infers `maybe[nat]` rather than an invariant
`maybe[42]`). Require explicit specialization for any parameter left
undetermined; there are no defaults for unused parameters. For a `keep` function
with `! a b` and a value argument of type `a`, the value can determine `a` but
not unused `b`, so a caller needs an explicit specialization such as
`keep[nat str]`.

Compile-time constant parameters must be supplied explicitly for 1.0, unless
already fixed by the enclosing specialization. Do not infer their values from
ordinary call arguments or the expected result type. This decision covers
ordinary generic calls. External core arguments are explicitly required under
section 3, with a revisit after implementation.

**Explicit lists:** an explicit generic argument list must be complete
for the specialization it addresses, in declared parameter order. Without
brackets, use the selected inference rules; with brackets, supply every parameter
not already fixed by the enclosing specialization. No omitted trailing arguments
or inference placeholders are supported in 1.0. For a function declaring
`! a b`, `f[nat str]` is complete; `f[nat]` is rejected rather than inferring
`b` or producing a partially specialized generic function. Already-fixed core
arguments are not repeated in the member list: `core[A]/member[B]` retains
separate complete lists for core and member parameters. These rules apply to
explicit type, function, and core specialization, with the single syntax-sugar
exception of prefix partial application on plain transparent alias declarations
without explicit `!`/`!!` binders (section 6.3). Ordinary value-argument
currying and optional partial evaluation under `specialise` remain unchanged.

**Non-core `!!` children and generated helpers:** for a non-core declaration
parameterized with `!!` (such as a generic record `box` or sum `maybe`),
explicit specialization of its child declarations and generated helpers uses the
same parent-before-slash form as cores and `row[T]/empty`: for example,
`box[nat]/value`, `box[nat]/set_value`, `box[nat]/try_from_pail`,
`maybe[nat]/some`, `maybe[nat]/none`, `maybe[nat]/is_some`, and
`maybe[nat]/try_some` (followed by `/member[B]` if the child introduces its own
parameters). Unlike external core selection, omitting brackets on a non-core
`!!` child or generated helper (such as `| box/value b` or `| maybe/some 42`)
uses ordinary-call inference to determine the parent's type parameters whenever
uniquely determined by call arguments and expected result type.

A faced binder denotes a compile-time constant, for example
`!! a compare={\ a a ^ nat}`. Core parameters use this declaration-wide scope
and are compile-time only. Specialization fixes the core's parameter arguments
for its selectors and recursive member references. Distinct specializations
give distinct identities to types declared inside the core; runtime erasure
or unused-parameter pruning must not merge those identities. Conversely, the
same core definition and the same arguments give the same member types.
Importing or aliasing that specialization preserves identity. Argument equality
uses the selected rules in section 3: resolved type identity, equal typed data,
and function code identity plus equal constant captures. Source spelling and
optional specialization optimizations do not change that equality. Concrete
canonicalization and branded-application overlay encoding are implementation
work; section 6.4 defines identity across type-definition versions.

**Constant expressions:** explicit specialization may supply any pure
expression evaluable at compile time, including function calls with constant
inputs. Arguments are not limited to literals and named constants. Evaluate
the expression to its typed constant value before applying the selected argument
equality rules. For example, `tagged[nat (add 1 1)]/item` has the same identity
as `tagged[nat 2]/item`, assuming `add` resolves to ordinary pure addition.
Runtime-dependent arguments and effectful computations are rejected; constant
inputs alone do not make an effectful function admissible. Function values
still require known code and a constant captured environment.

This evaluation is required for explicit specialization, independently of
whether `~ specialise` or `~~ specialise` is present or the optional optimization
is performed. It must produce a compile-time argument rather than defer that
argument to runtime.

**Responsibility boundary:** runtime-level sandboxing enforces the
compile-time purity requirement. Foil 1.0 does not require a separate restricted
evaluator, effect annotations, or static purity analysis. The sandbox's mechanism
and enforcement policy belong to the runtime, outside this language contract.
The selected pure constant-expression semantics remain unchanged.
Compile-time evaluation failure and resource-limit policy are deferred pending
settled gas semantics. No finite/configurable evaluation budget, accounting rule,
or exhaustion diagnostic is selected by this draft.

Specimen 17 includes `tagged`, with `!! a tag=nat` and an `item` record
containing `value=a`. The `item` types in `tagged[nat 1]` and `tagged[nat 2]`
must be distinct despite having identical field layouts and despite `tag`
being unused by the record body. Selectors are spelled `tagged[nat 1]/item`
and `tagged[nat 2]/item`. The member-generic call head
`tagged[nat 1]/pair[str]` fixes `a=nat` and `tag=1` on the core, then `b=str`
on `pair`; its `:/make` call stays in `tagged[nat 1]`. Two references to `tagged[nat 1]` must share
the same `item` type, including through different import aliases. This is a target conformance requirement,
not a claim about the current compiler.

Conformance cases must cover structural and higher-order generic arguments,
constant specialization, and the recursive restrictions above. Internal erasure
or materialization must preserve the declared interface and type identities.

## 12 Evaluation and explicit demand

**Evaluation order:** follow PLAN's evaluation order. On entry to a
CBV function, evaluate its arguments left to right before executing its body,
then force the body's result before returning. This adds the selected CBV
entry/result boundary to PLAN evaluation; it does not introduce a separate
source-level order for arbitrary expression traversal. Application and partial
application follow PLAN, subject to the selected Foil spelling equivalences.
Local `=` initializers are eager and evaluated in source order in strict
bodies; in lazy bodies they are demand-driven and shared.

Foil is lazy by default. Passing an argument or introducing a local does not
by itself demand its value. A local initializer is shared rather than
re-executed separately at each reference. Selecting a branch does not evaluate
the other branch. Constructing a record does not deeply force its fields.

**Explicit strict parameters.** Retain parameter demand markers,
as in `\ ;x=nat y=nat`. On entry to the original function body, force marked
parameters in declaration order, even when the body does not use them. In a
lazy function, unmarked parameters remain lazy; the markers do not switch the
body to strict evaluation. Partial application alone does not force marked
parameters or enter the body. A failed demand prevents body execution. Use the
existing shallow PLAN demand, not recursive normalization of argument contents.
In a strict function, all arguments are already forced left to right on entry,
so parameter markers are redundant and do not reorder or repeat evaluation.
Markers remain properties of the callable through function values and partial
application; they do not become part of its function type.

**Caller-side explicit demand.** Retain marked call operands,
as in `| f ;(expensive x) y`. When the containing application is evaluated,
force marked operands left to right at their call boundary, even if the callee
is lazy and would ignore them. When an application chain continues into a
returned function (such as `g(a ;b)` or `g(a)(;b)` for `g : {\ A ^ {\ B ^ C}}`),
marked operands for the inner call (`;b`) are forced at that inner call boundary
after `g(a)` produces the returned callable; both spellings behave identically.
This demand also occurs when the application only produces a partially applied
function; it does not wait for entry to the original function body. In contrast,
a strict parameter waits for that body entry. An entirely unused lazy application
remains unevaluated, including its marked operands. Use shallow PLAN demand;
a failed demand prevents the application from proceeding. Already evaluated
arguments remain shared rather than being recomputed on later body entry.
This explicit call-site request applies independently of caller and callee
conventions, without changing the callee's body convention. The selected curried
spelling equivalences still apply; parentheses alone cannot change demand.

**Strict local binding spellings.** Retain both `= ;x=T expr`
and `= x=T ;expr` with identical demand semantics. When execution reaches the
binding, force its shared initializer before continuing, even in a lazy body
and even if the bound name is unused. Demand is shallow; it does not recursively
normalize fields or container elements. Marking both the binder and initializer
does not evaluate the initializer twice. A failed demand prevents the
continuation. In a strict body, either marker is redundant with eager local
initialization and does not reorder or repeat evaluation. A strict binding
inside an entirely unused lazy computation does not cause that computation to
run; the rule applies when the binding itself is reached.

**Tuple and row element demand.** Retain explicit demand markers
on tuple and row elements, as in `* ;(compute x) y`. When the construction is
demanded, force marked elements shallowly from left to right; unmarked elements
remain lazy.
An entirely unused construction does not force its marked elements. A marker
does not request recursive normalization of the element's fields or contents,
or make the whole structure deeply strict. A failed marked-element demand
prevents the demanded construction from completing. Evaluated elements remain
shared rather than being recomputed on later access. This selects element
markers without changing the surrounding strict/lazy evaluation rules.

**Standalone sequencing and terminal demand.** Retain standalone
`;` in both forms. With a continuation, shallowly demand the expression, discard
its result, then evaluate the continuation; a failed demand prevents continuation.
Without a continuation, `;expr` shallowly demands and returns the same value.
Neither form recursively normalizes fields or container contents. These demands
run only when the enclosing computation is evaluated: placing either form inside
an entirely unused lazy computation does not cause that computation to run.
This is executable demand syntax, distinct from Rex semicolon argument-block
layout; use the parsed grouping to distinguish those roles.

The implementation baseline uses `;` and the runtime's shallow `Seq` semantics
for explicit demand. Target demand rules must respect the curried application
equivalence in section 7; syntax-only regrouping of applications must not change
effects. The selected demand forms below must obey that equivalence; baseline
implementation tests are evidence to check, not an exception to the target rules:

| Form | Required boundary |
| --- | --- |
| `= ;x=T expr` | Demand the shared initializer before continuing |
| `= x ;expr` | Demand the initializer before continuing |
| `(f ;expr)` | Demand this operand at this call boundary, even if ignored |
| `\ ;x=T y=U BODY` | Demand `x` on entry to the original function body |
| `; expr` followed by `BODY` | Demand `expr`, then evaluate the continuation |
| final `;expr` | Demand and return the expression |

Marking both a binder and its initializer does not duplicate the initializer.
Marked parameters are demanded in declaration order. A parameter marker does
not run the body during partial application; an operand marker at the partial
call itself does demand that operand. A failed demand prevents its following
continuation. Demand inside an unused lazy initializer remains unused.

Demand is shallow: demanding a row does not recursively demand its fields.
An explicitly marked row field is demanded when its row construction is
demanded, even though unmarked fields remain lazy. Argument subexpressions retain their grouping, but parenthesis placement
alone cannot change demand across equivalent curried calls. Historical tests in
[foil-strict-tests.rvr](src/reaver/foil-strict-tests.rvr) and the trace comparisons
in [x/strict-let-check](x/strict-let-check) provide implementation evidence to
check against these rules.

For example, when `callee` declares `\ ;x=nat y=nat`, the call
`(callee (tick 1) ;(tick 2))` demands `tick 2` at the call boundary before
demanding `tick 1` on entry to `callee`. This ordering is observable; lexical
argument order alone does not describe it.

A semicolon used by Rex as a multiline argument-block introducer is not a
demand marker or statement terminator. Its syntactic role depends on Rex
grouping. Evaluation follows PLAN's demand order; ordinary lazy operands are
not independently assigned a source-order evaluation rule. Explicit demand
provides sequencing where needed. Host-effect mechanisms remain runtime-owned;
optimizations must preserve the selected observable demand behavior.

### 12.1 Compiler directives

`~` attaches a directive locally to a declaration;
`~ strict` governs the declaration's own body—including `%` loops and inline
lambdas written inside that body—but does not propagate into nested `+`
declarations or nested cores. When `~ strict` or `~~ strict` governs a record
or sum declaration, its generated constructor and generated helpers (`T/x`,
`T/set_x`, `T/over_x`, `S/is_case`, `S/try_case`, `S/read_str`) use CBV;
`T/try_from_pail` still demands its input pail to NF regardless. The comma-separated form `~ strict,specialise` remains valid.
Declaration directives come first in the body, immediately after the `+`
header:

```foil
+ example
  ~ strict,specialise
  \ x=nat
  ^ nat
  x
```

**Declaration-header order:** After `+`, require declaration directives,
then documentation, then generic binders, then the body. Omit absent stages;
`!` and `!!` occupy the generic-binder stage, and when a declaration uses both,
`!!` must precede `!`. Do not move documentation before present directives, or
place directives after binders or the body. This order applies to record, sum,
alias, function, and core declarations without changing the scope of their
binders or directives.

```foil
+ identity
  ~ specialise
  ' Return the supplied value.
  ! a
  \ value=a
  ^ a
  value
```

**Broader scope:** use `~~ strict` to apply CBV throughout the
annotated declaration and its nested definitions, including nested lambdas,
member functions, and nested cores. In a declaration, put it first in the body:

```foil
+ arithmetic
  ~~ strict
  |>
    + increment
      \ n=nat
      ^ nat
      | inc n
  |<
```

At file top level, `~~ strict` marks the whole file CBV, including nested
definitions. It is a file directive and needs no enclosing `+` declaration:

```foil
~~ strict

+ increment
  \ n=nat
  ^ nat
  | inc n
```

The scope follows source containment, not the runtime call graph. A file-level
directive does not change separately defined imported code.

**Lazy overrides:** `~ lazy` selects CBN locally for a declaration;
`~~ lazy` selects CBN for that declaration and its nested definitions. At file
top level, `~~ lazy` selects CBN for the whole file. Declaration-local and
inherited directives use the same placement rules as their strict counterparts.
The nearest applicable directive wins. A local `~` override changes only its
own declaration and does not change the convention inherited by child
definitions; those continue to inherit the nearest enclosing `~~` directive.

| Enclosing directive | Directive on a nested declaration | Nested declaration | Its descendants without further overrides |
| --- | --- | --- | --- |
| `~~ strict` | `~ lazy` | CBN | CBV |
| `~~ strict` | `~~ lazy` | CBN | CBN |
| `~~ lazy` | `~ strict` | CBV | CBN |
| `~~ lazy` | `~~ strict` | CBV | CBV |

`strict` and `lazy` targeting the same scope conflict and must be rejected,
regardless of directive order. For example, `~ strict,lazy` and
`~~ strict,lazy` are errors; opposite choices at enclosing and nested scopes
are permitted overrides. `specialise` uses the same local/inherited scope
forms, with its optimization contract specified below.

**Directive-name validation:** Reject unknown directive names in both
`~` and `~~`; for example, `~ strcit` is an error rather than a silent no-op.
Repeated identical flags are idempotent, including `strict`, `lazy`, and
`specialise`: `~ strict,strict` has the same effect as `~ strict`. This applies
within a list and to repeated flags targeting the same scope. Repetition does
not change local versus inherited scope. Opposing `strict` and `lazy` flags
at the same scope remain errors regardless of order or repetition.


**Directive-list syntax:** Separate flags with commas and no whitespace
on either side of a comma. `~ strict,specialise` and `~ specialise,strict` are
equivalent; `~ strict, specialise`, `~ strict ,specialise`, and space-separated
`~ strict specialise` are errors. Reject empty entries, including leading,
repeated, and trailing commas. Flag order has no semantic effect. The same rules
apply to `~~`; identical repetitions remain idempotent and same-scope strict/lazy
conflicts remain errors regardless of order.

**Meaning of `strict`:** switch the calling convention within the
annotated body from call-by-name (CBN) to call-by-value (CBV). Follow PLAN's
well-defined evaluation order. On entry to a CBV function, evaluate the
arguments left to right, execute the body, and force the result before returning.
This policy governs the annotated function's entry/result boundaries and
evaluation of its body, including eager locals. Calls made by that body still
use each callee's argument convention, as specified below.

The entry sequence must complete before body execution; failure or divergence
while forcing an argument prevents later arguments and the body from running.
The result is forced at the return boundary. Application and partial
application use PLAN behavior; no separate rule forces arguments merely
because a source spelling adds another pair of parentheses. Equivalent
`f(a b)`, `f(a)(b)`, and `(f a b)` must still agree.

The default is non-strict/lazy, with shared bindings; CBN terminology does
not remove that sharing. Local initializers are eager in source order in strict bodies, and
lazy/shared in lazy bodies.

**Mixed-convention calls:**

| Caller body | Callee | Boundary behavior |
| --- | --- | --- |
| Strict | Lazy | Arguments follow the lazy callee's demand; the caller forces the returned result, not all arguments upfront. |
| Lazy | Strict | The callee evaluates arguments left to right on entry and forces its result before returning. |

The callee's convention governs argument evaluation regardless of caller mode.
Calling a function does not change the convention used inside its body. Values
already evaluated are not recomputed. A lazy callee can leave an unused argument
unevaluated even when called by strict code; forcing its result demands only
what is needed to produce that result. Explicit eager local bindings in strict bodies
remain eager, including when their values are later passed to a lazy function.
Function types omit strictness as specified in section 5.1; the convention
travels with the function value through storage, return, callbacks, and partial
application. The rules apply to function values and callbacks as well as direct named calls. Calls continue
to follow PLAN application behavior and the chosen currying equivalences.
Exact lowering and interaction with explicit `;` still need verification.
The force operation must be tied precisely to PLAN evaluation; this decision
does not specify an additional recursive deep traversal of value contents.
Existing PLAN [application and execution](src/hs/Plan.hs) and its `Seq`, `Seq2`,
and `Seq3` primitives provide implementation reference points, not evidence
that Foil already implements the selected directive.

**Meaning of `specialise`:** a semantics-preserving optimization
request, not a requirement. The compiler may specialize when useful
compile-time information is available, or decline without error when it cannot
specialize usefully or when code growth or compilation work would be excessive.
The requested transformation is **partial evaluation with known constant
arguments**, including ordinary value arguments and constant function/lambda
arguments, not only explicit generic parameters. Substitute the known arguments
into the function and partially evaluate it, leaving residual code taking the
remaining dynamic arguments. For example, a known constant lambda in:

```foil
| map (\ x=nat | inc x) xs
```

can produce the residual application:

```foil
| map_constant_lambda xs
```

**Function-constant rule:** for 1.0, both a function's code and its
captured environment must be known constant before it counts as a constant
argument for this partial evaluation. Knowing the lambda's source or code
alone is insufficient. For example, `\ x=nat | add offset x` qualifies only when
`offset` is known constant as well. If it captures a runtime `offset`, the
callback remains a dynamic argument; other known arguments may still drive
specialization. Captured values must not be forced merely to discover whether
they are constant. Partial specialization of a known code body with a dynamic
capture environment is outside this selected 1.0 request contract; independent
semantics-preserving optimizations are not prohibited.

Here `map_constant_lambda` is an illustrative generated helper with that
callback specialized into it, not a required public declaration or helper name.
The optimization applies both to saturated calls and to partial/curried calls.
If `k` is the known constant callback, `map(k xs)`, `map(k)(xs)`, and
`(map k xs)` must expose the same specialization opportunity. A partial
application `map(k)` can become the residual function that later accepts `xs`;
constants learned at later application stages can support further partial
evaluation. Currying alone is not a reason to miss known constant arguments.
The request remains optional under the selected optimization contract; this
specifies what it asks the compiler to do, not a guaranteed generated name,
code shape, or specialization count.

Any specialization must preserve observable behavior, including demand,
effects, termination behavior, and type identity. It does not authorize
forcing a lazy computation earlier or executing effects at compile time.
Explicit source instantiation such as `core[T]/member[U]` retains its
language-level meaning even if the compiler performs no requested optimization.
**Specialization scope:** `~ specialise` requests optimization for
this declaration only. `~~ specialise` extends the request through this
declaration and its nested definitions, including member functions and nested
cores. At file top level, `~~ specialise` applies the request across the whole
file without changing separately defined imports. Declaration directives
retain their first-body-item placement. The request remains optional at every
scope: marking a core or file does not require every member to be specialized.
Constant discovery, representation, residual-code reuse, specialization limits,
and optimizer budgets are implementation choices. They must preserve semantics
and must not turn an optional request into a program-acceptance requirement.

Directive lists use commas without surrounding whitespace and have no
order-dependent meaning, as specified above. Implementation and conformance
work remain under **D15**, with effect guarantees in **D10** and grouping in
**D14**. No implementation or optimization guarantee is inferred
solely from recognizing these directive names.

### 12.2 Failure and protected evaluation

**Exception mechanism:** Retain the `try` primop as the explicit
exception-handling mechanism; do not add separate language-level `try`/`catch`
syntax for 1.0. The current source environment exposes this primop as `Try`;
the user's reference to `try` does not by itself select a spelling change.
Runtime failures propagate unless enclosed by an applicable primop boundary.
There is no implicit conversion of failures into `either`/`maybe`, and a guard
failure does not silently select a later arm. Ordinary explicit result handling
and `<` propagation remain available.

`Try` takes a function and its input, returning
`either[any T]` for result type `T`; its adapter preserves the caught payload as
`any`. Existing native-I/O tests cover successful evaluation, retained thrown
payloads, and failures in nested result contents. Reconcile the adapter with the
selected specialized system brands and checked `any`.

**`Try` result demand.** `Try` is lazy in its input argument so that failures
in computing that input occur inside the protected region even when called from
a strict (`~ strict` or `~~ strict`) caller. Run the supplied function on its
input inside the protected PLAN evaluation and demand its returned value to
normal form before producing `./ok`. Failures caught by PLAN `Try` during that normalization,
including failures in nested result contents, produce `./err`; they must not
escape later because a success wrapper was returned before demanding the result. The protection covers this invocation and result normalization, not
future applications of a returned function. Follow PLAN normal-form semantics
rather than treating functions as calls to execute during normalization.

The exact set of catchable failures belongs to the runtime profile; gas-related
behavior remains deferred. This does not promise catch-all host failure recovery
or rollback of effects.

## 13 Reflection and runtime operations

**Static type reflection.** Retain `(^ expression)` as static,
non-evaluating type reflection, distinct from `^ T BODY`. Only the one-operand
parenthesized form reflects, and its operand elaborates strictly in value
position; reflect its assigned static type without executing the operand at
runtime, including in strict code. For a non-empty record `point`, `(^ point)`
therefore reflects its constructor function type `{\ nat nat ^ point}` rather
than the record type `point` itself (reflect `point` through a value expression
of type `point`); type-only declarations with no value binding are not valid
operands. If `x` has static type `any`, `(^ x)` reflects `any`, not the
concrete type of its hidden value. Type errors and unresolved names in the
operand remain errors; non-evaluation is not permission to reflect ill-typed
code. Compile-time elaboration still performs the work required by the selected
type and specialization rules.

Preserve the already-selected nominal path/version identities, specialization
distinctions, alias equivalence, and canonical identity representation. This
decision standardizes an expression's semantics, not a reflection API catalogue
or concrete descriptor encoding, and requires no general runtime schema resolver.

Reflection must preserve the identity of types declared
within specialized cores. Different specializations must remain distinguishable
and repeated specializations with the same definition and arguments must agree.
The branded application records the specialization overlay. This requirement
does not change type reflection into evaluation of its operand.

**Shared identity representation:** applied-brand type arguments use
canonical descriptors shared with reflection's type-identity information
(section 6.4). Preserve alias equivalence and exact nominal specialization
identity independently of source spelling or compiler-local IDs. This does not
freeze the existing descriptor layout or enable function-value validation.

Nominal descriptors use finite identity-and-argument references rather than
embedded recursive definitions. Reflection does not require a general runtime
schema resolver. A01 separately defers namespace-backed pail entry validation.
Definition inspection may use compiler-available information; reflecting
a type does not promise automatic runtime fetching of its schema.

Descriptor byte layouts, raw representation APIs, brand codecs, pin formats,
and native operation signatures are runtime/implementation matters, except for
observable language rules explicitly fixed above. No portable universal equality
API or host-operation inventory is introduced by this specification.

## 14 Excluded builder extension

Defer builder activation and its associated DSL. The
existing `~ namespace` activation, `~.`, `~|`, `~#`, and builder-local iteration
are not part of the 1.0 contract. No replacement activation or coexistence
grammar is required for this release. `~` is allocated to compiler directives.

This is a specification scope decision; the baseline parser still implements
the extension in [foil-builder.rvr](src/reaver/foil-builder.rvr). A future
extension can define its own grammar and compatibility policy. Ordinary typed
loops and library calls that construct nodes, fields, and rows remain in scope
as uses of the core language. The production corpus includes such UI calls to
exercise core syntax without depending on builder activation.

## 15 Diagnostics and unsupported forms

A compiler must reject generated-name collisions (reporting both sources),
generic binders shadowing in-scope generic parameters, duplicate names within
a generic binder list, duplicate bindings within a pattern or function parameter
list, recursive type cycles that revisit a declaration with different resolved
compile-time arguments (types or values, including inherited core arguments),
cycles made entirely of sums and transparent aliases,
non-pail sum alternatives, distinct runtime-indistinguishable sum alternatives,
zero-argument functions and function types, empty sums (bare `&`), unnamed fields in `@` records, recursive value initialization, recursive cycles across
core boundaries, attempts to reopen a core, unresolved names, missing imports,
import cycles,
duplicate local declaration paths, incompatible checked types, bad arities,
unsupported pattern binders, unguarded introduction or function-parameter
patterns whose irrefutability cannot be established, matches that may fall through
without a fallback,
provably unreachable match arms, malformed specialization, and uses of required expected
type information that cannot be resolved. A syntactically recognized form is
not necessarily an implemented expression.

Floating-point literal codecs (`0fs...` and `0fd...`) are explicitly deferred
beyond 1.0; their aura types and fixed-brand iota cases remain.

Known unsupported or retired forms include `.#`, `.%`, `##`, nested imports
inside `+` declarations or `|>` cores,
old `$ [fields]` row declarations, old function-type spellings, deprecated percent text literal aliases, `|` loops with
`>` parameters, `||`, and `&&`. Recursive local value bindings are rejected. Computed expressions in patterns are excluded for 1.0;
selected literal and named-constant patterns still require implementation. Reference-Rex
tape/span/page strings are selected for 1.0 and require elaborator support. Nested tuple
and constructor patterns are selected for 1.0 but still require implementation;
they are not excluded target forms. Structural `$tag` variants, including
payload-bearing forms, are removed from 1.0 alongside the separately retired
`$ [fields]` declaration. Migrate iotas and selected system types to registered
fixed nominal brands in the reserved `[2^16, 2^32)` range.

The implementation accumulates located per-declaration diagnostics and can
retain healthy declarations for tooling. Successful partial elaboration is
not successful compilation of the module. Exact error text and internal
diagnostic tuple layouts are outside the language contract.

## 16 Status, deferrals, and conformance

The previous 1.0 decision queue is complete. The final
[implementation-readiness audit](note/foil-1.0-final-audit.md) identifies seven
clarifications A01–A07. A01 is deferred pending namespace-backed `any` to `pail`
validation; A04–A07 are incorporated in the relevant sections; A02 pattern demand and A03 recursion are also selected.
Only named-constant pattern eligibility remains an unselected A02 follow-up.
Unselected recommendations are not rules. The pinned Rex/literal
profile and the selected requirements above remain in force; the explicit
deferrals below remain deferred. This is not a claim that the current compiler
accepts or executes the contract. Compiler algorithms and test cases are not
automatically new design approvals.

### Explicit deferrals and exclusions

| Topic | Boundary |
| --- | --- |
| Dynamic `any` to `pail` validation and narrowing patterns | Deferred A01; planned injected syscall reads the whole namespace to obtain the pail type and validate entry. The previous brand-only entry contract is superseded. |
| Runtime aura validation | No representation-only versus per-aura predicate policy is selected for typed projection. Literal codecs do not settle it. |
| Recursive brand omission | Deferred D16; finite nominal descriptors do not authorize omitting brands from runtime values. |
| Compile-time gas/failure policy | Deferred pending runtime gas semantics; no budget/accounting/exhaustion contract is selected. |
| External core argument inference | Explicit complete core arguments are required now; revisit usability after implementation. |
| Manifest-supplied parametric imports | Deferred; the three specified import modes are the 1.0 forms. |
| Runtime cores | Runtime parameters, captures, and whole-core values are outside 1.0; individual members may be values. |
| Polymorphism | First-class polymorphism, higher-kinded parameters, and type-changing recursive instantiation are outside 1.0. |
| Dynamic function validation | Unsupported projection targets requiring function checks are rejected; no general function extraction from `any`. |
| Zero-argument functions | Excluded; ordinary values, zero-field records, and empty tuples remain. |
| Floating-point literals | Excluded; `rs`/`rd` types and registry entries remain. |
| Builders and API standardization | Builder activation is excluded; no minimum builtin/library or reflection API catalogue is required. |

Runtime sandboxing, PLAN failure categories, namespace path/version uniqueness,
and host services remain runtime/kernel responsibilities. Concrete descriptor
and overlay encodings, optimizer strategy, and diagnostics are implementation
work subject to the selected observable rules. None is another pending design
approval. The aura and gas policies above remain explicit limitations of this
contract; consolidation does not silently supply defaults for them.

### Implementation acceptance

Before claiming compiler conformance:

1. Implement the selected grammar and semantics, including reference-Rex parity,
   codecs, calls and demand, cores, brands, checked projection, and patterns.
2. Assemble a versioned conformance manifest covering acceptance, rejection,
   typing, identity, publication, values, and observable demand traces. Document
   its runtime/library environment without standardizing an API inventory.
3. Execute it against the release compiler/runtime. Verify equivalent call
   spellings, optimized/unoptimized behavior, atomic publication failure, and
   the explicit exclusion boundaries as well as successful examples.
4. Update compiler-facing guidance such as `FOIL_CONTEXT.md` and source generators
   with the implementation so they do not reintroduce retired syntax or semantics.

The [specimen check report](note/foil-1.0-specimens/CHECKS.md) covers reference-Rex
parsing and static preservation/style checks. It does not establish typechecking,
execution, or full parity with the pinned reference at every parser entry point.
The compiler-suite attempt on 2026-11-26 stopped before tests because `wisp` was
unavailable. The evidence map below identifies baseline sources/tests; it does
not report a successful 1.0 compiler-suite run. Historical excerpts are preserved
in the sample workbooks, separate from the target contract.

## Appendix A Evidence map

| Topic | Implementation | Existing test evidence |
| --- | --- | --- |
| Rex tokens and grouping | [rex.rvr](src/reaver/rex.rvr), [foil-rex.rvr](src/reaver/foil-rex.rvr) | [rex-tests](src/reaver/rex-tests.rvr), [foil-rex-tests](src/reaver/foil-rex-tests.rvr) |
| Surface forms | [foil-sast.rvr](src/reaver/foil-sast.rvr), [foil-surface.rvr](src/reaver/foil-surface.rvr) | [foil-sast-tests](src/reaver/foil-sast-tests.rvr) |
| Imports and declarations | [foil-new-env.rvr](src/reaver/foil-new-env.rvr), [foil-source.rvr](src/reaver/foil-source.rvr) | [visibility](src/reaver/foil-new-env-visibility-tests.rvr), [environment](src/reaver/foil-new-env-tests.rvr) |
| Types and generic arguments | [foil-new-types.rvr](src/reaver/foil-new-types.rvr) | [type-kernel tests](src/reaver/foil-new-types-tests.rvr) |
| Elaboration and matching | [foil-new-elab.rvr](src/reaver/foil-new-elab.rvr) | [elaborator tests](src/reaver/foil-new-elab-tests.rvr), [integration](src/reaver/foil-integration-tests.rvr) |
| Builtin vocabulary | [foil-type-core.rvr](src/reaver/foil-type-core.rvr), [foil-builtins.rvr](src/reaver/foil-builtins.rvr) | [type-core tests](src/reaver/foil-type-core-tests.rvr), [system-core tests](src/reaver/foil-system-core-tests.rvr) |
| Auras and paths | [quip.rvr](src/reaver/quip.rvr), [sys/types.foil](src/foil/sys/types.foil) | [quip-tests](src/reaver/quip-tests.rvr), [type-kernel aura cases](src/reaver/foil-new-types-tests.rvr) |
| Definition identity | [foil-context.rvr](src/reaver/foil-context.rvr), [shrine-brand.rvr](src/reaver/shrine-brand.rvr) | [context](src/reaver/foil-context-tests.rvr), [context compilation](src/reaver/foil-context-compile-tests.rvr) |
| Lowering and explicit demand | [foil-lower.rvr](src/reaver/foil-lower.rvr) | [strict tests](src/reaver/foil-strict-tests.rvr), [strict-let-check](x/strict-let-check) |
| Reflection | [foil-new-elab.rvr](src/reaver/foil-new-elab.rvr), [foil-type-core.rvr](src/reaver/foil-type-core.rvr) | [elaborator reflection cases](src/reaver/foil-new-elab-tests.rvr), [reflected data](src/reaver/foil-reflected-data-tests.rvr) |
| Builders (excluded baseline extension) | [foil-builder.rvr](src/reaver/foil-builder.rvr) | [builder tests](src/reaver/foil-builder-tests.rvr), [Weft fixture](src/foil/test_fixtures/weft_builder_tests.foil) |

## Appendix B Documentary provenance

The starting references were [FOIL_CONTEXT.md](FOIL_CONTEXT.md),
[the source-layer guide](src/foil/README.md), and
[the style guide](style-guide.md). Historical references were read from Git:
`71ec176a^:doc/foil-semantics.md`, `71ec176a^:doc/getting-started.md`, and
`71ec176a^:doc/PAPERCUTS.md`. They are historical evidence, not current normative
sources. Their obsolete commands and grammar were not restored as current docs.

Material reconciliations include transitive, source-ordered import overlays
instead of collision-only merging; `%` loops; expression receivers; explicit compilation contexts and
versioned brands instead of `/boot` path cords; aura atoms and `iota` instead
of a universal quoted `quip` value; shallow demand; equivalent curried application spellings; and recursive typed
and constant patterns. Baseline limitations are evidence for implementation
work, not exceptions to the selected contract.
