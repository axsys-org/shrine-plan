{
  inputs.nixpkgs.url = "github:nixos/nixpkgs/nixos-25.11";
  inputs.rex = {
    url = "github:liam-fitzgerald/rex/lf/remove-quip-poems";
    flake = false;
  };
  # enki's main. It has the wormholes work (enki PR #59: actor and Mesa handles are host
  # capabilities, libmesa is in the runtime as opset-83 operations), the warm-up and huge
  # pages of a fast start (enki PR #70), the enki-wasm browser runtime (enki PR #79),
  # native arena packing v3 (enki PR #84), and multithreaded actor perf fixes (enki PR #85).
  inputs.enki = {
    url = "github:axsys-org/enki";
  };
  outputs = { self, nixpkgs, rex, enki }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
        "x86_64-darwin"
        "aarch64-darwin"
      ];
      forAllSystems = f: nixpkgs.lib.genAttrs systems f;
      # the world runtime: enki as pinned. It holds what the kernel's networking needs of the runtime:
      # SeqHost, pins as values, Mesa's engine, UDP endpoint, authority and key store, Entropy and Folder.
      runtimeFor = system: enki.packages.${system}.default;
      wasmRuntimeFor = system: enki.packages.${system}.enki-wasm;
      arenasFor = system:
        import ./nix/arenas.nix {
          srcRoot = ./.;
          pkgs = nixpkgs.legacyPackages.${system};
          enkiPkg = runtimeFor system;
        };
    in {
      arenaClosures = (arenasFor "x86_64-linux").closures;
      packages = forAllSystems (system:
        let
          arenas = arenasFor system;
        in {
          runtime = runtimeFor system;
          runtime-wasm = wasmRuntimeFor system;
          inherit (arenas)
            boot-arena
            compiler-arena
            eden-modules-arena
            core-library-arena
            ;
        });
      devShells = forAllSystems (system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
          enkiPkg = runtimeFor system;
          edenTools = [ enkiPkg pkgs.python3 pkgs.lsof ];

          hsPkgs = pkgs.haskellPackages.override {
            overrides = hfinal: hprev: {
              rex = hfinal.callCabal2nix "rex" rex {};
              plan-assembler = hfinal.callCabal2nix "plan-assembler" ./. {};
              # if rex.cabal is in a subdir, use:
              # rex = hfinal.callCabal2nix "rex" (rex + "/subdir") {};
            };
          };
        in {
          eden = pkgs.mkShell { packages = edenTools; };
          default = hsPkgs.shellFor {
            packages = hp: [ hp.plan-assembler ];
            nativeBuildInputs = [
              hsPkgs.ghcid
              hsPkgs.stylish-haskell
              hsPkgs.cabal-install
              pkgs.rlwrap
              pkgs.samply
            ] ++ edenTools;
            # buildInputs = with hsPkgs; [
            #   text primitive pretty-show containers deepseq
            #   optics ghc-prim mtl transformers cryptohash-sha256
            #   base58-bytestring vector network rex
            # ];
          };
        });
      checks = forAllSystems (system:
        let
          pkgs = nixpkgs.legacyPackages.${system};
          enkiPkg = runtimeFor system;
        in {
          default = pkgs.runCommand "reaver-tests" {
            nativeBuildInputs = [ enkiPkg pkgs.python3 ];
          } ''
            cp -R ${self} repo
            chmod -R u+w repo
            cd repo
            x/check > test.log 2>&1 || {
              cat test.log
              exit 1
            }
            mkdir -p $out
            cp test.log $out/
            for run in .check/run-*; do
              report="$out/$(basename "$run")"
              mkdir -p "$report"
              cp "$run/results.json" "$report/"
              for group in "$run"/*/; do
                dest="$report/$(basename "$group")"
                mkdir -p "$dest"
                cp "$group/input" "$group/out.log" "$group/result.json" "$dest/"
              done
            done
          '';
        });
    };
}
