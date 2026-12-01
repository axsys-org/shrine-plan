# Foil 1.0 primer for aesthetics review

Foil is a typed, expression-oriented language being prepared for its first
stable specification. This review concerns how its selected source notation
reads: whether a reader can see argument boundaries, follow control flow,
distinguish types from values, and scan substantial functions comfortably.
No prior knowledge of Foil or its design discussion is assumed.

Read this primer with the [rewritten specimens](foil-1.0-new-style-specimens.md).
That workbook contains every example in full, with expandable originals.
The index below also links directly to the editable `.foil` files. If sending
this to another reviewer, include the workbook and the `foil-1.0-specimens/`
directory with this primer, preserving their relative locations.

The set contains 17 production-derived excerpts and one supplementary syntax
probe. It intentionally includes long, repetitive code: state updates, codecs,
UI construction, generated APIs, and text assembly. Some rewrites introduce
local bindings as well as changing notation. Assess those two contributions
separately when comparing them with the originals.

Foil 1.0 freezes only the language contract, including the selected import,
publication, type-identity, and primitive semantics. Host runtime APIs and
application libraries are outside that release boundary; their appearance in
production specimens does not make their APIs part of the language specification.
PLAN remains the selected evaluation substrate.

Static type reflection uses `(^ expression)`: type-check the operand normally,
then reflect its assigned static type without executing it at runtime, even in
strict code. A value typed `any` reflects as `any`; reflection does not inspect
its hidden runtime type. Ill-typed operands still fail compilation. Selected
nominal/version/specialization identities and alias equivalence remain intact.
This does not standardize a reflection API or descriptor encoding.

API standardization is excluded from Foil 1.0: there is no required minimum
builtin/library catalogue. The proposed API inventory is withdrawn. Existing
selected language semantics and compiler-generated member rules remain in force;
conformance tests document their environment without freezing it as a language API.


## Enough language to read the examples

Foil currently targets the PLAN runtime and is used in Shrine applications.
For this review, the important properties are lazy shared bindings, immutable
values, positional calls, and explicit demand for effects. A function body
returns an expression; there is no separate return statement. A sequence of
bindings leads to a final expression. Declaration values are evaluated to NF
at compile time; local bindings retain the strict/lazy rules below. Functions
require at least one parameter; zero-field records and empty tuples remain values.

Its surface notation is Rex. A **rune** is a punctuation token such as `+`,
`=`, or `|`. A **tall** form uses a rune and layout to group its operands. A
**wide** form puts an expression inside parentheses on one line. Indentation
carries structure; moving a line can change which expression receives it.
The selected parser dialect is Haskell/reference Rex (`Rex.Tree2`), pinned by
the [Rex/literal profile](foil-1.0-rex-literal-profile.md).

Every declaration starts with `+`. Its body determines what it defines:

```foil
+ point
  @ x=nat y=nat

+ move_x
  \ amount=nat p=point
  ^ point
  | point (add amount p.x) p.y
```

`point` is a record type with two fields. `move_x` is a function taking an
amount and a point, returning another point. The final line calls the record
constructor with a computed first argument and the original `y` field.
The `@` belongs inside the declaration; it never replaces the `+` header.

