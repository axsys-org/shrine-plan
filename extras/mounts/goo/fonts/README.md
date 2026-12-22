# Font resources

[The font set](../../goo-core/font_set.foil) defines primary face order and fallback
priority. Primary metrics come from the pinned Mash profile for printable
ASCII. The originals are [Inter](https://github.com/google/fonts/tree/main/ofl/inter)
and [Roboto Mono](https://github.com/google/fonts/tree/main/ofl/robotomono).
See [metrics.json](metrics.json) for the fixed weights, hashes and per-face
advances. The source fonts and OFL licenses live here.

For non-ASCII gallery labels, [the Foil reader](../sfnt.foil) extracts nominal
horizontal advances from [the packaged fallbacks](fallback.nix). It reads
Unicode cmap formats 4 and 12 and uses the first covering face. The generated
[profile](../font_data.foil) indexes 64 scalars per page. Each occupied
cell holds a one-based face slot and an advance in that face's em units.
This keeps font parsing off both rendering paths.

Run `extras/mounts/goo/fonts/profile` after changing the pinned files or
fallback order. Add `--check` to compare without writing. Foil checks the
95 printable advances in each of the 14 primary files against the published
metrics, then reads the same six fallback files as native and WASM.
A native override of `PETAFAB_FONT_DIR`
does not change compiled measurements.

These are nominal metrics. HarfBuzz chooses shaped advances for the actual
run, including ligatures and contextual forms. Keep the strict Mash profile
for documents that require reproducible ASCII layout.
