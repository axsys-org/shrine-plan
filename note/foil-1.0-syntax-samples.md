# Foil 1.0 syntax sample workbook

Target constructor binding patterns use curly types and faced payloads, such as
`{./some value=nat}`; `(./some limit)` in a pattern compares a constant payload.
The source excerpts below retain their exact original spelling. See the
[rewritten specimens](foil-1.0-new-style-specimens.md) for the selected notation.

**New:** [rewritten specimens with originals alongside](foil-1.0-new-style-specimens.md).

These are real Foil source samples for comparing the proposed 1.0 syntax.
For dense application code, start with [the production corpus](foil-1.0-production-samples.md):
16 specimens covering state updates, codecs, callback types, UI construction,
generated APIs, Unicode tables, and nested control flow. This workbook retains
the smaller examples that isolate individual language choices.

Within this workbook, start with **Generic map and specialization**, then
**Mutually recursive declaration group**. Builder activation and its DSL are
outside 1.0; ordinary UI construction calls appear in the production corpus.

The blocks below are exact excerpts from implementation baseline
`2297414a6f9e07d7624fb83c8677821c0e60b015`, not migrated syntax. Source line
numbers locate them in that baseline. Complete files, context-dependent
excerpts, and Foil strings extracted from Reaver tests are identified separately.
These samples were not executed during collection; `wisp` is unavailable in this
checkout. Existing doctests and assertions are acceptance targets, not new run
results.

The [spec](../FOIL_1_0_SPEC.md) records the selected rune allocation and
Haskell/reference Rex choice. The [decision register](../FOIL_1_0_DECISIONS.md)
tracks the remaining grammar. Make trial copies of these samples when comparing
spellings; editing the production originals is not necessary for syntax review.

| Sample | Main design coverage |
| --- | --- |
| Records and ordinary calls | `@`, members, UFCS, partial application |
| Generic map and specialization | `!`, `@`, constants, recursion, `specialise` |
| Mutually recursive declaration group | `\|>` / `\|<`, exports, ordering |
| Child and sibling anchors | `,/` versus `:/`, namespace boundaries |
| Tuples beside homogeneous arrays | `*`, tuple types, arrays, specialization |
| Production loop and effect sequencing | `%`, patterns, `;`, negation, `strict` |
| Strictness and partial application | Demand traces and equivalent call spellings |
| Prefixed imports | Group membership and visibility |

## 1 Records and ordinary calls

Source: [src/foil/test_fixtures/demo.foil](../src/foil/test_fixtures/demo.foil), starting at line 1.

A small whole module covering records, sums, nested methods, partial application, relative cases, and both prefix and UFCS calls.

```foil
+  add
  \  a=nat b=nat
  ^  nat
  ?  (eq a 0)
     b
  (_ (dec a) (inc b))
+  point
  :  x=nat y=nat
  +  add
    \  l=point r=point
    (point (add l.x r.x) (add l.y r.y))
+  circle
  :  center=point radius=nat
  +  area
   \  c=circle
   ^  nat
   (mul 3 (mul c.radius c.radius))
+  geometry
  &  circle
     point
  +  area
   \  g=geometry
   ^  nat
   ?  g
    > point 0
    > c=circle c.area
+  fst
  (point 3 4)
+  snd
  (point 5 7)
+  geo
  ^  geometry
  fst
+  getx
  fst.x
+  same_as_getx
  (point/x fst)
+  maybe_nat
  &  maybe_nat/some
     maybe_nat/none

  +  some
    :  n=nat

  +  none
    :
  +  map
    \  fun={\ nat}nat x=maybe_nat
    ^  nat
    ?  x
     > (./some a) (fun a)
     > .none      0
  +  or_default
    \  default=nat x=maybe_nat
    ^  nat
    ?  x
     > (./some a) a
     > .none  default
+  test_maybe_nat
  ^  maybe_nat
  (./some 3)
+  test_maybe_nat_missing
  ^  maybe_nat
  .none
+  test_maybe_inc
  (maybe_nat/map inc test_maybe_nat)
+  test_add_ufcs
  test_maybe_nat.map((add 3))
+  test_or_default
  test_maybe_nat_missing.or_default(5)
```

**Syntax trial:** Rewrite type declarations with `@`; compare the selected call spellings. Keep `getx` and `same_as_getx` equivalent. The result cases and field order must survive. The recursive `add` here is a useful check that a local definition can shadow a builtin.

## 2 Generic map and specialization

Source: [src/foil/test_fixtures/map.foil](../src/foil/test_fixtures/map.foil), starting at line 1.

The best first full-module experiment: a generic recursive sum, a compile-time comparator, nested records, recursion, lookup, and method calls in 52 lines.