| Notation | Reading |
| --- | --- |
| `+ name` | Declare a value, function, type, or namespace; nested declarations extend the enclosing name. |
| `@ field=T other=U` | Define a record with named fields only; lone `@` defines a named zero-field record. Use tuples for unnamed positional values. |
| `& A B` | Define a sum of one or more member types; `& T` is valid, bare `&` is rejected. Its declaration still uses `+`. |
| `\ x=T y=U` | Introduce function parameters and their types; a lambda need not have a declaration name. |
| `^ T` | State the result type or check an expression against a type. |
| `= name expression` | Bind a local value. A later binding of the same name shadows the earlier one. |
| `\| f a b` | Apply `f` to positional arguments `a` and `b`. |
| `? condition yes` followed by `no` | Choose one expression. `0` is false; nonzero is true. |
| `? value` with `>` arms | Match a value against the listed cases. |
| `> pattern value fallback` | Introduce names on a successful match; otherwise use the fallback. In a match arm, `>` separates the pattern from its result instead. |
| `< name=T source` | Unwrap a successful result and continue; propagate the corresponding failure. Common results are `maybe[T]` and `either[E T]`. |
| `% name=T initial ...` | Introduce a loop with state parameters; `name=_` requests inference from its initializer. |
| `_` | In a call, the innermost function or loop's self reference; in a pattern, a discarded value. |
| `; expression` | Explicitly demand an expression before continuing. Semicolons also occur in marked operands and parameters. |
| `! a b` | Bind generic parameters for one body; reference variables as bare names. No binder parentheses. |
| `!! a tag=nat` | Bind a type parameter and a compile-time constant over the declaration and its descendants. No binder parentheses. |
| `~ strict,specialise` | Local compiler directives, first in a declaration body. `strict` switches its body from CBN to CBV without automatic inheritance by nested definitions. |
| `~~ strict` | CBV for a declaration and its nested definitions; at file top level, CBV for the whole file. |
| `~ lazy` / `~~ lazy` | CBN with the same local / inherited scope rules. The nearest applicable directive wins. |
| `~ specialise` / `~~ specialise` | Optional optimization request for this declaration / its nested definitions, or the whole file when `~~ specialise` is top-level. |
| `\|>` and `\|<` | Form a declaration body compiling to a named, mutually recursive core; close that body. Nested declarations become selectors beneath the core. |
| `' explanatory text` | A documentation/comment line. Attached quoted tokens have other meanings. |

Local bindings are eager in source order in strict bodies, and lazy/shared
in lazy bodies. An unused strict initializer still runs; an unused lazy one
need not run. Repeated `= next ...` lines shadow names: each initializer sees
the preceding binding of that name rather than mutating it. Explicit `;` and `Seq[T]` expressions matter when reading
validation, errors, and effects; a rewrite must account for their ordering.

### Types and names

`nat`, `str`, and `bool` are scalar types. `row[T]` is a homogeneous array,
`maybe[T]` is an optional result, and `either[E T]` is a failure-or-success
result. `{\ T U ^ R}` describes a function from two arguments to a result; `^`
separates the result inside the braces. Nested function results remain inside
the outer braces: `{\ nat str ^ {\ bool ^ either[str row[{* nat str}]]}}`.
`f[T]` supplies explicit generic arguments; the same bracket shape also appears
in type applications such as `row[nat]`. Generic binders cannot shadow an
in-scope generic parameter: an inner `! a` under `!! a` is an error. Duplicate
names within one binder list are also errors, for both type and constant
parameters. Inheriting a parameter is allowed; ordinary local-value shadowing
is unchanged. Declared generic parameters retain
their positions and order even when unused: `! a b` still gives two explicit
specialization positions. Internal erasure must not change that source interface
or a core specialization's type identity. Ordinary generic calls infer type
parameters from argument types and expected results when uniquely determined.
Undetermined parameters require explicit specialization; unused ones have no
defaults. Compile-time constants must be explicit unless already fixed by the
enclosing specialization. External core selection requires explicit core
arguments; sibling references keep the current specialization. Revisit external
core explicitness once implementation is finished. Explicit generic lists must
be complete, in declared order, without omitted trailing arguments or inference
placeholders. Already-fixed core arguments are not repeated for a member. Use
inference without brackets; with brackets supply the full list. Ordinary function
currying and optional partial evaluation remain unchanged.

A plain type-expression body defines a transparent alias:

```foil
+ names
  row[str]
```

`names` and `row[str]` are interchangeable, with no new constructor or brand.
Using `@ values=row[str]` as the body instead defines a distinct nominal record.
An alias inside a core still preserves its target's type identity.

Generated names cannot override other declarations or one another. Any
collision at the same qualified path is an error, with both source origins
reported. For example, fields `x` and `set_x` conflict because both generate
`T/set_x`—one as a setter and the other as an accessor.

Sums require at least one member: `& T` is valid, and bare `&` is rejected
for 1.0. A one-member sum remains compatible with its member and can expose
generated sum APIs. Duplicate members are allowed, including through aliases,
generic instantiation, and nested-sum expansion; duplicate checking is removed.
Sum alternatives are concrete nominal record cases (pails), distinguished by
nominal identity after aliases and nested sums are expanded. Bare scalar and
structural tuple types are not sum alternatives. Distinct nominal record members can share a field layout as long as
their runtime identities distinguish them.

