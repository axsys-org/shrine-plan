# Foil 1.0 Rex and literal profile

Status: selected language contract, 2026-11-27. This profile is incorporated
by the [Foil 1.0 specification](../FOIL_1_0_SPEC.md). Parser integration and
conformance testing remain implementation work.

## Reference baseline

Use Haskell/reference `Rex.Tree2` from the workspace's locked Rex input:

- Repository: `liam-fitzgerald/rex`.
- Revision: `6df2a8916d636f1314deacc3ca89b4383b0eba3e`.
- Local evidence: [flake.lock](../flake.lock), with the input wired in [flake.nix](../flake.nix).

Take reference grouping, lexical boundaries, comment handling, and text-form
layout from that revision, subject to the already-selected Foil restrictions.
Keep Foil's separated leading-tick documentation and documentation doctest
marker. Add no new comment or escape syntax. This fixes a grammar baseline,
not a requirement that every implementation execute Haskell; compatible parsers
must produce equivalent accepted/rejected source and grouping. Local `haskell`
mode parity remains an implementation/conformance task. Existing specimen Rex
checks alone do not certify every entry point against this exact revision.

## Foil restrictions

- Valid UTF-8; normalize CRLF to LF before parsing, including literal contents.
- Spaces-only syntactic whitespace; tabs in literal text remain data.
- ASCII word identifiers; Unicode literal/documentation text remains allowed.
- New syntax only, with the selected rune allocations and retired forms rejected.
- Accept ordinary cords plus reference tape, span, and page text forms.
- Preserve literal backslashes; do not introduce C-style escape processing.
- Preserve selected expected-type-directed construction and default types.
- Boolean aura payloads use yes = 1 and no = 0, overriding the old codec polarity.
- Floating-point literal codecs remain deferred, with `rs`/`rd` aura types and
  fixed-brand registry entries retained.
- Empty rows use `row[T]/empty`, not `[]`; this does not remove the empty path
  literal `'/` or the empty tuple `(*)`.

## Complete non-floating literal families

Retain the implemented canonical non-floating codec families. Their detailed
lexical validation and canonical rendering follow the local kernel codec,
at implementation baseline `2297414a6f9e07d7624fb83c8677821c0e60b015`,
subject to the selected Boolean polarity and exclusions below. Later changes
to the local codec do not silently change this profile. The leading quote belongs to
Foil literal syntax; the kernel codec consumes the segment after it.

| Family | Source form | Meaning |
| --- | --- | --- |
| Natural | `42` | Existing natural literal, singleton default and selected widening rules |
| Text | Ordinary cord, tape, span, page | Default `str`; expected-type-directed construction remains selected |
| Symbol | `'name` | `ts` / `sym` |
| Decimal aura | `'31` | `u` |
| Hexadecimal | `'0x1f` | `x`; canonical lowercase hex |
| Binary | `'0wQQ` | `w`; unpadded base64url |
| Signed payload | `'0s5`, `'0s-5` | Zigzag-encoded `s`; does not imply signed arithmetic |
| ASCII text aura | `'$text` | `ta`; printable non-space ASCII segment |
| Encoded text aura | `'$!aGk` | `tu`; encoded text payload |
| Boolean aura | `'0.y`, `'0.n` | `f`, with selected payloads 1 and 0 |
| Timestamp | `'@...`, `'@@...` calendar forms | Implemented `dm` and `ds` codec families |
| Duration | `'@h1.m30`, `'@ms250` | Implemented `dr` unit-sequence codec |
| Path arity marker | `'#3` in the codec/path grammar | Existing `r` marker; not a new general-purpose aura |
| Path | `'/foo/bar`, `'/` | `path`, alias of `row[iota]`; segments use the selected codec |

The timestamp and duration entries make implemented families explicit; their
exact grammar and payload representation are evidenced in the codec and tests,
not inferred from the existence of brand tags. This profile does not require
calendar or duration arithmetic APIs.

Reject malformed/reserved codec spellings. Reject `0fs...` and `0fd...` literal
codecs as already selected. Also retire the codec's deprecated `%text` and
`%!BASE64URL` aliases (Foil spellings `'%text` and `'%!BASE64URL`); use the
canonical `$` forms instead. This does not affect the `%` loop rune.

Aura validation of arbitrary runtime values stays deferred. Accepting a lexical
codec does not decide the runtime predicates used by typed pail validation.
Source decoding, literal typing, and runtime validation remain distinct rules.

## Implementation and conformance

The reference pin, canonical non-floating inventory, timestamp/duration forms,
and exclusion of deprecated percent text aliases are selected. The locked input
already has this revision; no dependency update is implied. Verify parser parity,
source encoding/layout, text forms, codec acceptance/rejection, and canonical
round trips. The baseline codec still has the old Boolean polarity and deprecated
percent aliases; those need implementation changes. Existing specimen parsing
checks are not full parser/codec conformance or Foil execution tests.

Evidence: [kernel codec](../src/reaver/quip.rvr),
[codec tests](../src/reaver/quip-tests.rvr),
[Foil surface parser](../src/reaver/foil-sast.rvr),
[specification](../FOIL_1_0_SPEC.md), and
[decision register](../FOIL_1_0_DECISIONS.md).
