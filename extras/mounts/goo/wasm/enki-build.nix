{ display ? null }:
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
    ${if display == null then "" else ''
      cp ${builtins.path { path = display; name = "display-plan.h"; }} display-plan.h
      cp ${./paint-source.h} paint-source.h
      cp ${./paint-stream.h} paint-stream.h
      cp ${./scene.h} scene.h
      cp ${../host/gallery.h} gallery.h
      patch -o silo.c ${runtime.src}/pkg/plan/src/silo.c < ${../host/enki-silo.patch}
      # Only attach executable P6 from this build. The public pin remains
      # the identity used by reflection and by the portable evaluator.
      hash=$(cat ${builtins.path { path = (builtins.dirOf display) + "/gallery.p6.root"; name = "gallery.root"; }})
      [[ $hash =~ ^[a-f0-9]{64}$ ]] || exit 1
      printf '%s' "$hash" | sed 's/../0x&,/g' > gallery-root.h
    ''}
    $CC -mexec-model=reactor -O3 -DNDEBUG -DENKI_WASM ${if display == null then "" else "-DGOO_STREAM -mreference-types -I."} -mllvm -wasm-enable-sjlj \
      -lsetjmp -Wl,-z,stack-size=8388608 -Wl,--export-memory \
      -Wl,--export=malloc,--export=free,--export=pin_open,--export=pin_close \
      -Wl,--export=pin_inspect,--export=pin_call,--export=pin_error,--export=pin_output,--export=pin_output_size \
      -include ${./store-capacity.h} '-DPL_STORE_REGION_BYTES=goobase_store_capacity()' -I${runtime}/include -I${runtime.src}/pkg/plan/src "$src" ${./foil-json.c} \
      ${runtime.src}/pkg/plan/src/store.c ${if display == null then "" else "silo.c"} ${runtime}/lib/libplan.a ${runtime}/lib/libaxsys.a -o wisp.wasm
  '';
  installPhase = "install -Dm644 wisp.wasm $out/wisp.wasm";
})