```foil
+  map
  '  A search tree keyed by any k, ordered by a compile-time constant
  '  comparison function: map[k lt].  The ordering is declared once
  '  and never passed at runtime.
  (@@ k lt={\ k k}nat)
  +  empty
    :
  +  node
    :  key=k val=nat l=map[k lt] r=map[k lt]
  &  map/empty
     map/node[k lt]
  +  insert
    \  key=k val=nat x=map[k lt]
    ^  map[k lt]
    ?  x
     > map/empty  (map/node[k lt] key val (map/empty) (map/empty))
     > n=map/node[k lt]
       ?  (lt key n.key)
          (map/node[k lt] n.key n.val (_ key val n.l) n.r)
       ?  (lt n.key key)
          (map/node[k lt] n.key n.val n.l (_ key val n.r))
       (map/node[k lt] key val n.l n.r)
  +  get
    \  key=k def=nat x=map[k lt]
    ^  nat
    ?  x
     > map/empty  def
     > n=map/node[k lt]
       ?  (lt key n.key)
          (_ key def n.l)
       ?  (lt n.key key)
          (_ key def n.r)
       n.val
+  mapuse
  '  ?=  ((mapuse) 20)
  ^  nat
  =   m0 (map/empty)
  =   m1 (map/insert[nat lt] 1 10 m0)
  =   m2 (map/insert[nat lt] 2 20 m1)
  (map/get[nat lt] 2 0 m2)
+  mapuse_gt
  ^  nat
  =   m0 (map/empty)
  =   m1 (map/insert[nat gt] 1 10 m0)
  =   m2 (map/insert[nat gt] 2 20 m1)
  (map/get[nat gt] 2 0 m2)
+  mapmeth
  ^  nat
  =   m0 (map/empty)
  =   m1 (map/insert[nat lt] 5 50 m0)
  =   m2 (m1.insert(6 60))
  (m2.get(6 0))
```

**Syntax trial:** Try `+` declarations with `@` type bodies, `!` type variables, group delimiters, and `~ specialise` as the first body item. Preserve `mapuse` returning 20 (its existing doctest), comparator selection, and receiver-last method arguments. Do not confuse the comparator constant with a type variable or an ordinary runtime argument.

## 3 Mutually recursive declaration group

Source: [src/reaver/foil-exec-tests.rvr](../src/reaver/foil-exec-tests.rvr), starting at line 132.

Exact Foil text from the first `mutual-src-a` fixture, extracted from its Reaver string. This is a complete two-declaration input to the inline compiler harness.

```foil
+  even
  \  n=nat
  ^  nat
  ?  n
     =  next (dec n)
     (odd next)
  1
+  odd
  \  n=nat
  ^  nat
  ?  n
     (even (dec n))
  0
```

**Syntax trial:** Enclose this pair with selected `|>` opening and `|<` closing delimiters; test the exact layout under reference Rex. Existing assertions require even(0)=1, odd(0)=0, even(10)=1, and odd(11)=1, and the reversed declaration order must agree. Then decide what happens when only one member is exported or when the pair is split across groups.

## 4 Child and sibling anchors

Source: [src/foil/stdlib/runtime/grove/syntax.foil](../src/foil/stdlib/runtime/grove/syntax.foil), starting at line 46.

An unchanged excerpt inside the production `grove` namespace. Its `error` and Rex types are defined elsewhere in that module or its dependencies; this fragment is not standalone.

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

**Syntax trial:** Change `#/type` and the other children to `,/type`, etc., and migrate the sibling references to `:/error` and `:/tag_kind`. Retain the enclosing `grove` namespace when parsing variants. This tests whether decorating a group changes the current declaration anchor accidentally.

## 5 Tuples beside homogeneous arrays

Source: [src/foil/tests/composition.foil](../src/foil/tests/composition.foil), starting at line 14.

An unchanged excerpt inside `composition_tests`, including tuple results, array/path values, a guard, nested calls, and a computed result. It needs the original module imports and namespace.

```foil
  + identity
    \ context=myth tree=axal[myth]
    ^ [myth axal[myth]]
    [context tree]
  + pinned
    \ epoch=nat target=path
    ^ path
    = version=iota ($ts (str/cat_all ["e" epoch.show]))
      prefix=path ['h 'z version ($u target.len)]
    | prefix.weld target
  + total
    \ context=myth tree=axal[myth]
    ^ [myth axal[myth]]
    = primary tree.fil.fall(myth/new).nat_at(['value] 0)
      secondary
        ?> (./some other) (weft_std/view context 'extra) 0
        | other.fil.fall(myth/new).nat_at ['value] 0
    | [context (axal/new[myth] (./some (myth/sing ['value] (pails/n (add primary secondary)))))]
```

**Syntax trial:** Use `*` for the tuple results `[context tree]` and the corresponding two-position result in `total`. Use `{* ...}` for the corresponding tuple types and faced entries for bindings, such as `{* context=myth tree=axal[myth]}`; parenthesized tuple patterns compare constants. Use tall `*` for multiline homogeneous row literals too, retaining their array types. Keep single-line arrays and specialization brackets; this is not a global bracket substitution.

## 6 Production loop and effect sequencing

Source: [src/foil/stdlib/runtime/fs_foot.foil](../src/foil/stdlib/runtime/fs_foot.foil), starting at line 60.

