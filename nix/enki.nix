# Use Enki's own packages, including its native link dependencies.
let
  lock = (builtins.fromJSON (builtins.readFile ../flake.lock)).nodes.enki.locked;
  local = builtins.getEnv "ENKI_ROOT";
  enki = if local == "" then
      let f = builtins.getFlake "github:${lock.owner}/${lock.repo}/${lock.rev}";
      in assert f.sourceInfo.narHash == lock.narHash; f
    else if builtins.substring 0 1 local == "/" then builtins.getFlake "git+file://${local}"
    else throw "ENKI_ROOT must be an absolute path to an Enki checkout.";
  packages = enki.packages.${builtins.currentSystem};
  src = toString packages.enki-release.src;
  has = file: symbol: enki.inputs.nixpkgs.lib.hasInfix symbol
    (builtins.readFile (enki.outPath + "/pkg/${file}"));
in if !(has "enki/include/enki/actor.h" "er_mt_executor_listen"
  && has "plan/src/op.c" "\"JoinScope\"")
then throw "This build needs resident Enki with direct lifecycle operations. Set ENKI_ROOT to the integrated checkout."
else {
  inherit src;
  native = packages.enki-release;
  wasm = packages.enki-wasm;
}