Sum compatibility is member-based: differently named sums with the same
member types are interchangeable. A sum can widen to one admitting all its
options; it cannot silently narrow away possible options. Member identity
still matters, so different record types do not become compatible just because
their fields match. Distinct reflected sum identities, including those from
core specialization, do not by themselves prevent member-compatible assignment.

`*` uses different delimiters for types/bindings and values/constants:

| Position | Example | Meaning |
| --- | --- | --- |
| Value | `(* 42 "hello")` | Construct a pair. |
| Type | `{* nat str}` | Describe a pair's element types. |
| Binding pattern | `{* number=nat message=str}` | Match the types and bind both elements. |
| Constant pattern | `(* limit value)` | Compare against two named constants; bind neither name. |
| Empty | `{*}` / `(*)` | Empty tuple type / value or constant pattern. |
| Singleton value/constant | `(* value)` | Construct a singleton or match its constant element. |
| Singleton binding | `{* value=T}` | Bind one tuple element of type `T`. |
| Singleton type | `{* T}` | A one-element tuple, distinct from its element type `T`. |

Use curly tuple types everywhere, including return types and generic arguments.
There is no automatic wrapping or unwrapping. Specimen 17 demonstrates empty
and singleton tuples, faced destructuring, nested bindings, and constant patterns.
In a parenthesized tuple pattern, an unresolved constant name is an error, not a
new binding. Computed expressions remain excluded from patterns.

Tuple and constructor patterns may nest recursively. `{* x=nat {* y=nat z=nat}}` binds
all three names directly, and a constructor payload may contain another tuple
or constructor pattern. Try arms top to bottom; the first complete match wins.
An inner mismatch continues to the next arm. Reject provably unreachable arms,
and require provable exhaustiveness when there is no `else` fallback: a match
that may fall through is an error. Shared outer constructors and partial overlaps
are allowed if later arms remain reachable. A selected body's failure does not
retry other arms. Unguarded introductions and function parameters require patterns
proven unable to fail for their input types, recursively through nested patterns.
A known pair of naturals permits `{* x=nat y=nat}`; `maybe[T]` does not permit unguarded
`{./some value=T}` because `./none` is possible. Use a match or an explicit fallback
for refutable patterns. Named constants and natural-number, string, and symbol
literal patterns are allowed, including nested ones, and match by typed value
equality. Computed expressions inside patterns are excluded for 1.0. These rules
require elaborator work. Constructors use the same curly-type/faced-binding rule:
`{./some value=nat}` binds a payload, while `(./some limit)` matches a payload
equal to the named constant `limit`. Qualified heads work too:
`{goo/semantic/image _ src=str}`. `_` stays a non-binding wildcard; nullary
constructors such as `./none` are unchanged. Mixed nesting can use
`{./some {* first=nat second=nat}}`. Ordinary value construction is unchanged.
Standalone patterns use the same distinction:

| Pattern | Meaning |
| --- | --- |
| `limit` | Match the named constant by typed value equality. |
| `{nat}` | Match the type without binding. |
| `value=nat` | Match the type and bind `value`. |
| `value=_` | Bind `value` with its uniquely inferred type. |
| `_` | Match anything without binding. |

An unresolved constant is an error, not an implicit binder. Parameter and
propagation bindings use faces too, such as `\ value=nat` and
`< value=nat source`. Irrefutability requirements still apply to parameters and
unguarded introductions. Explicit name-introducing forms such as `= name value`
and generic binder lists retain their meaning. Use `name=_` when the matched
input or expected callback signature uniquely determines its type, including
`{./some value=_}` and `{* key=_ value=_}`. Missing or ambiguous types require
an annotation; `_` here is not `any`. Recursive-signature requirements still
apply, and explicit generic argument lists still forbid inference holes.
Binding names must be unique throughout one pattern and throughout a function
parameter list, including nested subpatterns. `{* x=_ x=_}` is an error;
repeated `_` wildcards and constant references such as `(* limit limit)` remain
valid. Separate match arms may reuse names.

### Names, literals, and identity

