# Specimen checks

Checked 2026-11-27. These are static review checks, not Foil execution results.

- All **18 target files** were parsed with cached Haskell `Rex.Tree2`, package
  `rex-0.1.0.0-3jmv249PHTQFCnj5OnVdfR`. Every file yielded a tree; none contained
  a `BAD` leaf. This identifies the cached parser used for this review. The
  [selected profile](../foil-1.0-rex-literal-profile.md) separately pins revision
  `6df2a8916d636f1314deacc3ca89b4383b0eba3e`; these checks do not certify full
  parity with it at every parser entry point.
- Five core examples parse with a named owning declaration whose body
  contains the opener, member declarations, and an empty closer as its sibling.
  The owners are `goo_wire`, `namespace_access`, `parity`, `tagged`, and
  nested `tagged/with`. No compiler
  support for cores or selector semantics is inferred. The first is a partial
  core excerpt; the second deliberately relocates the reviewed declarations.
- The new `tagged` probe parses its unparenthesized `!! a tag=nat` binder
  before the core body. Its `item` type contains only `value=a`. Distinct type
  identity for `tagged[nat 1]` versus `tagged[nat 2]` is a specified future
  conformance check. Repeated specialization of the same definition with
  `nat 1` must also preserve the item type, including across import aliases.
  Runtime checks and reflection must preserve both rules through an overlay
  in the branded application. These are conformance requirements, not results
  established by this parser-only review.
- `tagged` includes `item`, `make`, and member-generic `pair`. The `pair`
  member parses an unparenthesized `! b` binder and a `:/make` sibling call.
  The selected external spelling is `tagged[nat 1]/pair[str]`; retention of
  the core specialization by the sibling call awaits target elaborator tests.
- The nested `tagged/with` core parses an additional `!! b` binder, an `entry`
  record referring to outer `a` and inner `b`, and a `make` function using
  `:/entry`. Its delimiters close inside the outer core. Inherited argument
  resolution and rejection of recursive cycles crossing core boundaries are
  specified conformance requirements, not results of Rex parsing.
- Tuple types and binding patterns use braces: **21 curly tuple
  nodes** parse across the targets, including empty `{*}`, singleton `{* a}`,
  nested types, and generic arguments. All **16 faced entries** have
  the expected names and explicit types or inference markers. Production
  destructuring uses inferred faces; inference still requires target elaboration.
- `tagged/empty_tuple` separates type `{*}` from value `(*)`.
  `tagged/singleton` and `tagged/unwrap` separate `{* a}`, `* value`, and
  `{* value=_}`. `tagged/nested_first` demonstrates nested curly types and
  faced bindings. `tagged/matches_tag` retains a parenthesized `(* tag tag)`
  pattern containing two references to the inherited constant. Type/value
  interpretation and rejection of implicit wrapping are compiler requirements,
  not conclusions established by Rex parsing.
- **22 curly constructor patterns** parse with their expected
  heads, including one qualified head and a constructor containing a tuple
  pattern. All **21 faced constructor entries** have the expected
  names and inferred payload markers; the **3 existing wildcards**
  remain wildcards. This includes the continuation's function-valued `resume`
  payload. The new `first_payload` and `matches_some_tag` probes distinguish
  nested curly binding from a parenthesized named-constant constructor pattern.
  No old parenthesized constructor binding patterns remain in the targets.
  These are syntax checks, not validation by the target typechecker.
- All **52 newly faced standalone bindings** retain their expected
  names, inference markers, and lambda/propagation positions. Production callback
  inputs and success payloads use `name=_`; no bare lambda parameters or bare
  propagation binders remain in this corpus. New probes distinguish a bare
  constant, a type-only `{nat}` pattern, `value=nat` binding, and `_` wildcard.
  This checks syntax and annotation spelling, not the target elaborator's typing.
- **88 inferred binding types** parse as `name=_`. The production
  migration changes exactly **83 binding annotations** to
  inference markers, leaving every other Rex node unchanged apart from spans.
  The `infer_scalar` probe complements `bind_scalar` with an inferred face;
  explicit signatures and two nested payload annotations remain for comparison.
  These checks do not establish unique inference or diagnostic behavior.
