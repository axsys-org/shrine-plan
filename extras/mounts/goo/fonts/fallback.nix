# Pack the same memory faces and notices for native and browser releases.
let
  ref = (builtins.fromJSON (builtins.readFile ../../../../flake.lock)).nodes.enki.locked;
  enki = builtins.getFlake "github:${ref.owner}/${ref.repo}/${ref.rev}";
  pkgs = enki.inputs.nixpkgs.legacyPackages.${builtins.currentSystem};
in pkgs.runCommand "goo-fallback" {} ''
  mkdir -p "$out"
  cp ${pkgs.noto-fonts}/share/fonts/noto/Noto{NaskhArabic,SansHebrew,SansDevanagari,SansSymbols}.ttf "$out/"
  cp ${pkgs.noto-fonts-monochrome-emoji}/share/fonts/noto/NotoEmoji.ttf "$out/"
  cp ${./Inter.ttf} "$out/inter-fallback.ttf"
  cp ${./Inter-OFL.txt} "$out/Inter-OFL.txt"
  {
    echo 'Copyright 2022 The Noto Project Authors (https://github.com/notofonts/arabic)'
    echo 'Copyright 2024 The Noto Project Authors (https://github.com/notofonts/hebrew)'
    echo 'Copyright 2022 The Noto Project Authors (https://github.com/notofonts/devanagari)'
    echo 'Copyright 2022 The Noto Project Authors (https://github.com/notofonts/symbols)'
    echo 'Noto Emoji Copyright 2013, 2022 Google Inc. All Rights Reserved.'
    tail -n +2 ${./Inter-OFL.txt}
  } > "$out/Noto-OFL.txt"
''