`record.field` reads a field; `record.method(args)` passes the receiver last.
Method lookup searches the receiver's type/alias namespace and then its target,
without a global-function fallback. Bare names resolve normally; an unknown name
is an error, not an implicit field lookup. Imported names are transitive and
ordered: later imports override earlier ones. Own declarations outrank imports;
builtins have the lowest priority and are shadowable. Prefixes cover an import's
whole transitive namespace without leaking unprefixed names.

| Spelling | Meaning |
| --- | --- |
| `,/child` | Child of the current declaration |
| `:/sibling` | Sibling of the current declaration; preserves current core specialization |
| `./some` | Constructor selected from the expected type; all bare constructors use `./name` |
| `'/foo/bar` | Static path value; use it instead of `['foo 'bar]` |
| `-@ '/lib/text 42` | Pinned absolute module revision |
| `-* '/lib/text` | Floating absolute import, resolved from the compilation snapshot |
| `-~ :/text` | Relative import, publication unit first and snapshot second |

A module revision and a type version are different things. A type at `P/foo`
starts at version 1 and retains it when its normalized schema is unchanged.
Republishing a file alone does not change its types. Field names/order/types and
generic parameter order matter; sum order and duplicate alternatives do not.
Publication units are atomic. Nominal identity includes path, type version, and
specialization; equal layouts alone do not make distinct records interchangeable.

Generic branded types are invariant: converting `maybe[nat]` to `maybe[any]`
requires explicit matching and reconstruction. Rows, pins, and same-arity tuples
permit component widening without copying or forcing. A tuple can widen to a row
when all its elements fit; the reverse requires checked length and elements.
Sums use member compatibility, preserving the identity of their nominal members.
Helpers are generated once per resolved member using that member's declared
name, even through aliases. Different members generating the same name still
cause a collision error.

Literals use the expected type where supplied: `= text=str "hello"` builds a
text atom, while `= segment=iota "hello"` builds a branded text iota. Existing
values require explicit conversion. Defaults are `str`, `sym`, natural singleton
types, and `path`; numeric joins can widen to `nat`. Conditions use zero as false
and nonzero as true. `./false` and `./true` are 0 and 1; `'0.n` and `'0.y` use
the same polarity for aura `f`.

The profile includes ordinary quoted strings and reference tape/span/page forms,
with literal backslashes rather than C escapes. It also retains canonical
non-floating aura codecs, including timestamps and durations. Deprecated percent
text aliases and floating-point literal codecs are excluded. Source is valid
UTF-8 with CRLF normalized to LF, including literal line breaks. Syntax uses
spaces and ASCII word identifiers; literal/documentation text may contain
Unicode and tabs. The profile gives the exact parser revision and codec boundary.

### Matches, rows, and demand

A guard attaches to its pattern with tight `&`:

```foil
? value
  > {./some n=_}&(gt n 10)
    "large"
  > {./some n=_}
    "small"
  > ./none
    "missing"
```

Pattern tests run left to right, depth first, and stop at the first mismatch.
Wildcard fields add no demand. Unused irrefutable destructuring stays lazy,
subject to strictness and explicit demand; typed pail projection retains its
separate full-normalization rule.

The guard runs once after its pattern matches, with its bindings in scope.
False moves to the next arm; errors propagate. Guards do not establish coverage.
Reject provably unreachable arms and matches that could fall through without a
fallback. `< value=_ source` propagates only builtin `maybe`/`either` failure,
reconstructing it at the expected result type; custom sums need explicit matches.

Nonempty `[a b]` literals infer a homogeneous row or check against an expected
`row[T]`. Tall `*` constructs a row at a row goal and otherwise a tuple. Write
`row[T]/empty` for an empty row, never `[]`; `(*)` remains the empty tuple and
`'/` the empty path. If branch or row inference cannot determine a type, add an
annotation; there is no automatic fallback to `any` or `row[any]`.

`any` accepts values without wrapping or forcing. Extraction is checked through
`any/to_nat`, `any/to_pin`, and `any/to_pail`, each returning a `maybe` result.
Typed pail projection normalizes the input before checking nominal identity and
fields, stopping at the first mismatch. The `any` to `pail` entry validator is
deferred: the intended design injects a syscall to read the whole namespace,
retrieve the pail type, and validate entry. The earlier brand-only entry rule
is superseded. Function validation is excluded; runtime
aura validation remains explicitly deferred. These rules do not turn annotations
into arbitrary unchecked casts.

