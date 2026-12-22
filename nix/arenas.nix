{ srcRoot, pkgs, enkiPkg }:
let
  lib = pkgs.lib;
  fs = lib.fileset;

  rvrDir = srcRoot + "/src/reaver";
  foilDir = srcRoot + "/src/foil";

  # Pure Nix transitive closure helpers matching x/test_runner.py and x/foil_layers.py.
  reaverDeps = mod:
    let
      p = rvrDir + "/${mod}.rvr";
      text = if builtins.pathExists p then builtins.readFile p else "";
      parts = builtins.split "\\(#module ([A-Za-z0-9_-]+)\\)" text;
    in builtins.concatMap (x: if builtins.isList x then x else [ ]) parts;

  stripBracketed = s:
    builtins.concatStringsSep "" (builtins.filter builtins.isString (builtins.split "[[][^]]*[]]" s));
  splitLines = s: builtins.filter builtins.isString (builtins.split "\n" s);
  splitWs = s: builtins.filter (x: builtins.isString x && x != "") (builtins.split "[[:space:]]+" s);

  foilLineImports = line:
    let
      mDash = builtins.match "[[:space:]]*-[[:space:]]+(.*)" line;
      mStar = builtins.match "[[:space:]]*-\\*[[:space:]]+'/([^][:space:]']+).*" line;
    in if mDash != null then
      let
        body0 = builtins.head mDash;
        body1 = builtins.head (builtins.split "'" body0);
        body2 = stripBracketed body1;
      in splitWs body2
    else if mStar != null then
      [ (builtins.head mStar) ]
    else [ ];

  foilDeps = mod:
    let
      p = foilDir + "/${mod}.foil";
      text = if builtins.pathExists p then builtins.readFile p else "";
    in builtins.concatMap foilLineImports (splitLines text);

  closure = depsFn: roots:
    let
      step = acc: pending:
        if pending == [ ] then acc
        else
          let
            h = builtins.head pending;
            t = builtins.tail pending;
          in if builtins.hasAttr h acc then step acc t
             else step (acc // { ${h} = true; }) ((depsFn h) ++ t);
    in builtins.attrNames (step { } roots);

  reaverClosure = closure reaverDeps;
  foilClosure = closure foilDeps;

  bootMods = reaverClosure [ "std" "quip" "rex" ];
  compilerMods = reaverClosure [ "foil-new-env" "std" "quip" ];
  edenMods = reaverClosure [ "std" "plangrm" "eden" "foil-bootstrap" "eden-launch" ];
  # Stage every member of the runtime publication, including optional modules.
  coreRoots = builtins.sort builtins.lessThan (builtins.concatMap (line:
    let fields = lib.splitString "\t" line;
    in lib.optional (builtins.length fields == 3 && builtins.elemAt fields 2 == "stdlib/runtime")
         (builtins.head fields)
  ) (splitLines (builtins.readFile (foilDir + "/modules.tsv"))));
  coreLibraryMods = foilClosure ([ "sys/slots" "sys/types" "sys/shrine" ] ++ coreRoots);

  existingPaths = paths: builtins.filter builtins.pathExists paths;
  unionPaths = paths: fs.unions (existingPaths paths);

  reaverFileset = mods: unionPaths (map (m: rvrDir + "/${m}.rvr") mods);
  foilFileset = mods: unionPaths (map (m: foilDir + "/${m}.foil") mods);

  wispBin = "${enkiPkg}/bin/wisp";

  # Shared shell helper: retries up to 5 times if Linux ASLR collides with
  # Wisp's fixed native arena address window, matching x/test_runner.py.
  retryHelper = ''
    export HOME="$TMPDIR/home"
    mkdir -p "$HOME"
    error_re='^\("ERROR"|Assertion .* failed|arena exhausted|deadlock'
    window_re='native address window 0x[0-9a-fA-F]+ is unavailable'

    check_no_errors() {
      if grep -Eq "$error_re" "$1"; then
        echo "Wisp reported an error:" >&2
        cat "$1" >&2
        return 1
      fi
    }
  '';

  bootSrc = fs.toSource {
    root = srcRoot;
    fileset = fs.unions [
      (fs.fileFilter (f: f.hasExt "plan") (srcRoot + "/src/plan"))
      (srcRoot + "/x/stage-lib")
      (reaverFileset bootMods)
    ];
  };

  compilerSrc = fs.toSource {
    root = srcRoot;
    fileset = reaverFileset compilerMods;
  };

  edenModulesSrc = fs.toSource {
    root = srcRoot;
    fileset = reaverFileset edenMods;
  };

  coreLibrarySrc = fs.toSource {
    root = srcRoot;
    fileset = fs.unions [
      (reaverFileset edenMods)
      (srcRoot + "/src/foil/modules.tsv")
      (foilFileset coreLibraryMods)
    ];
  };

  boot-arena = pkgs.runCommand "shrine-boot-arena" { } ''
    set -euo pipefail
    ${retryHelper}
    mkdir -p work
    cd work
    ok=0
    for attempt in 1 2 3 4 5; do
      rm -rf snap out.log
      set +e
      ( . "${bootSrc}/x/stage-lib"; stage_repl "${wispBin}" "${bootSrc}" ) > out.log 2>&1
      rc=$?
      set -e
      if [ "$rc" -eq 0 ]; then
        ok=1
        break
      fi
      if grep -Eq "$window_re" out.log && [ "$attempt" -lt 5 ]; then
        continue
      fi
      cat out.log >&2
      exit "$rc"
    done
    [ "$ok" -eq 1 ]
    check_no_errors out.log
    test -f snap/arena.dat
    mkdir -p "$out"
    cp snap/arena.dat "$out/arena.dat"
    printf '%s\n' "${wispBin}" > "$out/wisp-path"
  '';

  mkReaverStage = { name, base, src, script }: pkgs.runCommand name { } ''
    set -euo pipefail
    ${retryHelper}
    mkdir -p work
    cd work
    cat > input <<'EOF'
${script}
EOF
    ok=0
    for attempt in 1 2 3 4 5; do
      rm -rf snap out.log
      mkdir -p snap
      cp "${base}/arena.dat" snap/arena.dat
      chmod 0644 snap/arena.dat
      set +e
      "${wispBin}" --file-root "${src}/src" snap root _ < input > out.log 2>&1
      rc=$?
      set -e
      if [ "$rc" -eq 0 ]; then
        ok=1
        break
      fi
      if grep -Eq "$window_re" out.log && [ "$attempt" -lt 5 ]; then
        continue
      fi
      cat out.log >&2
      exit "$rc"
    done
    [ "$ok" -eq 1 ]
    check_no_errors out.log
    grep -Fxq '"TEST-RUN-DONE"' out.log || { cat out.log >&2; exit 1; }
    test -f snap/arena.dat
    mkdir -p "$out"
    cp snap/arena.dat "$out/arena.dat"
    printf '%s\n' "${wispBin}" > "$out/wisp-path"
  '';

  compiler-arena = mkReaverStage {
    name = "shrine-compiler-arena";
    base = boot-arena;
    src = compilerSrc;
    script = ''
      (#bind stage (#module foil-new-env))
      (print "TEST-RUN-DONE")
    '';
  };

  eden-modules-arena = mkReaverStage {
    name = "shrine-eden-modules-arena";
    base = compiler-arena;
    src = edenModulesSrc;
    script = ''
      (#bind staged_0 (#module std))
      (#bind staged_1 (#module plangrm))
      (#bind staged_2 (#module eden))
      (#bind staged_3 (#module foil-bootstrap))
      (#bind staged_4 (#module eden-launch))
      (print "TEST-RUN-DONE")
    '';
  };

  mkLibraryArena = { warmup ? "1000" }: pkgs.runCommand "shrine-core-library-arena" { } ''
    set -euo pipefail
    ${retryHelper}
    export PL_CODE_WARMUP="${warmup}"
    mkdir -p work
    cd work
    cat > input <<'EOF'
      (#bind library_tier (#module plangrm))
      (Install library_tier:compileP6)
      (#bind library_eden (#module eden))
      (#bind library_bootstrap (#module foil-bootstrap))
      (define staged_library (library_bootstrap:build-library (Pin library_eden:start) [${lib.concatMapStringsSep " " builtins.toJSON coreRoots}]))
      (print ["LIBRARY-STAGED" (library_bootstrap:library-names staged_library)])
      (print "TEST-RUN-DONE")
EOF
    ok=0
    for attempt in 1 2 3 4 5; do
      rm -rf snap out.log
      mkdir -p snap
      cp "${eden-modules-arena}/arena.dat" snap/arena.dat
      chmod 0644 snap/arena.dat
      set +e
      "${wispBin}" --file-root "${coreLibrarySrc}/src" snap root _ < input > out.log 2>&1
      rc=$?
      set -e
      if [ "$rc" -eq 0 ]; then
        ok=1
        break
      fi
      if grep -Eq "$window_re" out.log && [ "$attempt" -lt 5 ]; then
        continue
      fi
      cat out.log >&2
      exit "$rc"
    done
    [ "$ok" -eq 1 ]
    check_no_errors out.log
    grep -Fxq '"TEST-RUN-DONE"' out.log || { cat out.log >&2; exit 1; }
    grep -Eq '^\((0 )?"LIBRARY-STAGED"' out.log || { cat out.log >&2; exit 1; }
    test -f snap/arena.dat
    mkdir -p "$out"
    cp snap/arena.dat "$out/arena.dat"
    printf '%s\n' "${wispBin}" > "$out/wisp-path"
    printf '%s\n' "${warmup}" > "$out/warmup"
  '';

  core-library-arena = mkLibraryArena { };

in {
  inherit
    boot-arena
    compiler-arena
    eden-modules-arena
    core-library-arena
    mkLibraryArena
    ;

  closures = {
    boot = bootMods;
    compiler = compilerMods;
    eden-modules = edenMods;
    core-library = coreLibraryMods;
  };
}
