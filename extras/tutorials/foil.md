# The Foil Tutorial

Foil is a statically typed, expression-oriented functional language that compiles
to PLAN and powers Shrine's namespace runtime, libraries, and applications.

This tutorial teaches Foil from the ground up — starting with writing and
running real code, without making you learn parser theory first. Whenever a
Foil construct depends on indentation or punctuation rules, you will get a
short **Layout note** with only what you need right then. Once you are fluent
in Foil, **Act IV** steps behind the curtain and introduces **Rex**, the tiny
three-node syntax tree that unifies every form you used along the way.

Every runnable Foil example in Acts I–III targets the live Foil 1.0 surface
(`~~ next`) implemented in this repository. A few Foil 1.0 contract features
not yet enabled in phase 1 (`-@`/`-~` imports, `~ strict`/`~~ strict`
directives, `|>`/`|<` cores, and record invariants) are clearly marked as
previews and summarized in [Appendix A](#appendix-a-foil-10-quick-reference).

## Contents

- **Act I: Core Foil**
  - [1. First Steps and Running Foil](#1-first-steps-and-running-foil)
  - [2. Values, Expressions, and Calls](#2-values-expressions-and-calls)
  - [3. Modeling Data: Records, Sums, Tuples, and Rows](#3-modeling-data-records-sums-tuples-and-rows)
  - [4. Pattern Matching, Propagation, and Loops](#4-pattern-matching-propagation-and-loops)
- **Act II: Types, Modules, and the Runtime Model**
  - [5. Generics and Higher-Order Programming](#5-generics-and-higher-order-programming)
  - [6. Modules, Namespaces, and Testing](#6-modules-namespaces-and-testing)
  - [7. Laziness, Explicit Demand, and Failure](#7-laziness-explicit-demand-and-failure)
  - [8. Dynamic Boundaries: `any`, `fit[T]`, `pail`, and Auras](#8-dynamic-boundaries-any-fitt-pail-and-auras)
- **Act III: Capstone**
  - [9. Building a Complete Foil Module](#9-building-a-complete-foil-module)
- **Act IV: Rex Under the Hood**
  - [10. The Rex Tree Model (Why Foil Looks Like This)](#10-the-rex-tree-model-why-foil-looks-like-this)
  - [11. Text Forms, Document Splitting, and Programmatic Rex](#11-text-forms-document-splitting-and-programmatic-rex)
- **Appendices**
  - [Appendix A: Foil 1.0 Quick Reference](#appendix-a-foil-10-quick-reference)
  - [Appendix B: Rex Quick Reference and Parse Modes](#appendix-b-rex-quick-reference-and-parse-modes)

---

## Act I: Core Foil

### 1. First Steps and Running Foil

Here is a complete, runnable Foil module:

```foil
~~ next
-* '/stdlib/base

 + answer
   ^ nat
   42

 + square
   ' Multiply a natural number by itself.
   ' ?= ((square 4) 16)
   \ n=nat
   ^ nat
   | mul n n

 + quad
   ' Apply square twice.
   ' ?= ((quad 2) 16)
   \ n=nat
   ^ nat
   | square (square n)
```

Read it from top to bottom:

- `~~ next` opts the file into the Foil 1.0 syntax and parser rules.
- `-* '/stdlib/base` imports the standard library (basic types, strings, rows,
  `maybe`, `either`, and test helpers).
- `+ name` starts every declaration — constants, functions, types, and
  namespaces alike.
- `answer` is a constant of type `nat` (natural number) with value `42`. You
  reference it as `answer`, never `(answer)`.
- `square` is a function:
  - `' ...` lines are documentation comments. A doc line starting with `?=`
    carries an executable **doctest** (`((square 4) 16)` asserts `square 4`
    equals `16`).
  - `\ n=nat` introduces parameters as `name=type` pairs.
  - `^ nat` states the return type.
  - `| mul n n` calls `mul` with `n` and `n`. Foil is expression-oriented: the
    final expression in a body is its return value, with no `return` keyword.

> **Layout note:** Indent with **spaces only** (tabs are forbidden outside
> string literals). Use two spaces per level under `+`. Name identifiers in
> `snake_case` using ASCII letters, digits, and `_` — hyphens are operators,
> not name characters.

#### Running Foil locally

From the repository root inside the Nix dev shell (`nix develop`, or with
`WISP` set), you have three main tools:

1. **Interactive REPL (`x/repl` or `x/foil`)** — evaluates expressions against
   a chosen module and runs doctests:
   ```sh
   x/repl --module stdlib/base
   ```
   Inside the prompt, `:m MODULE` switches modules, `:c` compiles the current
   module, `:t` runs its `?=` doctests, and `:q` quits.
2. **Module compiler check (`x/foil-check`)** — compiles a module and forces
   every lowered definition (run `x/check` once first to stage the compiler
   template):
   ```sh
   x/foil-check --node 0x11 stdlib/base
   ```
   Pass `FOIL_SRC=/path/to/scratch-src` to check a module outside `src/`.
3. **Style linter (`x/foil-lint`)** — checks line width (≤ 80 columns),
   alignment, and Foil 1.0 style conventions:
   ```sh
   x/foil-lint src/foil/tests/fit.foil
   ```

---

### 2. Values, Expressions, and Calls

#### Scalar types and literals

| Type | Examples | Notes |
| --- | --- | --- |
| `nat` | `0`, `42`, `1000` | Arbitrary-precision natural numbers. Rejects leading zeros like `007`. |
| `bool` | `./true`, `./false` | Distinct built-in type (`0` = false, `1` = true). |
| `str` | `"hello"`, `""` | UTF-8 packed text. **No backslash escapes**: `"\n"` is two characters. Double `""` embeds a quote. |
| `sym` | `'ready`, `'ok` | Quoted symbol identifier. |
| `path` | `'/app/notes`, `'/` | Slash-separated sequence of typed path segments (`row[iota]`). |
| `unit` | `(*)` | Empty tuple; used for ignored parameters. |

#### Local bindings (`=`)

Bind local names with `=`. Local values are immutable; binding the same name
again simply shadows the earlier one.

```foil
 + classify_step
   \ n=nat
   ^ nat
   = doubled | mul n 2
     bumped  | add doubled 1
   | add bumped n
```

You can bind several names under a single `=` by aligning each name under the
first, or start a fresh `=` line. Add a type annotation with `name=type` when
you want to pin an expected type (`= total=nat 0`).

If an initializer spans its own line under a multi-binding `=`, indent it
strictly past the binding name so the next binding returns to the name column:

```foil
   = first
       | add 10 20
     second
       | mul first 2
   second
```

#### Conditionals (`?`) and booleans

`? condition then_expr` is followed by its `else` continuation at the same
margin:

```foil
 + clamp_max
   \ limit=nat x=nat
   ^ nat
   ? (gt x limit) limit
   x
```

Chain multiple conditions cleanly at the same indentation — no nested `else if`
drift:

```foil
 + classify
   \ n=nat
   ^ str
   ? (eq n 0) "zero"
   ? (lt n 10) "small"
   "large"
```

`?` accepts either `bool` or `nat` (`0` is false, nonzero is true). For boolean
combinators, use `not`, `and`, and `or` — both `and` and `or` short-circuit.
There is no `!`, `&&`, or `||` operator.

#### Calls, currying, and UFCS methods

Foil has **no commas** between arguments. All four call spellings below mean
the exact same thing, and functions are curried:

```foil
 + call_styles
   \ x=nat
   ^ nat
   = a | add x 1
     b (add x 2)
     c add(x 3)
     d add(x)(4)
     e x.add(5)
   | add a | add b | add c | add d e
```

Conventions from [style-guide.md](../../style-guide.md):

- Use `| f a b` for top-level or tall calls, and chain tall pipelines with `|`
  (like `| add a | add b ...` above).
- Use plain `(f a b)` when bounding an inline subexpression inside another
  call.
- Use **UFCS dot notation** (`x.add(5)`, `n.inc`, `xs.len`) to call a function
  in the receiver's namespace.

> **Important — UFCS puts the receiver LAST.**
> `recv.method(a b)` desugars to `method a b recv` (resolved in `recv`'s type
> namespace, such as `str/slice`, `row/at`, or `point/sum`).
>
> This is why `str/cat` takes `(suffix prefix)` — so `"unbound: ".cat(name)`
> appends `name` onto `"unbound: "` in natural reading order. Calling
> `(str/cat "unbound: " name)` directly would concatenate them in reverse!

> **Layout note — watch out for `not(f x)`!**
> Placing `(` immediately after a name with no space attaches every item inside
> the parentheses as a separate argument to that function. So `not(f x)` passes
> **two** arguments (`f` and `x`) to `not`, whereas `| not | f x` or
> `(not (f x))` negates the result of `f x`.

---

### 3. Modeling Data: Records, Sums, Tuples, and Rows

#### Nominal records (`@`)

Declare a record type with `+` and list its named fields after `@`:

```foil
 + point
   @ x=nat y=nat

   + sum
     \ p=point
     ^ nat
     | add p.x p.y

   + shift_x
     \ dx=nat p=point
     ^ point
     | p.over_x (add dx)
```

Every record declaration automatically generates:

- **Constructor** in field order: `point 3 4` or `point(3 4)`.
- **Field getters**: `p.x`, `p.y`.
- **Functional setters**: `p.set_x(10)` returns a copy with `x` replaced.
- **Functional updaters**: `p.over_x(inc)` applies a function to `x`.
- **Checked dynamic extractor**: `point/try_from_pail` (covered in Chapter 8).

A lone `@` defines a zero-field marker record:

```foil
 + marker
   @
```

Prefixing a type with `=` autonames the field after the type: `@ =point` is
shorthand for `@ point=point`.

To bypass UFCS method lookup — or to **call a function stored in a record
field** — use double-dot `..`:

```foil
 + handler
   @ cb={\ nat ^ nat}

 + run_handler
   \ h=handler x=nat
   ^ nat
   | h..cb x
```

(Plain `h.cb(x)` would try to call a method `handler/cb` with `x` and `h`;
`h..cb x` reads the `cb` field and calls it with `x`.)

#### Nominal sums (`&`) and relative anchors

Declare a tagged union (sum type) with `&`, listing its member types. Often
each variant is a nested record declared right beneath the sum:

```foil
 + shape
   & ,/dot ,/rect ,/square
   + dot
     @
   + rect
     @ w=nat h=nat
   + square
     @ side=nat

   + area
     \ s=shape
     ^ nat
     ? s
       > ./dot 0
       > {./rect w=_ h=_} (mul w h)
       > {./square side=_} (mul side side)
```

Notice the three relative prefixes — you will see them everywhere in Foil:

| Prefix | Meaning | Example |
| --- | --- | --- |
| `,/` | **Child** of the current declaration | Inside `shape`, `,/rect` means `shape/rect`. |
| `:/` | **Sibling** in the parent namespace | Inside `shape/rect`, `:/dot` means `shape/dot`. |
| `./` | **Expected-type constructor** | Where `shape` is expected, `./dot` means `shape/dot`. |

`./` is especially ergonomic with `bool` (`./true`, `./false`), `maybe`
(`./some 5`, `./none`), and `either` (`./ok 84`, `./err "oops"`). Whenever the
compiler does not yet know the expected type (for example inside an
unspecialized polymorphic call like `equal`), either specialize the call
(`equal[maybe[nat]]`) or name the constructor explicitly (`maybe/some[nat] 5`).

#### Transparent aliases

A `+ name` whose body is simply a type expression defines a transparent alias
(interchangeable with its underlying type, with no new runtime brand):

```foil
 + coords
   {* nat nat}
```

#### Tuples (`{* ...}` and `(* ...)`)

Use tuples for small positional groupings that do not need a nominal record:

- **Type**: `{* nat str}`, named `{* x=nat y=str}`, or empty `{*}` (`unit`).
- **Value**: `(* 7 "hi")`, or `(*)` for empty.
- **Destructuring**: `= {* n=_ s=_} p` binds `n` and `s` with inferred types.

```foil
 + swap_pair
   \ p={* nat str}
   ^ {* str nat}
   = {* n=_ s=_} p
   (* s n)
```

#### Homogeneous rows (`row[T]`)

Rows are indexed, immutable arrays of a single element type `row[T]`:

- Non-empty single-line literal: `[1 2 3]`
- **Empty row**: always `row[T]/empty` (e.g. `row[nat]/empty`). Bare `[]` is
  rejected so every empty row has a known element type.
- **Multiline rows**: use tall `*` instead of spreading `[...]` across lines.

```foil
 + sample_row
   ^ row[nat]
   *
      | add 1 2
     | add 3 4
     5
```

> **Layout note — stepping back inside tall `*`:**
> Look closely at the indentation of `| add 1 2` and `| add 3 4` above: the
> first `|` sits one column further right than the second! Stepping back 1
> column per consecutive `|` call keeps each call as its own element of `*`
> instead of chaining into the previous `|`. Use backstepping for runs of up to
> **four** calls; for longer runs, write aligned plain parenthesized calls
> `(add 1 2)` at the same column instead. (Chapter 10 explains *why* this
> happens.)

Common row methods: `xs.len`, `xs.at(i)`, `xs.snoc(x)`, `xs.take(n)`,
`xs.drop(n)`, `xs.weld(ys)`, `xs.map(f)`, `xs.fold(init f)`, `xs.any(pred)`,
`xs.all(pred)`, and `xs.keep(pred)`.

---

### 4. Pattern Matching, Propagation, and Loops

#### Ordered pattern matching (`?` + `>`)

Match a value against `>` arms indented under `?`:

```foil
   ? s
     > ./dot 0
     > {./rect w=_ h=_} (mul w h)
     > {./square side=_} (mul side side)
```

- Constructor patterns that bind fields use curly braces with `field=_` (type
  inferred) or `field=T` (explicit type), or `_` to discard a field.
- Zero-field constructors match directly (`> ./dot 0`, `> ./none 0`).
- Arms are checked top to bottom; a bare expression (without `>`) after the
  arms acts as a catch-all fallback.

#### Guarded introduction (`> PAT expr fallback`)

When you want to unwrap one case and immediately return a fallback on mismatch,
use `>` directly in a body without indenting the rest of the function:

```foil
 + unwrap_or
   \ fallback=nat m=maybe[nat]
   ^ nat
   > {./some n=_} m fallback
   n
```

Read `> {./some n=_} m fallback` as: *"Match `m` against `{./some n=_}`; if it
fails, evaluate `fallback`; otherwise bind `n` and continue below."*

#### Early-return propagation (`<`)

Inside a function returning `maybe[T]` or `either[E T]`, `< name=_ expr`
unwraps a successful `./some` or `./ok` and automatically short-circuits on
`./none` or `./err`:

```foil
 + add_maybes
   \ a=maybe[nat] b=maybe[nat]
   ^ maybe[nat]
   < x=_ a
   < y=_ b
   | ./some (add x y)

 + add_eithers
   \ a=either[str nat] b=either[str nat]
   ^ either[str nat]
   < x=_ a
   < y=_ b
   | ./ok (add x y)
```

#### Loops (`%`) and self-calls (`_`)

Foil expresses tail recursion directly with `%` loop headers and `_` for the
loop's own self-reference:

```foil
 + sum_to
   \ n=nat
   ^ nat
   % i=nat n acc=nat 0
   ? (eq i 0) acc
   | _ i.dec (add acc i)
```

- `% i=nat n acc=nat 0` declares two loop state variables (`i` initialized to
  `n`, `acc` initialized to `0`).
- Inside the loop body, `_` refers to the innermost loop (outside a loop, `_`
  refers to the enclosing function itself).
- If the loop returns a sum or needs expected types for `./` constructors, add
  a `^ ReturnType` line right after the `%` header.

#### Inline lambdas (`\`)

Anonymous functions use the same `\` rune as named functions, and `name=_`
requests parameter type inference from the surrounding call:

```foil
 + double_all
   \ xs=row[nat]
   ^ row[nat]
   | xs.map (\ n=_ (mul n 2))
```

> **Layout note — non-final lambda arguments:**
> When a multi-line lambda is passed as an argument *before* further arguments,
> indent `\` **one column** past the call's margin; returning to the call's
> margin ends the lambda and supplies the next argument:
>
> ```foil
>  + sum_with_offset
>    \ offset=nat xs=row[nat]
>    ^ nat
>    | row/fold[nat nat] offset
>     \ acc=_ x=_
>     | add acc x
>    xs
> ```
>
> Here `xs` aligns with `|` and is the third argument to `row/fold`, outside
> the lambda.

---

## Act II: Types, Modules, and the Runtime Model

### 5. Generics and Higher-Order Programming

Foil has two generic binder runes — both appear unparenthesized before the
body:

1. **Body-local generics (`! a b`)** — scoped to a single function or
   declaration body:
   ```foil
    + id
      ! a
      \ x=a
      ^ a
      x
   ```
2. **Declaration-tree generics (`!! a b`)** — scoped to a declaration *and* all
   nested declarations inside it:
   ```foil
    + pair
      ' A generic pair of two values.
     !! a b
      @ fst=a snd=b

      + swap
        \ p=pair[a b]
        ^ pair[b a]
        | pair[b a] p.snd p.fst

      + map_fst
        ! c
        \ f={\ a ^ c} p=pair[a b]
        ^ pair[c b]
        | pair[c b] (f p.fst) p.snd
   ```

Rules to keep in mind:

- `!!` always precedes `!` and the body. A nested `!` cannot shadow an
  enclosing `!!` parameter.
- **Function types** are written `{\ A B ^ R}`. Every function takes at least
  one argument (`{\ ^ R}` is rejected; use `unit` for a dummy argument).
- **Explicit specialization** uses square brackets in parameter order:
  `pair[nat str]`, `id[nat]`. When a nested member has its own `!` parameters
  on top of its parent's `!!` parameters, specialize the parent before the
  slash: `maybe[nat]/run[str]`.
- **Argument flipping (`#`)**: prefixing a function with `#` reverses its
  argument order in a saturated call (`#sub 3 10` evaluates `sub 10 3` = `7`).
  This is handy when adapting two-argument functions for pipelines.

> **Layout note — right-aligning `!!`:**
> Look at `!! a b` in `pair` above: it starts one column left of `' ` and `@`
> so the **right edges** of `'`, `!!`, and `@` all land on the same column!
> Chapter 10 explains why Foil aligns mixed-width sibling runes on their right
> edge.

#### Standard container tour

| Container | Import | Use when you need... |
| --- | --- | --- |
| `row[T]` | builtin / `sys/types` | Indexed immutable arrays (`at`, `len`, `map`, `fold`, `weld`) |
| `list[T]` | builtin / `sys/types` | `O(1)` head `cons` accumulation, converted via `.row.rev` |
| `maybe[T]` | builtin / `sys/types` | Optional value (`./some x`, `./none`; combinators `fall`, `run`, `then`) |
| `either[E T]` | builtin / `sys/types` | Typed error result (`./ok x`, `./err e`; combinators `fall`, `run`, `map_err`) |
| `uon[V]` | `stdlib/base` | Ordered map keyed by `iota` (size-balanced BST) |
| `axal[V]` | `sys/types` | Hierarchical path trie mapping `path` to values and subtrees |

---

### 6. Modules, Namespaces, and Testing

#### Files, namespaces, and name lookup

A `.foil` file is a flat bag of top-level imports and `+` declarations — the
filename identifies the module for importing, **not** an automatic prefix on
its declarations.

Nested `+` declarations extend the enclosing path:

```foil
 + math
   + double
     \ n=nat
     ^ nat
     | mul n 2
```

This defines `math/double`. A bodiless `+ math` introduces a pure namespace.
You can reopen an existing namespace (even an imported one like `row` or
`maybe`) to attach fresh helper declarations; redefining an occupied path is an
error.

> **Watch out — no implicit enclosing lookup:**
> Inside `+ math / + point / + sum`, writing `\ p=point` does **not** resolve
> to `math/point`! Foil resolves bare names in local scope, module top level,
> imports, and builtins — it does not climb enclosing namespaces. Write either
> the full path `math/point` or a relative anchor (`:/point` from a sibling,
> `,/child` from a parent).

#### Imports

Imports belong at module top level only (never nested inside `+`):

```foil
~~ next
-* '/stdlib/base
-* '/stdlib/json [at=j]
```

- `-* '/path` imports the named module and its transitive exports. Later
  imports override earlier ones on name collisions.
- `[at=prefix]` mounts the entire imported namespace under `prefix/...` without
  leaking unprefixed names.
- Lookup precedence: lexical bindings (`\`, `=`, `%`, `>`, `<`) > own
  declarations > imports (later wins) > builtins.

> **Coming in full Foil 1.0:** Pinned absolute imports (`-@ '/path REV`),
> sibling-relative imports (`-~ :/name`), and closed, parameterizable cores
> (`|>` / `|<` bodies with compile-time constants like `!! a tag=nat`). See
> [FOIL_1_0_SPEC.md](../../FOIL_1_0_SPEC.md#32-imports-and-visibility).

#### Writing tests

Native Foil tests return a `row[testing/case]` from a top-level `+ tests`
declaration using `stdlib/base`'s `testing` helpers (`testing/nat`,
`testing/text`, `testing/bool`, `testing/true`, `testing/false`, `testing/ok`,
`testing/err`, `testing/some`, `testing/none`):

```foil
 + math_checks
   \ ignored=unit
   ^ row[testing/check]
   *
     (testing/nat "double 4" 8 (math/double 4))
     (testing/true "positive" (gt (math/double 3) 0))

 + tests
   ^ row[testing/case]
   [(testing/case "math" math_checks)]
```

---

### 7. Laziness, Explicit Demand, and Failure

Understanding **when** Foil evaluates expressions prevents subtle bugs:

1. **Local `=` bindings are lazy and shared by default.**
   An unused local never runs, and a binding used multiple times computes only
   once:
   ```foil
    + lazy_demo
      \ flag=bool
      ^ nat
      = unused | Throw "never runs"
      ? flag 1
      2
   ```
   Calling `lazy_demo ./true` returns `1` without ever evaluating `unused`.

2. **Non-function `+` declarations evaluate at compile time.**
   Top-level constants are forced to PLAN normal form when the module compiles,
   even if nothing references them. Function bodies are never run at compile
   time.

3. **Explicit shallow demand (`;`).**
   Use `; expr` before a continuation to force `expr` to weak head normal form
   before evaluating the rest of the body, or `;x=T` on a binder to force it on
   entry:
   ```foil
    + demand_demo
      \ x=nat
      ^ nat
      = forced | add x 1
      ; forced
      | mul forced 2
   ```
   For deeper forcing, `Seq` forces its first argument before returning its
   second, and `DeepSeq` forces a structure completely to normal form.

4. **Protected evaluation (`Try` and `Throw`).**
   `Try f arg` invokes `f arg` and returns `either[any R]`, catching `Throw`
   errors as `./err payload`:
   ```foil
    + safe_throw
      \ flag=bool
      ^ either[any nat]
      | Try
       \ b=bool
       ? b (Throw "boom")
       42
      flag
   ```
   Note that `Try` catches `Throw` failures, **not** fatal runtime faults such
   as integer division by zero (`div n 0`). Always guard zero divisors
   explicitly and return `either` or `maybe` for expected failure modes.

> **Coming in full Foil 1.0:** Local `~ strict` / `~ lazy` / `~ specialise` and
> file/inherited `~~ strict` / `~~ lazy` directives to opt whole declarations
> or modules into call-by-value evaluation, plus boundary-checked record
> invariants (`@ x=nat \ r=_ (gt r.x 0)`).

---

### 8. Dynamic Boundaries: `any`, `fit[T]`, `pail`, and Auras

Static types cover everything inside Foil, but data also arrives from external
inputs, dynamic containers, and Shrine namespace records. Foil provides two
principled mechanisms for crossing that boundary safely.

#### Deep structural validation: `any` and `fit[T]`

Any value can widen implicitly to `any` (e.g., `= raw=any p`). To bring an
`any` value back into static types, call `fit[T] : {\ any ^ maybe[T]}`:

```foil
 + point_from_any
   \ raw=any
   ^ maybe[point]
   | fit[point] raw
```

`fit[T]` walks the value's runtime shape recursively to every leaf — records,
rows, tuples, sums, and paths — returning `./some typed` only if the whole
structure matches `T`, and `./none` otherwise. Function types never fit. See
[src/foil/tests/fit.foil](../../src/foil/tests/fit.foil) for detailed examples.

#### Open tagged values: `pail`

A `pail` is a value paired with its **nominal type brand** — the open union of
all named types in the namespace (and the value type stored in Shrine myths).

- Nominal records widen into `pail` (`= boxed=pail (point 3 4)`).
- Extract a specific nominal record with its generated `T/try_from_pail` (or
  `pail/as[T]`):
  ```foil
   + point_from_pail
     \ p=pail
     ^ maybe[point]
     | point/try_from_pail p
  ```
- Because nominal brands are versioned and distinct per declaration path, two
  different records with identical fields never collide in a `pail`. For
  generic records, the brand check verifies nominal identity and arity (generic
  arguments are erased), so combine `try_from_pail` with `fit[T]` when reading
  untrusted payloads.

#### Canonical aura literals

Quoted tokens starting with `'` carry typed scalar/path literals (decoded by
the kernel codec in [src/reaver/quip.rvr](../../src/reaver/quip.rvr)):

| Literal | Meaning |
| --- | --- |
| `'ready` | Symbol (`sym` / `ts`) |
| `'/app/notes`, `'/` | Namespace path (`path`, alias of `row[iota]`) |
| `'31` | Decimal aura (`u`) |
| `'0x1f` | Lowercase hexadecimal binary (`x`) |
| `'0wQQ` | Unpadded base64url binary (`w`) |
| `'0s5`, `'0s-5` | Signed zigzag payload (`s`) |
| `'$hello`, `'$!aGk` | Printable ASCII (`ta`) / base64url UTF-8 (`tu`) text aura |
| `'0.y`, `'0.n` | Boolean aura (`f`) |
| `'@...`, `'@@...` | Calendar timestamp (`dm` / `ds`) |
| `'@h1.m30`, `'@ms250` | Duration (`dr`) |

---

## Act III: Capstone

### 9. Building a Complete Foil Module

This capstone puts Chapters 1–8 together into a self-contained arithmetic
expression evaluator (`calc`). It uses nominal records (`@`), recursive sums
(`&`), relative anchors (`,/`, `./`), UFCS method chains, `%` loops, `>`
guarded introduction, `<` error propagation, `fit[T]` dynamic validation, a
doctest, and a `testing/case` suite.

Save it as `src/foil/calc_tutorial.foil` (or in a scratch `FOIL_SRC` copy) and
verify it with `x/foil-check --node 0x11 calc_tutorial`:

```foil
~~ next
-* '/stdlib/base

 + calc
   ' A small expression evaluator for non-negative integer arithmetic.

   + op
     ' Supported binary operators.
     & ,/plus ,/minus ,/times ,/divide
     + plus
       @
     + minus
       @
     + times
       @
     + divide
       @

   + expr
     ' An expression tree: literal, named variable, or binary operation.
     & ,/lit ,/var ,/bin
     + lit
       @ val=nat
     + var
       @ name=str
     + bin
       @ kind=calc/op left=calc/expr right=calc/expr

   + entry
     ' One variable binding in an environment.
     @ name=str val=nat

   + env
     ' An ordered table of bindings, newest wins on lookup.
     @ items=row[calc/entry]

     + empty
       ^ calc/env
       | calc/env row[calc/entry]/empty

     + bind
       ' Bind a name to a value (shadowing any earlier binding).
       \ name=str val=nat e=calc/env
       ^ calc/env
       | e.set_items e.items.snoc(calc/entry(name val))

     + lookup
       ' Look up the most recent binding for a name.
       \ name=str e=calc/env
       ^ maybe[nat]
       % i=nat e.items.len
       ^ maybe[nat]
       ? (eq i 0) ./none
       = prev i.dec
         item e.items.at(prev)
       ? (equal item.name name) (./some item.val)
       | _ prev

   + apply_op
     ' Apply a binary operator, returning an error on division by zero
     ' or underflow.
     ' ?= ((calc/apply_op ./plus 2 3) (either/ok[str nat] 5))
     \ kind=calc/op a=nat b=nat
     ^ either[str nat]
     ? kind
       > ./plus (./ok (add a b))
       > ./times (./ok (mul a b))
       > ./minus
         ? (lt a b) (./err "underflow")
         | ./ok (sub a b)
       > ./divide
         ? (eq b 0) (./err "division by zero")
         | ./ok (div a b)

   + eval
     ' Evaluate an expression in an environment.
     \ e=calc/env node=calc/expr
     ^ either[str nat]
     ? node
       > {./lit val=_} (./ok val)
       > {./var name=_}
         > {./some found=_} (e.lookup name)
           | ./err ("unbound variable: ".cat name)
         | ./ok found
       > {./bin kind=_ left=_ right=_}
         < lv=_ (calc/eval e left)
         < rv=_ (calc/eval e right)
         | calc/apply_op kind lv rv

   + eval_all
     ' Evaluate a row of expressions in order, stopping at the first error.
     \ e=calc/env nodes=row[calc/expr]
     ^ either[str row[nat]]
     | row/map_ok[str calc/expr nat] (calc/eval e) nodes

   + eval_untrusted
     ' Validate an untrusted expression from the dynamic boundary first.
     \ e=calc/env raw=any
     ^ either[str nat]
     > {./some node=_} (fit[calc/expr] raw)
       | ./err "malformed expression"
     | calc/eval e node

 + calc_tests
   + checks
     ' Evaluate (x + y) * (x - y) = 14 * 6 = 84 with x = 10, y = 4.
     \ ignored=unit
     ^ row[testing/check]
     = e
         | calc/env/empty.bind("x" 10).bind("y" 4)
       sum_xy
         | calc/expr/bin ./plus (calc/expr/var "x") (calc/expr/var "y")
       diff_xy
         | calc/expr/bin ./minus (calc/expr/var "x") (calc/expr/var "y")
       prod
         | calc/expr/bin ./times sum_xy diff_xy
       bad_div
         | calc/expr/bin ./divide (calc/expr/lit 9) (calc/expr/lit 0)
       bad_var
         | calc/expr/var "z"
       batch
         *
           sum_xy
           diff_xy
           prod
       raw_ok=any  prod
       raw_bad=any [1 2 3]
     *
       (testing/true "evaluates nested expression"
         (equal[either[str nat]] (calc/eval e prod) (./ok 84)))
       (testing/true "catches division by zero"
         (equal[either[str nat]] (calc/eval e bad_div)
           (./err "division by zero")))
       (testing/true "catches unbound variable"
         (equal[either[str nat]] (calc/eval e bad_var)
           (./err "unbound variable: z")))
       (testing/true "evaluates a batch"
         (equal[either[str row[nat]]] (calc/eval_all e batch)
           (./ok [14 6 84])))
       (testing/true "accepts valid untrusted expression"
         (equal[either[str nat]] (calc/eval_untrusted e raw_ok) (./ok 84)))
       (testing/true "rejects malformed untrusted input"
         (equal[either[str nat]] (calc/eval_untrusted e raw_bad)
           (./err "malformed expression")))

 + tests
   ^ row[testing/case]
   [(testing/case "calc evaluator" calc_tests/checks)]
```

Notice how cleanly every concept snaps together:

- `e.bind("x" 10).bind("y" 4)` chains receiver-last UFCS methods on `calc/env`.
- `calc/eval` combines `?` pattern matching, `>` guarded introduction for
  `lookup`, and `<` propagation for recursive subexpressions.
- `calc/eval_untrusted` gates untrusted `any` values through `fit[calc/expr]`
  before touching `calc/eval`.
- `calc_tests/checks` puts 6 checks inside `*` using aligned parentheses
  `(testing/true ...)` instead of backstepping `|`.

#### Where to go next in the ecosystem

- To build a Shrine application with reactive hands, read
  [CONTEXT.md](../../CONTEXT.md).
- To build a browser UI with Grove and Goo, follow
  [Making a Grove and Goo mount](grove-goo-mount.md).
- For the complete formal language contract, read
  [FOIL_1_0_SPEC.md](../../FOIL_1_0_SPEC.md).

And to understand **why** every layout habit you learned in Chapters 1–9 works
the way it does — read on into Act IV.

---

## Act IV: Rex Under the Hood

### 10. The Rex Tree Model (Why Foil Looks Like This)

Everything you wrote in Chapters 1–9 — declarations, types, UFCS chains,
patterns, loops, doc comments, and paths — was parsed by **Rex** before Foil
ever saw it. Rex knows nothing about Foil's keywords, types, or semantics. It
only builds trees.

#### The entire data model: three normalized shapes

No matter how varied Rex looks on the surface, every parsed document normalizes
to just **three** node kinds:

1. **`Leaf(shape, text)`** — an atomic token (`word`, `cord`, `tape`, `span`,
   `page`, `slug`, `quip`, or a recoverable `bad(reason)` leaf).
2. **`Nest(color, rune, kids)`** — a rune (possibly empty `""`) applied to zero
   or more children, tagged with one of four **bracket colors**: `clear`,
   `paren` `(...)`, `brack` `[...]`, or `curly` `{...}`.
3. **`Juxt(kids)`** — two or more forms placed immediately adjacent with **zero
   whitespace** between them.

In the diagrams below, we write normalized trees with a lossless shorthand:

```text
word / literal:   foo, "hi", 'ready
Nest (paren):     (+ a b)       or plain (a b)    when rune is ""
Nest (brack):     [+ a b]       or plain [a b]
Nest (curly):     {+ a b}       or plain {a b}
Nest (clear):     <+ a b>       or plain <a b>    (vertical group / heir)
Juxt:             juxt(f, (a b))
```

Bracket color is preserved in the tree: `(x:3)`, `[x:3]`, and `{x:3}` produce
different `Nest` nodes. Downstream languages assign meaning to the difference
(Foil uses `()` for calls/tuples, `[]` for rows/specialization, `{}` for
function types/tuple types/binding patterns).

#### Every Foil habit, decoded

Now look back at the Foil idioms you already know — every one of them is a
direct consequence of Rex's rules:

| Foil source | Normalized Rex tree | Why |
| --- | --- | --- |
| `p.x` | `<. p x>` | **Tight infix**: no spaces around `.` |
| `./some` | `<./ some>` | **Tight prefix**: no space after `./` |
| `f(a b)` | `juxt(f, (a b))` | **Juxtaposition**: zero space before `(` |
| `not(f x)` | `juxt(not, (f x))` | Same! `f` and `x` are siblings inside `(f x)`, so Foil reads 2 args to `not` |
| `\| not \| f x` | `<\| not <\| f x>>` | Nested `\|` poems: `f x` is one argument to `not` |
| `{./some x=_}` | `{<./ some> <= x _>}` | Plain `curly` nest containing two tight forms |
| `(+ a b)` | `(+ a b)` | **Bracket absorption**: a single runed child merges its rune into `(...)` |

#### Partitioning ASCII and the 23-rune precedence ladder

Rex partitions all 32 printable ASCII punctuation characters cleanly with zero
overlap:

- **6 brackets**: `( ) [ ] { }`
- **2 quotes**: `" '`
- **1 word connector**: `_` (words are `[A-Za-z0-9_]+`, which is why `-` is a
  rune and Foil uses `snake_case`!)
- **23 rune characters**, ordered from **loosest** to **tightest** precedence:

```text
loosest   ; , : # $ ` ~ @ ? \ | ^ & = ! < > + - * / % .   tightest
```

Adjacent rune characters fuse into one rune token (`./`, `!!`, `++`, `->`).
When multiple runes mix in tight infix or spaced infix, Rex splits at the
**loosest** rune first (comparing multi-character runes lexicographically over
their first 13 characters).

Crucially, **tight infix always binds tighter than spaced infix**, regardless
of where the runes sit on the ladder:

```text
(4 + 5*n + x/4)   -->   (+ 4 <* 5 n> </ x 4>)
(x:xs ++ ys)      -->   (++ <: x xs> ys)
```

Notice the second line: even though `:` is looser than `+` on the ladder,
writing `x:xs` without spaces makes it bind tighter than spaced `++`.

#### The Parsing Box, right-anchored poems, and staircases

A **free rune** (a rune followed by a space or newline) opens a **poem**
(`Open` on the surface, normalizing to `Nest(clear, rune, kids)`).

A poem's **anchor** is the 1-based column of its head rune's **last** character
(`col + len - 1`). Everything indented strictly past the anchor belongs to the
poem; a token breaks out of the poem only when its column is **strictly less**
than the anchor (`col < anchor`), with one reference exception: a free rune
whose **last** character lands exactly *on* the anchor stays as a peer
(**heir**) inside the same vertical sequence.

Now watch **three** "Layout notes" from Acts I–II fall out of that single rule:

1. **Why `!!` aligned one column left of `+`, `'`, and `@` (Chapter 5):**
   ```text
   1234567890
   ·+·box       -- '+' anchor = col 2
   ··'·Doc      -- ''' anchor = col 3 (child of '+')
   ·!!·a        -- '!!' starts at col 2, ENDS at col 3 (right-anchored heir!)
   ··@·val=a    -- '@' starts and ends at col 3 (peer heir!)
   ```
   Because `'` (col 3), `!!` (ends at col 3), and `@` (col 3) all share right
   edge 3, they form one clean vertical sibling group `<'Doc <!! a> <@ <= val a>>>`
   inside `+ box`!

2. **Why non-final lambda arguments indented +1 column (Chapter 4):**
   ```text
   1234567890
   ··|·row/fold[nat·nat]·offset   -- '|' anchor = col 3
   ···\·acc=_·x=_                 -- '\' anchor = col 4 (strictly > 3: child of '|')
   ···|·add·acc·x                 -- '|' anchor = col 4 (heir of '\')
   ··xs                           -- 'xs' at col 3 (< 4: breaks out of '\', stays in outer '|')
   ```

3. **Why tall `*` backstepped consecutive `|` calls (Chapter 3 — the Staircase Problem):**
   If two open `|` poems sit at the same column inside `*`, the second `|` does
   not break out of the first (same column is not `<` anchor), so they collapse
   into one heir group instead of two separate elements:
   ```text
   1234567890
   *                -- '*' anchor = col 1
   ··|·add·1·2      -- '|' anchor = col 3
   ··|·add·3·4      -- col 3 is NOT < 3 -> grouped as heir: <* <<| add 1 2> <| add 3 4>>>
   ```
   Stepping each earlier `|` one column right creates a descending **staircase**
   where each later `|` has `col < previous_anchor` and breaks out cleanly back
   into `*`:
   ```text
   1234567890
   *                -- '*' anchor = col 1
   ···|·add·1·2     -- '|' anchor = col 4
   ··|·add·3·4      -- col 3 < 4 (pops first '|'), 3 > 1 (stays in '*')
   ```
   Result: `<* <| add 1 2> <| add 3 4>>` — two independent children! Closed
   forms (words, strings, parenthesized calls `(add 1 2)`) do not open parsing
   boxes, which is why they can always share a column without staircasing.

#### Heirs vs. `Juxt`

Vertical sibling chains (`Heir` on the surface) normalize to a clear empty-rune
nest `<a b>`, **not** `Juxt`. Keeping them distinct ensures a vertical block of
statements is never confused with a horizontal juxtaposition like `f(x)`.

#### Block mode (`Bloc`)

Foil itself rarely uses block mode, but **Grove** (`.grove`, `.rex`) and
config DSLs use it everywhere. When a line ends with **exactly one free rune**
before the newline, it opens a `Bloc`:

```text
f x =
  a
  b
```

- A **single** indented item unwraps directly: `<= <f x> a>`.
- **Multiple** indented items normalize into one trailing vertical group so
  statements never mix with the head's operands: `<= <f x> <a b>>`.

This is how Grove writes declarations like `grade =` and `#meta ;` on the exact
same Rex parser that parses Foil.

---

### 11. Text Forms, Document Splitting, and Programmatic Rex

#### The single-tick dispatch and all six text/literal leaf shapes

Whenever the Rex lexer sees a single tick `'`, the very next byte decides
between four completely different constructs:

| Following `'` | Lexes as | Example |
| --- | --- | --- |
| `)`, `]`, or `}` | **Line comment** (discarded as whitespace to EOL) | `') ignored note` |
| Space or newline | **`slug` leaf** (consecutive same-column `'` lines merge into one) | `' First line` |
| Another `'` ($n \ge 2$ ticks) | **`span`** (content on same line) or **`page`** (newline after ticks) | `'''raw text'''` |
| Anything else | **`quip` leaf** (raw slice of one attached Rex form, tick included) | `'ready`, `'/a/b`, `'0x1f` |

Together with double quotes `"`, Rex provides **six** text/literal leaf shapes:

| Shape | Delimiter | Multiline indentation rule | Escaping |
| --- | --- | --- | --- |
| `cord` | `"..."` (inline) | Continuation lines indent ≥ opening `"` column | `""` → `"` (no `\` escapes) |
| `tape` | `"` + newline … `"` | Closing `"` sets strip depth; blank lines become empty | `""` → `"` (no `\` escapes) |
| `span` | `''...''` ($n \ge 2$, inline) | Continuation lines indent ≥ content column (`col + n - 1`) | Raw; raise tick count to embed lower runs |
| `page` | `''` + newline … `''` ($n \ge 2$) | Closing ticks set strip depth; blank lines become empty | Completely raw |
| `slug` | `' ` / `'` per line | Consecutive same-column `'` lines merge; strips `' ` / `'` | Raw line text |
| `quip` | `'<form>` | Strips minimum non-blank indent across multiline forms | Raw source slice including leading `'` |

Two practical points:

- **Backslashes are always literal** across every Rex text form (`"\n"` is two
  bytes, `\` and `n`). To embed an actual newline, use a multiline `cord`,
  `tape`, or `page` (or `str/from_atom 10` in Foil).
- **Recoverable errors vs. fatal errors**: Unclosed quotes or under-indented
  multiline strings produce a `Leaf(span, bad(reason), raw)` node (`invalid-span`,
  `invalid-page`, `unclosed-trad`, `unclosed-ugly`, `invalid-char`) rather than
  aborting the whole parse. Unbalanced closing brackets fail parsing.

#### Whole-file parsing vs. blank-line block splitting

Rex has two document-level entry modes, depending on the host language:

- **Whole-file mode (`rex/parse` / `ParseRexFile`)** — used by `.foil` files.
  Blank lines are ordinary whitespace, so indentation relationships survive
  across blank lines inside a module.
- **Block-splitting mode (`rex/parse_blocks` / `ParseRexBlocks`)** — used by
  Grove (`.grove`, `.rex`), seed files (`.seed.rex`), and REPLs. Outside
  brackets, a blank line (two newlines, or one newline after a plain single-line
  form) splits top-level blocks into separate trees.

#### Working with Rex trees in Foil

Foil exposes the native Rex parser, normalizer, printer, and traversal helpers
through `stdlib/rex` (included in `stdlib/base`):

- **Surface AST (9 constructors)** — `leaf`, `nest`, `expr`, `pref`, `tyte`,
  `bloc`, `open`, `juxt`, `heir`, each carrying a `rex/source_span`
  (`(* line column offset length)` with 1-based line/column and 0-based byte
  offset).
- **Normalization (`rex/normalize`)** — collapses all 9 surface variants into
  the 3-variant normal form (`leaf`, `nest`, `juxt`).
- **Core operations** — `rex/parse`, `rex/parse_with` (`"haskell"` or
  `"reaver"`), `rex/parse_blocks`, `rex/parse_block`, `rex/walk`, `rex/fold`,
  `rex/strip_spans`, and `rex/print`.
- **Zero-span invariant** — spans are strictly diagnostic metadata; stripping
  every span to `(* 0 0 0 0)` with `rex/strip_spans` preserves program
  structure and meaning.

For a complete runnable parse → transform → generate → print walkthrough, see
[src/foil/stdlib/rex.foil](../../src/foil/stdlib/rex.foil) and
[src/foil/test_fixtures/rex_example.foil](../../src/foil/test_fixtures/rex_example.foil).

---

## Appendices

### Appendix A: Foil 1.0 Quick Reference

| Form | Meaning | Status in `~~ next` |
| --- | --- | --- |
| `~~ next` | Enable Foil 1.0 surface & reference Rex layout | Live |
| `-* '/path` / `[at=p]` | Floating absolute import / prefixed namespace | Live |
| `-@ '/path REV`, `-~ :/name` | Pinned absolute / floating relative import | Foil 1.0 phase 2 |
| `+ name BODY` | Declare constant, function, type, or namespace | Live |
| `@ x=T y=U` / lone `@` | Nominal record / zero-field marker record | Live |
| `@ ... \ r=_ BODY` | Record invariant predicate | Foil 1.0 phase 2 |
| `& A B` | Nominal sum (≥ 1 member) | Live |
| Plain type body under `+` | Transparent type alias | Live |
| `! a` / `!! a` | Body-local / declaration-tree generic scope | Live |
| `\ x=T BODY` / `\ x=_ BODY` | Function or lambda (`_` infers parameter type) | Live |
| `^ T BODY` | Type ascription / return type | Live |
| `{\ T U ^ R}` | Function type | Live |
| `{* T U}` / `(* a b)` / `{* x=_ y=_}` | Tuple type / value / faced binding pattern | Live |
| `[a b]` / tall `*` / `row[T]/empty` | Row literal / multiline row / empty row (`[]` rejected) | Live |
| `\| f a b`, `(f a b)`, `f(a b)`, `f(a)(b)` | Equivalent curried calls | Live |
| `recv.m(a)` / `recv..f` | UFCS receiver-last call / direct record field access | Live |
| `#f(a b)` | Saturated reverse-argument call (`##` rejected) | Live |
| `,/` / `:/` / `./` | Child anchor / sibling anchor / expected-type constructor | Live |
| `= name val` / `= PAT val` | Lazy shared local binding | Live |
| `? cond yes` + `no` | Conditional | Live |
| `? val` + `> PAT body` | Ordered pattern match (`> PAT&(guard)` in phase 2) | Live (guards phase 2) |
| `> PAT val fallback` + `body` | Guarded introduction with fallback | Live |
| `< PAT val` + `body` | Early-return propagation (`maybe` / `either`) | Live |
| `% x=T init` + `(_ ...)` | Tail-recursive loop & self-call | Live |
| `;expr` / `; expr` + `body` | Explicit shallow demand / demand before continuation | Live |
| `Try` / `Throw` / `Seq` / `DeepSeq` | Protected evaluation and explicit forcing builtins | Live |
| `fit[T]` / `T/try_from_pail` | Checked cast from `any` / brand check from `pail` | Live |
| `(^ expr)` | Static, non-evaluating type reflection | Live |
| `~ strict`, `~~ strict`, `~ specialise` | Local / inherited evaluation and optimization directives | Foil 1.0 phase 2 |
| `\|>` / `\|<` | Closed, parameterizable declaration core | Foil 1.0 phase 2 |
| `' doc` / `' ?= ((f x) y)` | Documentation slug / executable doctest | Live |

### Appendix B: Rex Quick Reference and Parse Modes

#### Surface-to-normalized AST mapping

| Surface node (9) | Normalized node (3) | Notes |
| --- | --- | --- |
| `Leaf(sp, shape, text)` | `Leaf(sp, shape, text)` | Unchanged |
| `Nest(sp, color, rune, kids)` | `Nest(sp, color, rune, kids)` | Unchanged |
| `Expr(sp, color, kids)` | `Nest(sp, color, "", kids)` | Single runed clear child absorbs into `color` |
| `Pref(sp, rune, kid)` | `Nest(sp, "clear", rune, [kid])` | Tight prefix |
| `Tyte(sp, rune, kids)` | `Nest(sp, "clear", rune, kids)` | Tight infix |
| `Open(sp, rune, kids)` | `Nest(sp, "clear", rune, kids)` | Rune poem |
| `Bloc(sp, color, rune, head, items)` | `Nest(sp, color, rune, [head, group])` | Single item unwraps; 2+ items wrap in `<...>` |
| `Heir(sp, kids)` | `Nest(sp, "clear", "", kids)` | Vertical group (distinct from `Juxt`) |
| `Juxt(sp, kids)` | `Juxt(sp, kids)` | Nested `Juxt` children flatten |

#### Parse modes: `"haskell"` (reference `Rex.Tree2`) vs. `"reaver"`

Foil `~~ next` uses **`"haskell"` mode**, matching pinned reference `Rex.Tree2`
(`liam-fitzgerald/rex` rev `6df2a8916d636f1314deacc3ca89b4383b0eba3e` in
[flake.lock](../../flake.lock)). The default Reaver entry points (`ParseRex`,
`rex/parse` without `"haskell"`) use `"reaver"` mode for legacy compatibility.
The four differences (verified in
[src/reaver/rex-tests.rvr](../../src/reaver/rex-tests.rvr)) are:

| Snippet | `"haskell"` (Foil `~~ next` / reference) | `"reaver"` (legacy default) |
| --- | --- | --- |
| `+ foo` / `?> x` (wider rune at same start col) | `?> x` is a **child** of `+` (its end col > `+`'s anchor) | `?> x` is a **peer** of `+` (compared at start col) |
| `+ a` / ` \| foo` / `?> x` (ends on `\|`'s anchor) | `?> x` stays an **heir** of `\|` (heir-rune rule) | `?> x` pops out to peer `+` |
| `= x` / `    1` / `    2` (body deeper than operand) | Flat children: `<= x 1 2>` | Groups deeper lines: `<= x <1 2>>` |
| `= a` / `  b c` (multiple nodes on one body line) | Flat children: `<= a b c>` | Joins line as `Juxt`: `<= a juxt(b, c)>` |
