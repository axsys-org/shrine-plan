# Link the exact same release libraries as the native workspace.
let
  runtime = (import ../../../nix/enki.nix).native;
  enki = runtime.src;
in runtime.overrideAttrs (_: {
  pname = "shrine-gc2-probe";
  src = ./gc2-gallery.c;
  dontUnpack = true;
  buildPhase = ''
    cp ${../goo/wasm/enki-session.c} enki-session.c
    cp ${../goo/host/plan.c} plan.c
    cp ${../goo/host/gallery.h} gallery.h
    compile() {
      $CC -std=c23 -DNDEBUG -O3 -ffunction-sections -fdata-sections -Wl,--gc-sections \
        -I. -I${enki}/pkg/plan/src -I${runtime}/include "$src" "$@" \
        ${runtime}/lib/lib{enki,plan,axsys,enki_mesa}.a -Wl,--wrap=pthread_mutex_lock \
        -lpthread -lm -lgmp -llmdb -lssl -lcrypto -lwebsockets -lcurl -lsodium -lblake3 -lsecp256k1
    }
    compile -o gallery
    compile -o actors -DGC2_EDEN -D_GNU_SOURCE ${enki}/pkg/enki/app/wisp.c \
      -Wl,--wrap=er_mt_executor_drive,--wrap=pl_thread_deposit,--wrap=pl_store_gc_poll \
      -Wl,--wrap=pl_store_code_demand,--wrap=pl_store_code_demand_callee
  '';
  installPhase = "install -Dm755 -t $out/bin gallery actors";
})
