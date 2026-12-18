let
  lock = builtins.fromJSON (builtins.readFile ../../../../flake.lock);
  ref = lock.nodes.enki.locked;
  enki = builtins.getFlake "github:${ref.owner}/${ref.repo}/${ref.rev}";
  env = builtins.getEnv "ENKI_ROOT";
  packages = enki.packages.${builtins.currentSystem};
  lib = enki.inputs.nixpkgs.lib;
  local = lib.fileset.toSource {
    root = checkout;
    fileset = lib.fileset.unions (map (name: checkout + "/${name}")
      ["Makefile" "pkg" "tools" "tests" "web" ".clang-format" ".clang-tidy"]);
  };
  checkout = /. + env;
  pkgs = enki.inputs.nixpkgs.legacyPackages.${builtins.currentSystem};
  # Drop this backport once the lock includes the resident mailbox API
  # and the corresponding WASM coordination operations.
  patches = if env == "" then
    assert ref.rev == "54a45f1dfa5b108daeb897167d3071f5797d132e";
    [ ./enki-resident.patch ./enki-coord.patch ]
  else if !(lib.hasInfix "er_mt_executor_listen" (builtins.readFile (checkout + "/pkg/enki/include/enki/actor.h")))
    then throw "ENKI_ROOT lacks the resident mailbox API. Unset it to use the locked build."
  else lib.optional (!(lib.hasInfix "pl_op83_await" (builtins.readFile (checkout + "/pkg/plan/src/rplan_coord.c"))))
    ./enki-coord.patch;
  src = pkgs.applyPatches {
    name = "enki-resident-source";
    src = if env == "" then packages.enki-release.src else local;
    inherit patches;
    patchFlags = [ "-p1" "--fuzz=0" ];
  };
  runtime = pkg: pkg.overrideAttrs (_: { inherit src; });
in {
  inherit src;
  native = runtime packages.enki-release;
  wasm = runtime packages.enki-wasm;
}