An unchanged method inside `fs_foot`, exercising a typed loop, tuple destructuring, guards, negation, sibling calls, and explicit demand before recursion. It needs the complete module environment.

```foil
  + changed
    ' The parent binding is care-y: one record per sync child.
    \ reader={\ str}either[str row[fs_read/file]]
      parent=nat home=path old=axal[saga] new=axal[saga]
    ^ nat
    = kids new.kid_tap
    % idx=nat 0
    ^ nat
    ? (eq idx kids.len) 0
    = [key tree] kids.at(idx)
      rec | ;/get_root tree
      needed
        > (./some saga) (old.get([key])) .true
        | gt (;/get_epoch rec) (;/get_epoch (unpin saga.myth))
    ? !(is_text key)
     | _ idx.inc
    ? (and (;/get_pending rec) needed)
     ; | ;/scan_requested reader parent home key rec
     | _ idx.inc
    | _ idx.inc
```

**Syntax trial:** Try tuple/destructuring notation and `~ strict` as the first body item of a declaration. Preserve the order of the scan request and loop re-entry. Replace old `!` negation with the existing `not` function. Keep lazy branches from gaining unintended effects.

## 7 Strictness and partial application

Source: [src/reaver/foil-strict-tests.rvr](../src/reaver/foil-strict-tests.rvr), starting at line 63.

Exact Foil declarations embedded in the strictness test fixture. The `tick` callback is a parameter; the harness supplies it and observes demand order.

```foil
+  callee
  \ ;x=nat y=nat
  ^ nat
  0
+  caller
  \ tick={\ nat}nat
  ^ nat
  (callee (tick 1) ;(tick 2))
+  partial
  \ tick={\ nat}nat
  ^ {\ nat}nat
  (callee (tick 1))
+  explicit_partial
  \ tick={\ nat}nat
  ^ {\ nat}nat
  (callee ;(tick 1))
```

**Syntax trial:** Use this as the semantic check for `~ strict`, not just a formatting example. The current `caller` trace is 2 then 1. Producing `partial` does not force its captured tick; producing `explicit_partial` does. A directive that changes those traces needs an intentional specified rule. Compare all selected call spellings under the same directive.

## 8 Prefixed imports

Source: [src/foil/test_fixtures/env_two_prefix.foil](../src/foil/test_fixtures/env_two_prefix.foil), starting at line 1.

A small complete module importing two real fixtures under distinct prefixes.

```foil
-  test_fixtures/env_low [at=left]
-  test_fixtures/env_high [at=right]

+  env_two_prefix
  ^  nat
  (add left/equal right/equal)
```

**Syntax trial:** Place the declaration in a group and decide whether imports are inside or outside it. Preserve distinct left/equal and right/equal lookup; decorating a group must not accidentally change nominal identity or import visibility.

## Larger stress sample

After the small samples read well, migrate
[the 160-line balanced search tree](../src/foil/test_fixtures/bst.foil).
It adds deeply nested constructor calls, rotations, several generic helper
methods, a second type parameter for `map`, and embedded doctests. It is a
better test of readability and joint optimization than expanding the even/odd
example into a synthetic program.

## Concrete call equivalence trials

With the environment from the map fixture, compare these three expressions:

```foil
| m2.get 6 0
m2.get(6 0)
(m2.get 6 0)
```

They must select the same method and pass the receiver last. For ordinary
calls, use the `add` function from the demo:

```foil
| add 3 4
add(3 4)
add(3)(4)
(add 3 4)
```

These are target equivalence probes, not a claim that every spelling already
compiles. Check both inferred types and values. Repeat with the `tick` fixture
to detect accidental changes to application or demand boundaries; value equality
alone would miss reordered effects.

## Pipeline removal

Expression `|>` pipelines are removed from the 1.0 design. A literal search
of `.foil` files beneath `src/foil` and `extras/mounts` found no occurrences at
collection time. Pipeline support still exists in the compiler/documentation,
so this observation does not mean the implementation has been removed.

Use the old documented form as a negative target-grammar case:

```text
|> raw
  clean
  finish(config)
```

Its migration is `(finish (clean raw) config)`, preserving first-argument
threading. The old expression must not silently become a declaration group.
`|>` opens a mutually recursive group; `|<` closes it. Their exact reference-Rex
layout, nesting, and export rules still need examples.

## How to compare candidate spellings

For each candidate, preserve the baseline alongside the trial and record:

1. The exact reference-Rex tree and intended grouping/attachment.
2. The declared and inferred types, including generic parameter scope.
3. Results, diagnostics, and effect traces that must remain unchanged, or an
   explicit new rule when a directive intentionally changes behavior.
4. How it reads with nested groups, multiline arguments, and short single-line
   declarations—not only the simplest example.

The next useful artifact is a rewritten map module plus the even/odd group.
Use `+` for every declaration, `@` for type bodies, `! a` with bare `a`
references, and directives first in declaration bodies. Open recursive groups
with `|>` and close them with `|<`. These choices are selected; tuple
edge cases, generic scope, and exact delimiter layout remain to be tried.
