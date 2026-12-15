{ native ? false }:
let
  lock = builtins.fromJSON (builtins.readFile ../../../../flake.lock);
  ref = lock.nodes.enki.locked;
  enki = builtins.getFlake "github:${ref.owner}/${ref.repo}/${ref.rev}";
  python = enki.inputs.nixpkgs.legacyPackages.${builtins.currentSystem}.python3;
  runtime = enki.packages.${builtins.currentSystem}.enki;
  nativeLinux = native && runtime.stdenv.isLinux;
in runtime.overrideAttrs (_: {
  pname = "goo-plan-session";
  src = if native then ./plan.c else ./session.c;
  dontUnpack = true;
  buildPhase = ''
    ${if native then ''
      cp ${./gallery.h} gallery.h
      patch -o silo.c ${runtime.src}/pkg/plan/src/silo.c < ${./enki-silo.patch}
      $CC -O3 -DNDEBUG -fPIC -I${runtime}/include -I${runtime.src}/pkg/plan/src -c silo.c
    '' else ""}
    # The gallery repeatedly fills 2–4 MiB per semispace. Keep that prefix
    # mapped and backed across collections, even after a temporary expansion.
    # Preserve the grow policy's headroom for survivors plus the next allocation.
    ${if nativeLinux then ''
      substitute ${runtime.src}/pkg/plan/src/heap.c heap.c --replace-fail \
        'pl_space_discard(h->to, h->cells);' \
        'const size_t keep = (4u << 20) / sizeof(pl_cell);
         if (h->cells > keep) pl_space_discard(h->to + keep, h->cells - keep);' \
        --replace-fail 'if (h->free + cells > h->limit)' \
        'if (cells + h->live_cells / 2 > pl_gc_headroom(t))'
      $CC -O3 -DNDEBUG -fPIC -I${runtime}/include -I${runtime.src}/pkg/plan/src -c heap.c
    '' else ""}
    $CC -O3 -DNDEBUG -shared -fPIC -I. -I${runtime}/include -I${runtime.src}/pkg/plan/src \
      ${if native then "" else "-I${python}/include/python${python.pythonVersion}"} -include ${../wasm/enki-session.c} "$src" \
      ${if nativeLinux then "heap.o" else ""} ${if native then "silo.o" else ""} ${runtime}/lib/libplan.a ${runtime}/lib/libaxsys.a \
      ${runtime}/lib/libenki_mesa.a -lm -lpthread -lgmp -lsodium -lblake3 \
      -lcrypto -lsecp256k1 -llmdb -lcurl -o session.so
    ${if native then ''
      $CC -O3 -DNDEBUG -I${runtime}/include ${./pack.c} -L. -l:session.so -Wl,-rpath,$out/lib -o pack
    '' else ""}
  '';
  installPhase = ''
    install -Dm755 session.so $out/lib/session.so
    ${if native then "install -Dm755 pack $out/bin/pack" else ""}
    ${if native then "install -Dm644 ${runtime.src}/tools/plangrm/plangrm.rvr $out/share/p6.rvr" else ""}
  '';
})
