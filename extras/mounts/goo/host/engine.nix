# Keep the locked toolchain. Until Enki publishes its mailbox API, build
# all of the native runtime from one checkout (including PLAN and GC).
let
  lock = builtins.fromJSON (builtins.readFile ../../../../flake.lock);
  ref = lock.nodes.enki.locked;
  enki = builtins.getFlake "github:${ref.owner}/${ref.repo}/${ref.rev}";
  env = builtins.getEnv "ENKI_ROOT";
  checkout = if env == "" then ../../../../../enki else builtins.toPath env;
  packages = enki.packages.${builtins.currentSystem};
  lib = enki.inputs.nixpkgs.lib;
  local = lib.fileset.toSource {
    root = checkout;
    fileset = lib.fileset.unions (map (name: checkout + "/${name}")
      ["Makefile" "pkg" "tools" "tests" "web" ".clang-format" ".clang-tidy"]);
  };
  header = checkout + "/pkg/enki/include/enki/actor.h";
in if builtins.pathExists header && lib.hasInfix "er_mt_executor_listen" (builtins.readFile header)
then packages.enki-release.overrideAttrs (_: { src = local; })
else throw "Set ENKI_ROOT to the Enki checkout with the resident executor and mailbox API"
