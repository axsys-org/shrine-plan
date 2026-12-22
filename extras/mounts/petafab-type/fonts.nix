# Native builds use the same fixed font files and integrity hashes as the web profile.
let
  ref = (builtins.fromJSON (builtins.readFile ../../../flake.lock)).nodes.enki.locked;
  enki = builtins.getFlake "github:${ref.owner}/${ref.repo}/${ref.rev}";
  pkgs = enki.inputs.nixpkgs.legacyPackages.${builtins.currentSystem};
  lock = (builtins.fromJSON (builtins.readFile ./package-lock.json)).packages;
  prefix = "node_modules/@expo-google-fonts/";
  fonts = builtins.filter (pkgs.lib.hasPrefix prefix) (builtins.attrNames lock);
  unpack = name: let
    asset = pkgs.lib.removePrefix prefix name;
    archive = pkgs.fetchurl { url = lock.${name}.resolved; hash = lock.${name}.integrity; };
  in ''
    tar -xOf ${archive} --wildcards 'package/400Regular/*.ttf' > "$dir/${asset}.ttf"
    tar -xOf ${archive} package/LICENSE_FONT > "$dir/${asset}-OFL.txt"
  '';
in pkgs.runCommand "petafab-type-fonts" {} ''
  dir="$out/assets/type"
  mkdir -p "$dir"
  cp ${../goo/fonts}/{Inter,RobotoMono}.ttf ${../goo/fonts}/{Inter,RobotoMono}-OFL.txt "$dir/"
  ${pkgs.lib.concatMapStrings unpack fonts}
''