A function value retains its calling convention. A lazy callee controls argument
demand even in strict code; a strict caller forces the returned result. Strict
callees force arguments left to right on body entry and then force the result.
Strictness is absent from function types. Ordinary lazy `and` and `or` retain
short-circuiting; `not` is ordinary negation. There is no executable `||` or `&&`.

| Explicit demand | When it runs |
| --- | --- |
| `\ ;x=T` | On entry to the original function body, not partial application alone |
| `\| f ;(compute x)` | When the application is evaluated, including a partial application |
| `= ;x=T expr` / `= x=T ;expr` | Before continuing past the reached binding, even if `x` is unused |
| `* ;(compute x) y` | When the construction is demanded; unmarked elements remain lazy |
| `; expr` then a continuation | Demand the expression, discard its result, then continue |
| Terminal `;expr` | Demand and return the value |

These demands are shallow PLAN demands, not recursive normalization. An entirely
unused lazy computation does not run its embedded demand forms. Failed demands
stop their continuation, and shared results are not recomputed. The `try` primop
(current binding `Try`) instead demands its result to NF inside the protected
region before returning success. The runtime defines catchable failures.

## Calls and layout

The notation examples in this section use schematic function and value names.
The selected call equivalences are:

```foil
| f a b
f(a b)
f(a)(b)
(f a b)
```

All four denote the same curried application. This does not make `f (g a) b`
equivalent to passing `g` and `a` as separate arguments. Likewise,
`| foo.bar baz`, `foo.bar(baz)`, and `(foo.bar baz)` denote the same method call.
The alternate spellings deliberately appear in specimen 17.

Prefer `|` for calls, even on one line:

```foil
= text | render item
= packet | json/str | render item
| f (g a) b
```

The second binding passes the result of `render item` to `json/str`. When an
operand needs parentheses, use plain `(g a)`, without an extra call rune.
Wide parenthesized forms stay on one line. Use tall layout or a named local
value when an expression needs several lines.

### Continuations share a margin

Consecutive continuation runes align within their expression, including
inside an indented let value:

```foil
= encoded
  | bat_concat
  | values.map
  \ value=_
  | encode value
```

The map result supplies the argument to `bat_concat`. The lambda supplies the
mapping function. The whole initializer remains indented beneath `=`; the
continuation chain does not move progressively farther right.

### A non-final lambda has its own indentation

When a lambda is followed by another argument, indent it one column beyond
the call rune and return to the call margin for the subsequent argument:

```foil
= context_bytes
  | goo_wire/optional[goo_wire/context]
   \ item=_ | wire_proto/message 17 | goo_wire/context_bytes item
  value.context
```

`value.context` is the second argument to `goo_wire/optional`; it is outside
the lambda. This boundary is an important readability question for the review.

### Independent elements may step back

Multiline collection literals use tall `*`. Independent call-valued elements
can step back one column each to keep them separate without parentheses:

```foil
= offsets=row[nat]
  *
      | add n 1
     | add n 2
    | add n 3
```

Allow at most four one-column backsteps in a run. If more would be required,
parenthesize the whole run and align its elements:

```foil
= offsets=row[nat]
  *
    (add n 1)
    (add n 2)
    (add n 3)
    (add n 4)
    (add n 5)
    (add n 6)
```

These layouts express independent elements. They have a different grouping
from the aligned continuation chain above. Static paths use `'/foo/bar`
instead of `['foo 'bar]`; the dynamic path examples retain their expressions.

## Cores and review boundaries

A declaration whose body is `|>` defines a mutually recursive core; `|<` closes
it. Nested declarations are public selectors beneath its path. Specimen 17's
`parity` core exposes `parity/even` and `parity/odd`. Cores are closed: later
code cannot add members. Members are visible regardless of declaration order;
local bindings remain sequential. Nested cores are allowed, but recursive cycles
across core boundaries and recursive value initialization are excluded.

