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

The second command builds the standalone site and checks the same pin in Node and offline Chromium. Override the output directory with `TYPE_SITE`. Omit `--build` on subsequent runs to reuse it.

## Native stages

From the Shrine root, build a native specimen and run its [contract checks](../petafab-engine/native/typography-test.cpp) on Linux.

```sh
engine=extras/mounts/petafab-engine
"$engine/build" --native petafab-type .check/type-native
"$engine/native/build" .check/driver
cmake --build .check/driver --target typography-test
.check/driver/typography-test .check/type-native
.check/driver/petafab .check/type-native
```

Pass a built [Goobase.app](../petafab-engine/README.md#native-ios-simulator)
as the second argument to `typography-test` to check its published font set,
prepared-line reuse, fallback, bidi order and Foil line breaks with the same
provider. The test opens the pin and fonts without launching the app.

The [Apple app builder](../petafab-engine/README.md#native-ios-simulator) accepts the same site. Keep `assets/type` and its font notices with the pin. The [native stage](../petafab-engine/native/stage.hpp) resolves HarfBuzz with ICU on Linux or Core Text on Apple. Both return UTF-8 byte gaps and ask Foil for soft breaks. The native renderer reuses each shaped run for caret placement, selection and Slug outlines. Small platform differences in advances can affect a wrap near a threshold.

The shape cache belongs to one stage. Changing the profile requires remounting. If the Slug bank fills, the driver retires it and rebuilds the current frame once. A single frame must fit in the bank. Shaping support is independent of keyboard, clipboard and IME services.

## Integrate with a stage

1. Add `petafab-type` to the mount's dependencies and import `-* '/petafab_type/text`. The engine builder includes the [type driver, fonts and notices](install) for these sites automatically.
2. Use `typeset/mount title typeset/bundled options update` to publish the font profile and require `/io/text/shape`. The browser prepares HarfBuzz before the first resize. Custom browser hosts call `openTypography(assets,stage.manifest.fontSet)`, pass the result to `stage.setTypography` and `vectorLayer`, then close the provider and stage at disposal. A host without an accepted provider rejects the mount.
3. `typeset/mount` handles the pure `breaks` query before event decoding. The reducer only handles application events and measurement replies.
4. For plain text, emit a paint item directly. For precise carets, return a `shape` field beside the session token when the content, font or available width changes. The stage synchronously resumes the same pin with `op="shaped"`. Decode `key` with `typeset/read`. Keep the same text, font, pixel size and width across measurement, selection paint and glyph paint.

| Foil call | Result |
| --- | --- |
| `typeset/line text px ink x baseline` | Sans line at a logical baseline |
| `typeset/request text px` | Matching sans measurement field |
| `typeset/wrapped text px width ink x baseline leading` | Monospaced text with explicit width and line spacing |
| `typeset/wrap_request text px width` | Matching monospaced measurement field |
| `typeset/paint text px width face ink x baseline leading` | Any named face in the mounted profile. Zero width preserves hard breaks only. |
| `typeset/measure text px width face` | Matching measurement field |
| `typeset/read key` | Logical gap records ordered by UTF-8 byte index, each with relative pixel x and zero-based line |
| `typeset/at gaps byte` | Last gap at or before the requested byte |
| `typeset/hit gaps line x` | Nearest byte gap on a visual line |
| `typeset/highlight text px width start end ink x y leading thickness` | Visual fragments of a monospaced selection or preedit underline. Use a sorted half-open byte range and the top of the first band as y. |
| `typeset/band text px width face start end ink x y leading thickness` | The same selection for any named face |

## Choose fonts in Foil

Replace `typeset/bundled` with a family. Each asset key names a file under `assets/type` without the `.ttf` extension. Supply extra files and their licenses when packaging custom fonts.

```foil
+ editorial
  ^ typeset/family
  | typeset/family
      [(typeset/font "sans" "Inter" row[str]/empty ./true)
       (typeset/face "title" "Inter" row[str]/empty ./false [(goo_paint/n "wght" 650)])
       (typeset/font "mono" "RobotoMono" row[str]/empty ./false)
       (typeset/font "hebrew" "noto-sans-hebrew" ["Hebrew"] ./true)] "mono"
```

Script preferences use Unicode Script names or `Emoji`. A grapheme tries its preferred script face, the requested face, then faces marked `./true` in declaration order. The last argument names a face covering U+FFFD. The driver loads each file once and gives every name its own immutable HarfBuzz font. It checks numeric axis coordinates against that file’s actual ranges. The specimen's `display` and `sans` share Inter bytes and retain separate outlines and advances.

## What crosses the boundary

The driver uses `Intl.Segmenter` to enumerate extended graphemes, bidi-js to resolve embedding levels, and HarfBuzz to shape runs of a single face and direction. It maps UTF-16 cluster indices back to UTF-8 bytes. Font selection preserves an entire grapheme when a fallback is required. Missing graphemes produce one visible replacement character and a `missing` entry with the original byte range.

Foil specifies face, size, width, leading and placement. When a paragraph overflows, the provider calls the resident pin with `breaks`. [Foil](line_breaks.foil) greedily cuts at grapheme boundaries and lets one oversized grapheme take a line. For equal measured advances it calculates the stride once. A fallback or ligature can change the advances even in a monospaced font, so the test uses the measurements themselves. The provider reshapes each side and rechecks its width for contextual forms. The final `shaped` payload is a pipe-separated sequence of `byte,x,line` triples.

[Native providers](../petafab-engine/native/typography.hpp) pass width, font size and a PLAN row of grapheme advances in millionths of an em directly to a small compiled Foil kernel. The return value borrows a row of cut indices until the next call. The browser stage still accepts pipe-separated decimals and passes the same values to the same Foil law. Only an explicit editor measurement requests the portable caret string.

The same retained result drives measurement, selection and drawing. The [vector driver](../petafab-engine/vector.mjs) uses positioned outlines for Canvas 2D. It never asks the platform to measure or draw a string. One provider retains up to 48 shape results and 2,048 fallback choices. The vector layer retains up to 2,048 glyph paths.

## Coverage and limits

The optional site adds approximately 8.5 MiB uncompressed with the current lock. The largest resource is Noto Sans JP. Fonts are Inter, Roboto Mono, Noto Sans Arabic, Hebrew, Devanagari and JP, and monochrome Noto Emoji. The [lockfile](package-lock.json) pins the additional fonts and libraries. Keep `assets/type` and `engine/type` together, including the font and dependency notices. Initial installation may require access to the npm registry.

Profiles are fixed at mount time and use horizontal lines. There is no dynamic system-font discovery or color emoji. Logical stops inside multi-grapheme ligatures divide the advance evenly. A soft boundary has one downstream caret, and coincident bidi positions use the first nearest logical gap. The greedy policy targets code fields. It has no word hyphenation or language-specific paragraph breaking. Browser and Node grapheme segmentation can differ if their Unicode databases differ. Current checks exercise the listed scripts in desktop Chromium.
