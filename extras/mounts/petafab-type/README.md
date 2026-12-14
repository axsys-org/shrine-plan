# Petafab type

[Foil API](text.foil) · [Specimen](demo.foil) · [Editor](../petafab-editor/layout.foil) · [Driver](typography.mjs) · [Tests](test.mjs)

Use this optional profile for editable Unicode or mixed scripts. The compact [outline banks](../petafab-engine/letters.foil) remain available in the same stage for static ASCII. An application using only those banks incurs no additional font or shaping downloads.

## Run the specimen

From the Shrine root with the [engine toolchain](../petafab-engine/DEVELOPING.md#toolchain) and npm installed, run one of the following commands.

```sh
extras/mounts/petafab-engine/dev type
extras/mounts/petafab-engine/check --build type
```

The first command starts the [paired preview](http://127.0.0.1:8775/). Click a glyph to move the caret. The number above the paragraph is its UTF-8 byte offset. Try the combining accent, the Hebrew run, or the family emoji. Resizing preserves the logical caret.

The second command builds the standalone site and checks the same pin in Node and offline Chromium. Set `GOO_SDL_DRIVER` to a built `goo-sdl.node` to also check offscreen SDL pixels. Override the output directory with `TYPE_SITE`. Omit `--build` on subsequent runs to reuse it.

## Integrate with a stage

1. Add `petafab-type` to the source mount's dependencies and import `- petafab_type/text`. The [sample build](build) sets `PETAFAB_TYPE=1` for the regular engine builder. The [installer](install) copies the type driver, fonts and notices into that site only. It uses the locked npm graph, disables install scripts and leaves its temporary dependencies outside the served directory.
2. Include `(goo_paint/flag "typography" .true)` in the manifest. The browser and SDL hosts load HarfBuzz WASM and the font files before the first resize. If opening a stage yourself, use `stage.setTypography(await openTypography(assets))` and pass the same provider as `type` to `vectorLayer`. Close the provider and stage when disposing a custom host.
3. Before the application reducer, handle `? (eq op "breaks") (typeset/breaks key)`. This is a pure query. It returns an array of cuts and does not update any session data.
4. For plain text, emit a paint item directly. For precise carets, return a `shape` field beside the session token when the content, font or available width changes. The stage synchronously resumes the same pin with `op="shaped"`. Decode `key` with `typeset/read`. Keep the same text, font, pixel size and width across measurement, selection paint and glyph paint.

| Foil call | Result |
| --- | --- |
| `typeset/line text px ink x baseline` | Sans line at a logical baseline |
| `typeset/request text px` | Matching sans measurement field |
| `typeset/wrapped text px width ink x baseline leading` | Monospaced text with explicit width and line spacing |
| `typeset/wrap_request text px width` | Matching monospaced measurement field |
| `typeset/paint text px width face ink x baseline leading` | Explicit profile and placement. Use `"sans"` or `"mono"`. Zero width preserves hard breaks only. |
| `typeset/measure text px width face` | Matching measurement field |
| `typeset/read key` | Logical gap records ordered by UTF-8 byte index, each with relative pixel x and zero-based line |
| `typeset/at gaps byte` | Last gap at or before the requested byte |
| `typeset/hit gaps line x` | Nearest byte gap on a visual line |
| `typeset/highlight text px width start end ink x y leading thickness` | Visual fragments of a monospaced selection or preedit underline. Use a sorted half-open byte range and the top of the first band as y. |

## What crosses the boundary

The driver uses `Intl.Segmenter` to enumerate extended graphemes, bidi-js to resolve embedding levels, and HarfBuzz to shape runs of a single face and direction. It maps UTF-16 cluster indices back to UTF-8 bytes. Font selection preserves an entire grapheme when a fallback is required. Missing graphemes produce one visible replacement character and a `missing` entry with the original byte range.

Foil specifies face, size, width, leading and placement. When a paragraph exceeds the requested span, the provider calls the resident pin with `breaks` and a pipe-separated packet of width, size and grapheme advances in millionths of an em. [The Foil policy](text.foil) greedily cuts at grapheme boundaries and lets one oversized grapheme take a line. HarfBuzz reshapes each side independently and rechecks the width so contextual forms reflect their new surroundings. The final `shaped` payload is a pipe-separated sequence of `byte,x,line` triples.

The same retained result drives measurement, selection and drawing. The [vector driver](../petafab-engine/vector.mjs) uses positioned outlines for both Canvas 2D and Skia. It never asks either platform to measure or draw a string. One provider retains up to 48 shape results and 2,048 fallback choices. The vector layer retains up to 2,048 glyph paths.

## Coverage and limits

The optional site adds approximately 8.5 MiB uncompressed with the current lock. The largest resource is Noto Sans JP. Fonts are Inter, Roboto Mono, Noto Sans Arabic, Hebrew, Devanagari and JP, and monochrome Noto Emoji. The [lockfile](package-lock.json) pins the additional fonts and libraries. Keep `assets/type` and `engine/type` together, including the font and dependency notices. Initial installation may require access to the npm registry.

This profile uses a fixed font set and horizontal lines. It has no dynamic system-font discovery or color emoji. Logical stops inside multi-grapheme ligatures divide the advance evenly. A soft boundary has one downstream caret, and coincident bidi positions use the first nearest logical gap. The greedy policy targets code fields. It has no word hyphenation or language-specific paragraph breaking. Browser and Node grapheme segmentation can differ if their Unicode databases differ. Current checks exercise the listed scripts in desktop Chromium and offscreen Linux SDL.
