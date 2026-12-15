# Build the same text stack as the window driver with Enki's WASI toolchain.
# Only TrueType memory faces and grayscale outlines are used by the gallery.
{ runtime, pkgs }:
runtime.overrideAttrs (_: {
  pname = "goo-fonts";
  src = pkgs.freetype.src;
  dontUnpack = true;
  buildPhase = ''
    tar xf "$src"
    tar xf ${pkgs.harfbuzz.src}
    tar xf ${pkgs.fribidi.src}
    mv freetype-* ft
    mv harfbuzz-* hb
    mv fribidi-* bidi
    sed -i -E '/^#define FT_CONFIG_OPTION_(USE_ZLIB|ENVIRONMENT_PROPERTIES)/d' ft/include/freetype/config/ftoption.h
    echo '#define FT_CONFIG_OPTION_DISABLE_STREAM_SUPPORT' >> ft/include/freetype/config/ftoption.h
    sed -i -n '/tt_driver_class\|sfnt_module_class\|ft_smooth_renderer_class\|psnames_module_class/p' ft/include/freetype/config/ftmodule.h
    common="-mllvm -wasm-enable-sjlj -Oz -DNDEBUG -ffunction-sections -fdata-sections -Ift/include"
    $CC $common -DFT2_BUILD_LIBRARY -c ft/src/base/{ftbase,ftsystem,ftinit,ftdebug,ftmm,ftbitmap,ftglyph,ftfntfmt,ftbbox}.c \
      ft/src/{truetype/truetype,sfnt/sfnt,smooth/smooth,psnames/psnames}.c
    sed 's/@SIZEOF_INT@/4/g; /@FRIBIDI_MSVC_BUILD_PLACEHOLDER@/d; s/@[A-Z_]*@/0/g' bidi/lib/fribidi-config.h.in > bidi/lib/fribidi-config.h
    $CC $common -DHAVE_STDLIB_H -DHAVE_STRING_H -DHAVE_STRINGIZE -Ibidi/lib -c bidi/lib/{fribidi,fribidi-{arabic,bidi,bidi-types,brackets,joining,joining-types,mirroring,run,shape}}.c
    $CC $common -DUTF8PROC_STATIC -c ${pkgs.utf8proc.src}/utf8proc.c
    # WASI libc declares thread-local errno. Keep it even in the small HarfBuzz build.
    sed -i '/^#define HB_NO_ERRNO/d' hb/src/hb-config.hh
    $CXX $common -std=c++17 -fno-exceptions -fno-rtti -DHAVE_FREETYPE -DHB_TINY -c hb/src/harfbuzz.cc
    $AR rcs fonts.a *.o
  '';
  installPhase = ''
    mkdir -p $out/{include,licenses}
    cp fonts.a $out/
    cp -r ft/include/* hb/src/*.h bidi/lib/*.h ${pkgs.utf8proc.src}/utf8proc.h $out/include/
    cp ft/docs/FTL.TXT $out/licenses/FreeType.txt
    cp hb/COPYING $out/licenses/HarfBuzz.txt
    cp bidi/COPYING $out/licenses/FriBidi.txt
    cp ${pkgs.utf8proc.src}/LICENSE.md $out/licenses/utf8proc.txt
  '';
})
