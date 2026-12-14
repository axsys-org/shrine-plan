let
  lock = builtins.fromJSON (builtins.readFile ../../../../flake.lock);
  ref = lock.nodes.enki.locked;
  enki = builtins.getFlake "github:${ref.owner}/${ref.repo}/${ref.rev}";
  runtime = enki.packages.${builtins.currentSystem}.enki-wasm;
in runtime.overrideAttrs (_: {
  pname = "goobase-plan-session";
  src = ./enki-session.c;
  dontUnpack = true;
  # Bundle verification opens both a scratch store and its destination store.
  # Select the store region at bundle open. Small pins keep the small allocation.
  buildPhase = ''
    $CC -mexec-model=reactor -O3 -DNDEBUG -DENKI_WASM -mllvm -wasm-enable-sjlj \
      -lsetjmp -Wl,-z,stack-size=8388608 -Wl,--export-memory \
      -Wl,--export=malloc,--export=free,--export=pin_open,--export=pin_close \
      -Wl,--export=pin_inspect,--export=pin_call,--export=pin_error,--export=pin_output,--export=pin_output_size \
      -include ${./store-capacity.h} -DPL_STORE_REGION_BYTES=goobase_store_capacity -I${runtime}/include -I${runtime.src}/pkg/plan/src "$src" ${./foil-json.c} \
      ${runtime.src}/pkg/plan/src/store.c ${runtime}/lib/libplan.a ${runtime}/lib/libaxsys.a -o wisp.wasm
  '';
  installPhase = "install -Dm644 wisp.wasm $out/wisp.wasm";
})
