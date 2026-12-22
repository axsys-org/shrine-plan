let
  runtime = import ./engine.nix;
  shared = if runtime.stdenv.isDarwin then "-dynamiclib -Wl,-install_name,@rpath/plan.so"
    else "-shared -Wl,-soname,plan.so";
  session = resident: runtime.overrideAttrs (_: {
    pname = if resident then "goo-plan-session" else "goo-evaluator";
    src = ./plan.c;
    dontUnpack = true;
    buildPhase = ''
      cp ${./gallery.h} gallery.h
      ${if resident then ''
        cp ${./goo-actor.h} goo-actor.h
        cp ${../../actors/runtime.h} shrine-runtime.h
      '' else ""}
      $CC -O3 -DNDEBUG ${shared} -fPIC -I. -I${runtime}/include -I${runtime.src}/pkg/plan/src \
        -include ${../wasm/enki-session.c} "$src" \
        ${if resident then "-DGOO_RESIDENT ${runtime}/lib/libenki.a -lwebsockets -lssl" else ""} \
        ${runtime}/lib/libplan.a ${runtime}/lib/libaxsys.a \
        ${runtime}/lib/libenki_mesa.a -lm -lpthread -lgmp -lsodium -lblake3 \
        -lcrypto -lsecp256k1 -llmdb -lcurl ${if runtime.stdenv.isDarwin then "-liconv" else ""} -o session.so
      $CC -O3 -DNDEBUG -I${runtime}/include ${./pack.c} ./session.so -Wl,-rpath,$out/lib -o pack
    '';
    installPhase = ''
      install -Dm755 session.so $out/lib/session.so
      ln -s session.so $out/lib/plan.so
      install -Dm755 pack $out/bin/pack
      install -Dm644 ${runtime.src}/tools/plangrm/plangrm.rvr $out/share/p6.rvr
    '';
  });
in (session true) // { evaluator = session false; }
