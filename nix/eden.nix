# The runtime that flake.lock pins, for x/eden.
#
# This is not read through the flake. A flake reference copies the whole checkout into the Nix store,
# and this reads only flake.lock.
let
  lock = builtins.fromJSON (builtins.readFile ../flake.lock);
  enki = lock.nodes.${lock.nodes.${lock.root}.inputs.enki}.locked;
in (builtins.getFlake "github:${enki.owner}/${enki.repo}/${enki.rev}").packages.${builtins.currentSystem}.default
