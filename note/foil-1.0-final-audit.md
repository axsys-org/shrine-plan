# Foil 1.0 implementation-readiness audit

Reviewed 2026-11-27 against the consolidated specification, decision register,
selected Rex/literal profile, specimen corpus, and targeted baseline parser,
type-kernel, and elaborator code. This is a contract review, not a compiler
conformance result. Examples below are schematic counterexamples, not executed
Foil 1.0 fixtures.

Disposition after review: **A01 is deferred; A02 pattern demand and A03–A07
are selected.** Named-constant reference eligibility remains an unselected A02
follow-up; the accepted demand rules do not adopt that additional restriction. The sections below distinguish selected outcomes
from unselected recommendations. The [decision register](../FOIL_1_0_DECISIONS.md#final-audit-clarifications)
and [specification](../FOIL_1_0_SPEC.md) record the resulting contract.

## A01 Typed patterns must not bypass checked extraction

**Deferred by user.** Inject a runtime syscall capable of reading the whole
namespace, so the `any` to `pail` boundary can retrieve the type corresponding
to a pail's identity and validate the value on entry. This supersedes the earlier
brand-only, outer-category-only `any/to_pail` rule. The selected maybe signature
and nominal identity requirements remain; detailed lookup, validation, demand,
and interaction with dynamic narrowing patterns are deferred.

Do not silently adopt either of the audit's original alternatives (shallow
pattern entry or banning all narrowing patterns). Statically targeted pail
projection retains its selected NF and field-validation rules. Runtime aura and
function-validation limitations are not resolved by this deferral. Ordinary
pattern demand remains the separate question A02.

## A02 Pattern demand and comparison order

**Selected:** test left to right, depth first, stopping at the first mismatch.
Do not force wildcard fields. Keep irrefutable destructuring lazy when its
bindings are unused, subject to strictness and explicit demand. Evaluation
failures propagate rather than counting as mismatches. Guards run after the
complete pattern succeeds. The separate NF-before-validation rule for typed
pail projection remains unchanged; A01 still defers dynamic narrowing details.

Suppose `pair` has static type `{* nat nat}`, its first component evaluates to
1, and demanding its second component raises an error:

```foil
? pair
  > (* 0 0)
    ./true
  ./false
```

The first component mismatches, so the match returns false without demanding
the second component. Irrefutable destructuring whose bindings are unused adds
no demand, except where the calling convention or explicit demand requires it.
The compile-time NF rule for declaration values does not eliminate this case:
runtime parameters and local values may still contain lazy computations.

**Unselected follow-up:** which bindings qualify as named constants in patterns.
The user accepted the three demand rules, not the additional recommendation to
require every named-constant reference to be compile-time known. Do not silently
adopt that restriction or allow arbitrary runtime references on that basis.
Declaration constants already have compile-time NF under A05; the remaining
boundary concerns other references, such as a runtime parameter named `limit`.

## A03 Recursive compile-time arguments

**Selected:** no recursion through changing compile-time arguments. Whenever a
recursive dependency returns to a declaration, all resolved compile-time
arguments must be the same, including type parameters, constant value parameters,
and inherited core arguments. Apply this to direct and mutual function/type
recursion and paths through specializations of the same core. Existing cross-core
cycle rejection remains independently in force.

`walk[n]` recursively selecting `walk[(inc n)]` is rejected when `n` is a
compile-time parameter, even if some changing-argument sequence could terminate.
Changing ordinary runtime arguments is permitted. Independent nonrecursive
specializations may use different arguments. Compare resolved arguments under
the selected equality rules, not source spelling, and detect recurrence by
source declaration rather than only by instantiated nodes. This is independent
of optional specialization optimization and deferred compiler gas semantics.

## A04 Function-code identity needs a publication stability rule

**Selected:** function identity follows the same model as type identity: public
definition identity, positive version, and applicable specialization arguments.
Unchanged normalized definitions retain identity; changes advance the version.
Function definition comparison includes executable behavior and convention, not
merely its function type. Unrelated republication alone does not freshen identity.
Keep distinct function origins distinct and determine identity before optional
optimization. Constant closures additionally compare their captured environments
under the selected equality rules. Concrete origin/encoding machinery remains
implementation work. See [identity](../FOIL_1_0_SPEC.md#64-nominal-identity-brands-and-publication).

## A05 Non-function declaration values have no evaluation trigger

**Selected:** declaration values evaluate to PLAN NF at compile time, including
values in cores. For generic values this occurs when specialization arguments
are available; there is no requirement to enumerate all possible instantiations.
Unused declarations are not exempt. Their acyclic dependencies determine the
compilation order; runtime selection uses the resulting value. Local `=` bindings
retain the selected strict/lazy behavior. NF of a function value does not invoke
its body. Compile-time gas/resource policy remains deferred.

This rejects the audit's recommendation of runtime demand-driven declaration
initialization. In the original example, a declaration whose initializer calls
`error` prevents successful compilation even if another declaration is the only
one later used. See [declarations](../FOIL_1_0_SPEC.md#31-declarations).

## A06 Zero-argument function types lack a complete call rule

**Selected:** drop zero-argument functions. Reject `{\ ^ R}` and nullary lambda
definitions. Ordinary declaration values, zero-field record constructors, and
empty tuples remain; none is a zero-argument function. Reference/grouping forms
do not introduce nullary invocation. See [application](../FOIL_1_0_SPEC.md#7-functions-and-application).

## A07 Sum discrimination needs an explicit admissible-case rule

**Selected:** sum discrimination occurs only between pails. After alias resolution
and nested-sum expansion, concrete nominal record cases are distinguished by
nominal identity, including specialization. Bare naturals, strings, anonymous
tuples, rows, pins, and functions are not sum cases; tuple field values do not
supply sum tags. The open `pail` carrier is not itself a concrete discriminator.
Apply the same restriction to declared sums and inferred joins. Ordinary literal
and tuple patterns remain available, independently of sum membership. Concrete
record members supply the declared names used by generated helpers.
See [sums](../FOIL_1_0_SPEC.md#62-sums-and-generated-operations).

## Clarifications applied without new decisions

- Made explicit that equivalent curried application spellings share generic
  inference across the complete application chain. Otherwise `pick(0)("text")`
  could fail where `pick(0 "text")` succeeds. This follows the existing promise
  of identical typing and does not add first-class polymorphism.
- Reworded strict-body policy to preserve the already selected rule that each
  callee governs its arguments, rather than suggesting every call inside a
  strict body receives a new calling convention.
- Reworded the text-representation paragraph so it does not appear to choose
  UTF-8 runtime aura validation while that policy is explicitly deferred.
- Repaired sentence capitalization left by removing old “Selected” labels.
- Updated specification/register status so completion of the earlier queue does
  not hide the newly found audit clarifications.

No compiler, runtime, production source, or specimen code was changed. Existing
specimen static checks and documentation checks were rerun; they do not execute
the counterexamples in this audit.

## Deliberate deferrals are unchanged

Runtime aura validation, recursive brand omission, and compile-time gas/failure
policy remain deferred. A01 separately defers namespace-backed dynamic pail validation. This audit does
not freeze runtime APIs, introduce a namespace publication race protocol,
or reopen the selected Rex revision or literal inventory. Parser/typechecking
infrastructure can proceed; settle each clarification before relying on its
behavior in the affected implementation subsystem.
