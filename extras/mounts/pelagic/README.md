# Pelagic

A scroll-driven ocean atlas. The site runs one Foil program locally with Enki/Wisp in WebAssembly. A static HTTP server supplies the build. Once loaded, it works offline.

## Build and run

Install the [static site toolchain](../petafab-engine/DEVELOPING.md#toolchain) and Node. From the Shrine root, build into an empty directory.

```sh
extras/mounts/pelagic/build .check/pelagic
node extras/mounts/goo/wasm/serve.mjs .check/pelagic 8770
```

Open [Pelagic](http://127.0.0.1:8770/). Scroll, swipe or drag the depth scale. Page Up, Page Down and the left and right arrows step through the stops. Home and End jump to the beginning and end. Select an animal's plus sign to read its field notes. Press and hold over the water for a magnifying lens. Sound is opt-in.

## Where the work runs

- [dive.foil](dive.foil) exports `pelagic/program`. It decodes the session, tests pointer coordinates against the current controls, tracks press, drag, release and cancellation, handles keyboard focus and activation, and drives the timeline. Its reply includes the next token, device requests, cursor, controls, shader parameters and paint items. A pointer move that only changes the shader can reuse the last display list.
- [interface.foil](interface.foil) lays out the atlas, guide, notes, controls and hit regions. The hero, three stories and finale are retained as five plates until the viewport changes.
- [letters.foil](../petafab-engine/letters.foil) chooses the face and size, wraps words, sets tracking, computes baselines and emits indexed vector instances with offsets in thousandths of a pixel. The index addresses an outline in [paths.json](../petafab-engine/assets/paths.json). Browser font selection, shaping, measurement and text drawing are unnecessary.
- [ocean.foil](ocean.foil) supplies the content, texture framing, sampled depth and GLSL ES fragment source. The track runs from 0 to 3000, with the turn at 2600. The illustrations and depth progression are illustrative. See [NOAA on light penetration](https://oceanservice.noaa.gov/facts/light_travel.html) for the zones.
- [The browser shell](../petafab-engine/browser/host.mjs) is the browser adapter. It forwards device events, handles the clock and requested platform effects, mirrors controls for accessibility, fills vector paths with Canvas 2D and runs the supplied shader through WebGL 2. Without WebGL 2 it uses still images. Reduced motion disables continuous animation and interpolated jumps.

### Pin interface

Every call passes nine strings in order, `token, op, x, y, key, timeMs, width, height, flags`. Start with an empty token. Request `manifest` once, `layout` on viewport changes and `init` for the first frame. Feed the returned token into each subsequent event. Send `clock` while the reply requests ticks. Coordinates are CSS pixels. For wheel events the two axes carry the positive and negative parts of the vertical delta, and key carries the delta mode. See the [device flags and stage contract](../petafab-engine/API.md).

## Desktop and mobile

Open the served site in a browser. Pelagic uses WebGL 2 when available and displays a still image otherwise. The [native Linux stage](../petafab-engine/README.md#native-linux) currently handles vector applications only.

## Artwork

The four ocean illustrations were generated for Pelagic with OpenAI image generation in Codex. The [WebP files](assets/) are the deployable assets. The original 1672 × 941 PNGs are not build inputs.

ImageMagick 7.1.2-36 reproduced each file byte for byte with `magick source.png -quality QUALITY output.webp` and the settings below.

| Asset | Quality | Original PNG SHA-256 |
| --- | ---: | --- |
| [Angler](assets/angler.webp) | 94 | `0c36be9e80ba316c09a14d68a35c8dd7b237b1997e54a628ad219f4578eeff6f` |
| [Nettle](assets/nettle.webp) | 94 | `357d102fc6aa074f52727d1eeb63f2753e50ca32dd7528238d9b5d817221ced1` |
| [Shoal](assets/shoal.webp) | 92 | `31896ef257395ae42d96a76406ddff156bb263ddcc939e91831ea2c408557205` |
| [Squid](assets/squid.webp) | 94 | `61a58d8e9c1f99652f8316fc521142de3861cb4e4356787041f68a0633545986` |

## Verify

Run `node extras/mounts/pelagic/test.mjs` with Playwright, Chromium and a running build. Set `PLAYWRIGHT_PACKAGE`, `CHROMIUM` or `PELAGIC_URL` to override defaults. The test disables browser text APIs, checks positioned vectors and screenshot pixels, exercises the controls offline on desktop and emulated touch, and sweeps all 3,001 positions using the real WASM pin.