Core parameters are compile-time only. Specimen 17's `tagged` uses `!! a tag=nat`;
`tagged[nat 1]/item` and `tagged[nat 2]/item` are distinct even if `tag` is unused
in the fields. Repeating the same definition and equal arguments gives the same
type. Equality compares resolved types, typed data, and function code identity
plus constant captures, before optional optimization. Function definition identity
follows the same path/version/specialization model as type identity, preserving
unchanged definitions across republication. Pure calls with constant
inputs may supply compile-time arguments; runtime sandboxing enforces purity.

Core arguments precede the slash; member arguments follow it:
`tagged[nat 1]/pair[str]`. External selection requires complete core arguments;
`:/make` preserves the current specialization. Nested selection can be
`outer[A]/inner[B]/member[C]`. Individual member functions may be passed as values
and retain their recursive environment. Whole-core runtime values are excluded.

Recursive functions require parameter and return types unless trivially supplied
by context. Recursive dependencies must retain all compile-time arguments,
including constant values and inherited core arguments; runtime arguments may
change. Thus `walk[n]` cannot recur through `walk[(inc n)]` when `n` is a
compile-time parameter. `%` loops can infer parameters from initializers and results from
nonrecursive exits; inferred natural-literal initializers widen to `nat`.
Re-entry checks those established types. Capturing `(_)` saves the nearest
lexical function/loop; `_` inside a later lambda refers to that lambda instead.
This explains the saved `me` in specimen 13.

Directives come before documentation, then generic binders, then the body.
`~ strict`/`~ lazy` affect one declaration; `~~ strict`/`~~ lazy` propagate into
nested definitions or across a file at top level. Nearest scope wins. A local
override does not change what descendants inherit. Reject strict/lazy conflicts
at the same scope, unknown flags, and spaces around directive commas. Repeating
an identical flag is harmless.

`~ specialise` and `~~ specialise` use those same scopes. They request optional,
semantics-preserving partial evaluation of known constant arguments, including
saturated and curried calls. A function is constant only when its code and
captures are known constant. The compiler may decline; the specimens show
placement, not proof that optimization ran. Production rewrites do not add
`strict` directives.

The [specification](../FOIL_1_0_SPEC.md) holds the full contract. The
[decision register](../FOIL_1_0_DECISIONS.md) records selected rules and the
[final audit clarifications](foil-1.0-final-audit.md), with explicit deferrals
including runtime aura validation, recursive brand
omission, and compile-time gas/failure policy. Concrete encoding, parser parity,
and optimization algorithms are implementation work. Builder activation and API
standardization are outside 1.0. Aesthetics criticism of selected choices is
still useful: show the reading problem and a concrete alternative.

Specimen 5 is only part of a `goo_wire` core; its full membership must be assembled
in one owning body before compilation. Specimen 8 deliberately moves its reviewed
declarations beneath `namespace_access`. These are review excerpts, not complete
runnable modules. The targets parse with the cached Haskell/reference parser,
but have not been typechecked or executed by a Foil 1.0 compiler. The pinned
reference profile is selected; full entry-point parity still needs verification.
The [check report](foil-1.0-specimens/CHECKS.md) records the validation boundary.

## Specimen index

For a short pass, read **17** for orientation, then **7, 3, 5, 2, and 10** for
variety. The full list is below. These excerpts omit imports and enclosing
namespaces unless shown; the workbook records their original parents. Read the
new version before opening its baseline, so the comparison does not substitute
for judging whether the new code is understandable on its own.

