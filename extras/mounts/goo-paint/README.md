# Goo paint

The shared Foil paint records live in [paint.foil](paint.foil). This mount owns the existing logical module `goo_app/petafab_paint`. Both [Goo](../goo/README.md) and [Petafab engine](../petafab-engine/README.md) depend on it. A stage can now load without publishing the full component catalog.

[Surface layers](surface.foil) share Goo bounds across input and rendering.
`surface/program[s]` keeps typed state per mounted view. Its output is a row
of packed layers. For input, an empty row leaves the previous projection
in place and passes the gesture to the parent. [The loupe](loupe.foil)
demonstrates independent controls over one live texture. See the
[device check](../geometry/README.md#composite-a-camera-texture).

The original Goo file path is a compatibility symlink. Change the canonical source here and run `extras/mounts/petafab-engine/check unit` from the Shrine root. The two drivers use different sets of paint commands. The [stage API](../petafab-engine/API.md) documents the vector subset.
