# Shrine + Foil

This contains an implementation of Reaver, a Scheme-like language for
the PLAN ISA.  Because Reaver is implemented directly in PLAN Assembly,
any implementation of PLAN should be able to run this code.

Probably the best way to jump into Reaver dev is to look at the
stdlib, and just start extending that.  I also write up a quick manual
[here](doc/reaver.md).

Foil's selected language contract is in the
[Foil 1.0 specification](FOIL_1_0_SPEC.md), with settled choices, explicit
deferrals, and implementation work in [the decision register](FOIL_1_0_DECISIONS.md).
The [Rex/literal profile](note/foil-1.0-rex-literal-profile.md) fixes the reference
grammar and codec boundary; compiler conformance is not yet established.
[FOIL_CONTEXT.md](FOIL_CONTEXT.md) provides practical language guidance, though
some passages describe older behavior; the specification records the target rules.
See [the source-layer guide](src/foil/README.md) for runtime organization.



Builder activation is [outside the 1.0 scope](FOIL_1_0_SPEC.md#14-excluded-builder-extension).
The [production syntax samples](note/foil-1.0-production-samples.md) include
ordinary UI construction alongside codecs, state updates, and other dense code.
[New-style specimens](note/foil-1.0-new-style-specimens.md) show the selected 1.0
notation applied to those examples, alongside the original code.
The [aesthetics review primer](note/foil-1.0-aesthetics-primer.md) introduces
the notation and all 18 specimens without requiring prior design context.

Shared namespace slot keys and their documentation format are described in
[slots/README.md](slots/README.md).

For interactive Foil applications, start with the [Mondo developer guide](extras/mounts/petafab-engine/DEVELOPING.md).
It covers Goo components, the Petafab runtime and native and browser builds.
