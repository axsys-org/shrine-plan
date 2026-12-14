# Goo paint

The shared Foil paint records live in [paint.foil](paint.foil). This mount owns the existing logical module `goo_app/petafab_paint`. Both [Goo](../goo/README.md) and [Petafab engine](../petafab-engine/README.md) depend on it. A stage can now load without publishing the full component catalog.

The original Goo file path is a compatibility symlink. Change the canonical source here and run `extras/mounts/petafab-engine/check unit` from the Shrine root. The two drivers use different sets of paint commands. The [stage API](../petafab-engine/API.md) documents the vector subset.