| No. | Specimen | What it does | Main review focus |
| --- | --- | --- | --- |
| 1 | [Agent commands and state updates](foil-1.0-specimens/01-agent-command.foil) | Command handler for an agent UI | Record updates, validation, explicit demand, and repeated state bindings. |
| 2 | [A complete build transaction](foil-1.0-specimens/02-build-transaction.foil) | Compile and prepare a publication candidate | Long-function navigation, nested lambdas, failure propagation, and tuples. |
| 3 | [An ordinary UI form](foil-1.0-specimens/03-ui-form.foil) | Construct a reply form | Attribute/child structure using ordinary functions. |
| 4 | [JSON fields and conditional extension](foil-1.0-specimens/04-node-json.foil) | Encode a prepared UI node as JSON | Field scanning, conversion helpers, and conditional extensions. |
| 5 | [A recursive record and its codec](foil-1.0-specimens/05-pane-codec.foil) | Define and encode a recursive UI pane | Type bodies, declaration groups, lambda boundaries, and long collections. |
| 6 | [Nested optional decoding](foil-1.0-specimens/06-host-decoder.foil) | Decode an optional host message | Propagation through local blocks and reuse of a binding name. |
| 7 | [Unicode tuples, types, and patterns](foil-1.0-specimens/07-unicode-tuples.foil) | Compute a value from a Hebrew letter table | Tuple values/types/patterns, array specialization, and loop readability. |
| 8 | [Callback types and recursive closure capture](foil-1.0-specimens/08-callback-record.foil) | Wrap a reader while preserving its context | Dense callback signatures and captured functions. |
| 9 | [Nested maps and text assembly](foil-1.0-specimens/09-snapshot-text.foil) | Assemble text from diagnostic snapshots | Nested maps, string fragments, and local factoring. |
| 10 | [The generated 30-argument call](foil-1.0-specimens/10-generated-api.foil) | Forward a generated API request | Thirty positional arguments and visibility of the record-to-argument mapping. |
| 11 | [Numeric errors and ordinary negation](foil-1.0-specimens/11-numeric-errors.foil) | Perform scalar arithmetic with failures | Negation, typed error fallbacks, and explicit demand. |
| 12 | [Continuations inside match arms](foil-1.0-specimens/12-continuations.foil) | Chain a plan through continuations | Match arms containing deferred lambda bodies. |
| 13 | [Recursive namespace traversal](foil-1.0-specimens/13-index-walk.foil) | Walk a namespace index | Nine recursive arguments, tuple patterns, and captured self-reference. |
| 14 | [Parenthesized receiver chains](foil-1.0-specimens/14-renderer-list.foil) | Build a renderer list | Dotted calls and bindings replacing nested receiver parentheses. |
| 15 | [Repeated validation predicates](foil-1.0-specimens/15-path-validation.foil) | Validate path-selection JSON | Repeated predicates, early failures, and Boolean nesting. |
| 16 | [HTML string assembly](foil-1.0-specimens/16-html-fragments.foil) | Assemble a gallery row as HTML text | Literal density, escaping, and the limits of formatting. |
| 17 | [Small syntax probes](foil-1.0-specimens/17-syntax-probes.foil) | Small supplementary syntax probes | Recursion, `!` / `!!` scope, compile-time core parameters and distinct member types, directives, tuples, and call equivalence. |
| 18 | [Production child and sibling anchors](foil-1.0-specimens/18-relative-anchors.foil) | Declare and read Grove tag kinds | Child/sibling anchors, nested declarations, selected `&` sums, and zero-field `@` records. |

## What feedback is useful

Start with the code's first-read behavior. Where did you lose the enclosing
expression, confuse an argument with a continuation, or need to count columns?
Can you distinguish a record definition, tuple type, value, and pattern without
stopping? Can you find the success path, failure exits, and final result in a
long function?

Compare examples as well as individual lines. A convention that helps the
short decoder may be cumbersome in the build transaction. The JSON, UI, and
HTML examples test data density; the generated API tests a large positional
interface. Identify which difficulty comes from notation, which comes from
layout, and which comes from the library or generator's API.

After that first pass, compare the originals. Some improvements come from
introducing named intermediate values. Judge whether those names clarify the
computation or merely expand it. Preserve argument order, collection order,
patterns, and explicit demand in proposed equivalents. Flag any intentional
semantic or API change separately.

For each substantive observation, provide:

1. The specimen number and a line or short excerpt.
2. Your first interpretation, and where it differed from the intended reading.
3. A concrete alternative, with a small code example where possible.
4. The tradeoff: what becomes easier, and what becomes harder or longer.
5. Whether the proposal changes formatting, grammar, or the surrounding API.

A useful overall response identifies the strongest and weakest conventions,
then prioritizes three to five concrete changes. Positive examples matter too:
point out layouts that make scope, data shape, or control flow easy to see.
Familiarity is relevant, but explain the reading operation that a familiar
alternative would improve.
