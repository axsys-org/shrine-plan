{ native ? false }:
let
  lock = builtins.fromJSON (builtins.readFile ../../../../flake.lock);
  ref = lock.nodes.enki.locked;
  enki = builtins.getFlake "github:${ref.owner}/${ref.repo}/${ref.rev}";
  python = enki.inputs.nixpkgs.legacyPackages.${builtins.currentSystem}.python3;
  runtime = enki.packages.${builtins.currentSystem}.enki;
  keepSmallHeap = native && runtime.stdenv.isLinux;
in runtime.overrideAttrs (_: {
  pname = "goo-plan-session";
  src = if native then ./plan.c else ./session.c;
  dontUnpack = true;
  buildPhase = ''
    # Keep the workspace's two 256 KiB semispaces across collections.
    # Trigger Enki's existing grow policy when a collection cannot provide
    # its target headroom (half the survivors plus the pending allocation).
    ${if keepSmallHeap then ''
      substitute ${runtime.src}/pkg/plan/src/heap.c heap.c --replace-fail \
        'pl_space_discard(h->to, h->cells);' \
        'if (h->cells > (1u << 15)) pl_space_discard(h->to, h->cells);' \
        --replace-fail 'if (h->free + cells > h->limit)' \
        'if (cells + h->live_cells / 2 > pl_gc_headroom(t))'
      $CC -O3 -DNDEBUG -fPIC -I${runtime}/include -I${runtime.src}/pkg/plan/src -c heap.c
    '' else ""}
    $CC -O3 -DNDEBUG -shared -fPIC -I${runtime}/include -I${runtime.src}/pkg/plan/src \
      ${if native then "" else "-I${python}/include/python${python.pythonVersion}"} -include ${../wasm/enki-session.c} "$src" \
      ${if keepSmallHeap then "heap.o" else ""} ${runtime}/lib/libplan.a ${runtime}/lib/libaxsys.a \
      ${runtime}/lib/libenki_mesa.a -lm -lpthread -lgmp -lsodium -lblake3 \
      -lcrypto -lsecp256k1 -llmdb -lcurl -o session.so
  '';
  installPhase = ''
    install -Dm755 session.so $out/lib/session.so
    ${if native then "install -Dm644 ${runtime.src}/tools/plangrm/plangrm.rvr $out/share/p6.rvr" else ""}
  '';
})
