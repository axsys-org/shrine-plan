let
  lock = builtins.fromJSON (builtins.readFile ../../../../flake.lock);
  ref = lock.nodes.enki.locked;
  input = builtins.getFlake "github:${ref.owner}/${ref.repo}/${ref.rev}";
  enki = assert input.sourceInfo.narHash == ref.narHash; input;
  env = builtins.getEnv "ENKI_ROOT";
  packages = enki.packages.${builtins.currentSystem};
  lib = enki.inputs.nixpkgs.lib;
  local = lib.fileset.toSource {
    root = checkout;
    fileset = lib.fileset.unions (map (name: checkout + "/${name}")
      ["Makefile" "pkg" "tools" "tests" "web" ".clang-format" ".clang-tidy"]);
  };
  checkout = if env == "" then enki.outPath
    else if lib.hasPrefix "/" env then /. + env
    else throw "ENKI_ROOT must be an absolute path.";
  pkgs = enki.inputs.nixpkgs.legacyPackages.${builtins.currentSystem};
  # The native backport is specific to this lock. A newer Enki with
  # both APIs can be consumed directly, without reapplying either patch.
  resident = lib.hasInfix "er_mt_executor_listen" (builtins.readFile (checkout + "/pkg/enki/include/enki/actor.h"));
  # The publisher writes a native arena before pack exports the portable pin.
  # Match its on-disk format, including a newer reader's legacy layout.
  layouts = tree: lib.splitString "\n" (builtins.readFile (tree + "/pkg/plan/src/store_native.c"));
  layout = lib.head (lib.concatMap
    (line: let m = builtins.match "#define[[:blank:]]+N_LAYOUT[[:blank:]]+([0-9]+)u?" line;
           in if m == null then [] else m) (layouts enki.outPath));
  compatible = lib.any (line: builtins.match
    "#define[[:blank:]]+N_LAYOUT(_V${layout})?[[:blank:]]+${layout}u?" line != null) (layouts checkout);
  coord = builtins.readFile (checkout + "/pkg/plan/src/rplan_coord.c");
  await = lib.hasInfix "pl_op83_await" coord;
  actorNat = lib.hasInfix "pl_op83_actor_nat" coord;
  patches = if env == "" && ref.rev == "ab4779403bd8a7beff0c67fd9952f56e683b7f8f"
    then [ ./enki-resident.patch ./enki-coord.patch ]
    else if !resident then throw (if env == ""
      then "The locked Enki lacks resident mailboxes. Review the Mondo backport for ${ref.rev}."
      else "ENKI_ROOT lacks the resident mailbox API. Unset it to use the locked build.")
    else if env != "" && !compatible then
      throw "ENKI_ROOT must read native arena layout v${layout} from the locked Wisp. Unset it to use the locked build."
    else if await != actorNat then throw "Enki has only part of the WASM coordination API."
    else lib.optional (!await) ./enki-coord.patch;
  src = pkgs.applyPatches {
    name = "enki-resident-source";
    src = if env == "" then packages.enki-release.src else local;
    inherit patches;
    patchFlags = [ "-p1" "--fuzz=0" ];
  };
  runtime = pkg: pkg.overrideAttrs (_: { inherit src; });
in {
  inherit src;
  native = packages.enki-release.overrideAttrs (_: {
    src = if lib.hasInfix "er_mt_executor_blocking" (builtins.readFile (checkout + "/pkg/enki/include/enki/actor.h"))
      && lib.hasInfix "er_http_revoke" (builtins.readFile (checkout + "/pkg/enki/src/actor_internal.h"))
      then src else pkgs.applyPatches {
        inherit src;
        name = "enki-native-feet";
        patches = [ ./enki-feet.patch ];
        patchFlags = [ "-p1" "--fuzz=0" ];
      };
  });
  wasm = runtime packages.enki-wasm;
}
