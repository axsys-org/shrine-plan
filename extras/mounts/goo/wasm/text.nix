{ renderer, api }:
let
  lock = builtins.fromJSON (builtins.readFile ../../../../flake.lock);
  ref = lock.nodes.enki.locked;
  enki = builtins.getFlake "github:${ref.owner}/${ref.repo}/${ref.rev}";
  runtime = enki.packages.${builtins.currentSystem}.enki-wasm;
  pkgs = enki.inputs.nixpkgs.legacyPackages.${builtins.currentSystem};
  fonts = import ./fonts.nix { inherit runtime pkgs; };
  include = name: builtins.path { path = renderer + "/" + name; inherit name; };
in runtime.overrideAttrs (_: {
  pname = "goo-text";
  src = ./text.cpp;
  dontUnpack = true;
  buildPhase = ''
    cp ${builtins.path { path = api; name = "text-api.h"; }} text-api.h
    cp ${builtins.path { path = (builtins.dirOf api) + "/display-plan.h"; name = "display-plan.h"; }} display-plan.h
    cp ${./paths.h} paths.h
    cp ${./icon-path.h} icon-path.h
    cp ${./display-list.h} display-list.h
    cp ${include "display.h"} display.h
    cp ${include "text.h"} text.h
    cp ${include "input_mask.hpp"} input_mask.hpp
    cp ${include "outline.h"} outline.h
    cp ${include "font_outline.h"} font_outline.h
    cp ${include "scene_bidi.hpp"} scene_bidi.hpp
    cp ${include "raster.h"} raster.h
    cp ${include "foil_input.h"} foil_input.h
    $CXX -mexec-model=reactor -ffp-contract=off -O3 -std=c++20 -fno-exceptions -fno-rtti -mllvm -wasm-enable-sjlj -Wl,-z,stack-size=262144 \
      -I. -I${fonts}/include "$src" ${fonts}/fonts.a -lsetjmp -o text.wasm
  '';
  installPhase = ''
    install -Dm644 text.wasm $out/text.wasm
    cp -r ${fonts}/licenses $out/
    cp -r ${import ../fonts/fallback.nix} $out/fallback
  '';
})
