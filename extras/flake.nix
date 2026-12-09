{
  inputs.nixpkgs.url = "github:nixos/nixpkgs/nixos-25.11";
  inputs.mash = {
    type = "git";
    url = "https://github.com/axsys-org/mash.git";
    rev = "16b8a9079e8a45dc2681cf3210e1d186e5cbe622";
    allRefs = true;
    inputs.nixpkgs.follows = "nixpkgs";
  };
  outputs = { self, nixpkgs, mash }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" "x86_64-darwin" "aarch64-darwin" ];
      each = nixpkgs.lib.genAttrs systems;
    in {
      packages = each (system: {
        mash-workspace = mash.packages.${system}.workspace;
        # The JS and CSS that the debugger and Explorer mounts serve, built from their sources and the
        # pinned Mash workspace. x/bundles puts them beside the sources, where a world reads a mount.
        bundles = nixpkgs.legacyPackages.${system}.runCommand "shrine-mount-bundles" {
          nativeBuildInputs = [ mash.packages.${system}.nodejs mash.packages.${system}.pnpm
            nixpkgs.legacyPackages.${system}.python3 ];
          MASH_NIX_ROOT = "${mash.packages.${system}.workspace}";
          src = nixpkgs.lib.fileset.toSource {
            root = ./.;
            fileset = nixpkgs.lib.fileset.unions [ ./flake.lock ./mounts/debugger ./mounts/explorer ./mounts/goo ];
          };
        } ''
          cp -R $src extras
          chmod -R u+w extras
          export HOME=$TMPDIR
          mkdir -p $out/debugger $out/explorer
          DEBUG_OUTPUT_ROOT=$out/debugger node extras/mounts/debugger/build-debug.mjs
          node extras/mounts/explorer/build-topoi.mjs $out/explorer
          node extras/mounts/explorer/build-patch.mjs $out/explorer
        '';
      });
      devShells = each (system: {
        debugger = nixpkgs.legacyPackages.${system}.mkShell {
          packages = [ mash.packages.${system}.nodejs mash.packages.${system}.pnpm
            nixpkgs.legacyPackages.${system}.python3 ];
          MASH_NIX_ROOT = "${mash.packages.${system}.workspace}";
        };
      });
      lib.mounts = builtins.attrNames (builtins.readDir ./mounts);
    };
}