- All **12** empty-row literals are replaced with explicitly typed `row[T]/empty`
  values. Exact type spellings and source lines are checked against the migration
  inventory, and normalized operand structure is preserved. No empty bracket
  nodes remain in target trees. These types are signature-derived, not typechecked.
- All **six** `||` expressions are rewritten to ordinary `or` calls with the
  same ordered operands after call normalization. Target trees contain neither
  `||` nor `&&`. Runtime short-circuit behavior awaits compiler checks.
- Across **17 production-derived files**, the multisets of Rex cord literals,
  quoted components, and decimal word literals match their source excerpts
  after expanding static path literals into their component spellings for this
  comparison. This catches changed data but does not prove runtime path decoding
  or evaluation order.
- The HTML-fragment rewrite uses tall `*` for its outer collection. Its
  **17 operands** have the same reference-Rex subtrees, in the same order, as
  the original bracket literal after normalizing call spelling and removing
  source spans. Whole-tree equality
  is not claimed across this constructor syntax change or the factored UI form.
- **30 call elements in 11 collections**
  use stepped-back indentation, capped at four one-column backsteps per run.
  Four longer runs (48 call elements) use aligned plain parentheses instead.
  Normalized call/collection structures in all
  The preceding contents of all 18 files retain their member-body structures
  after excluding the new `tagged` probe and projecting away the three
  newly introduced core owners, accounting for relocated member references,
  and normalizing call spelling and the selected sibling, relative-constructor,
  function-type, guarded-introduction, tuple-delimiter, boolean-function, and constructor-delimiter
  notation. Added tuple, constructor, and standalone faces are checked separately and projected to their original binding names
  for this comparison; type correctness is not established. The `?>` replacement retains the same three operands
  and success continuation under `>` after normalizing the old free rune's
  attachment to the preceding sequencing node; no `?>` remains in target trees.
  All seven remaining explicit function types put their result after `^` inside the braces;
  no bare `.name` constructors or `;/` anchors remain in the target trees.
  The remaining grouped calls use plain `(f a b)`; no redundant
  leading pipe remains inside their parentheses. The alternative spellings
  in the small syntax probe remain intentionally unchanged.
- An earlier reference-tree comparison during the pipe-style pass preserved
  application structure after normalizing call spelling, except for 13 explicit
  corrections from ambiguous `not(f x)` to nested `| not | f x`. Under the
  selected adjacent-call rule, the former supplies separate operands to `not`;
  the corrected form negates the computed value, as the production original
  intended. This is a syntax-tree comparison, not a runtime equivalence result.
- All **7 non-final lambda arguments** parse as indented children
  of their call rune. The following operand is outside the lambda subtree and
  at the call margin. Foil elaboration of these call/heir shapes remains to be
  checked by the target compiler.
- The generated URL call retains all **30 operands**, including the base URL,
  with the 29 forwarded request fields in their original order.
- The pane encoder retains its **20 wire field numbers** and text/message
  operations in the original output-array order, resolving the named local
  encodings introduced by this style pass.
- The Unicode table retains all **27 letter/value pairs**, in order.
- All **417 parenthesized forms** in the target files stay on one line.
  No multiline square-bracket or curly wide forms, or all-quoted static path
  arrays, remain.
  Tall calls, lambdas, and collection continuations align with their expression
  margin rather than staircasing within let values.
- Every displayed target block matches its editable `.foil` file. All **44
  baseline source blocks** across the review documents match their source ranges.
  Local documentation links, heading anchors, and fenced blocks were checked.

The parser probe uses the same `parseRex` / `rexFromBlockTree` entry points and
JSON node encoding as [the existing Haskell adapter](../../extras/mounts/goo/rex/Main.hs).
The probe and comparisons were run from temporary files; no compiler or runtime
implementation was modified. Source spans and original parent contexts are
listed in [manifest.json](manifest.json).

Not yet verified: target Foil elaboration, inferred types, generic scope,
whole-group compilation, optimization, values, or effect traces. The specimen
compiler changes do not yet exist. In particular, curried-call equivalence with
explicit demand and the local factoring in the large examples need semantic
checks once the target elaborator is available.
