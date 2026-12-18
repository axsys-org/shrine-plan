let
  runtime = import ./engine.nix;
in runtime.overrideAttrs (_: {
  pname = "goo-plan-session";
  src = ./plan.c;
  dontUnpack = true;
  buildPhase = ''
    cp ${./gallery.h} gallery.h
    cp ${./goo-actor.h} goo-actor.h
    cp ${../../actors/runtime.h} shrine-runtime.h
    patch -o silo.c ${runtime.src}/pkg/plan/src/silo.c < ${./enki-silo.patch}
    $CC -O3 -DNDEBUG -fPIC -I${runtime}/include -I${runtime.src}/pkg/plan/src -c silo.c
    # Use Enki's bounded page reuse for interactive sessions.
    ${if runtime.stdenv.isLinux then ''
      $CC -O3 -DNDEBUG -DPL_HEAP_REUSE_BYTES=4194304 -fPIC -I${runtime}/include \
        -I${runtime.src}/pkg/plan/src -c ${runtime.src}/pkg/plan/src/heap.c
    '' else ""}
    $CC -O3 -DNDEBUG -shared -fPIC -I. -I${runtime}/include -I${runtime.src}/pkg/plan/src \
      -include ${../wasm/enki-session.c} "$src" \
      *.o ${runtime}/lib/libenki.a ${runtime}/lib/libplan.a ${runtime}/lib/libaxsys.a \
      ${runtime}/lib/libenki_mesa.a -lm -lpthread -lgmp -lsodium -lblake3 \
      -lcrypto -lsecp256k1 -llmdb -lcurl -o session.so
    $CC -O3 -DNDEBUG -I${runtime}/include ${./pack.c} -L. -l:session.so -Wl,-rpath,$out/lib -o pack
  '';
  installPhase = ''
    install -Dm755 session.so $out/lib/session.so
    install -Dm755 pack $out/bin/pack
    install -Dm644 ${runtime.src}/tools/plangrm/plangrm.rvr $out/share/p6.rvr
  '';
})
