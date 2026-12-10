#!/usr/bin/env python3
"""
Builds a standalone, portable iOS Silo PIN pack (`ios/build/clim-ios.bundle`)
that boots directly into the real activated `shuin-chat` mount (including its
`explorer` + `codecs` dependencies, all 22 Foil modules, all 7 Grove views,
the Berakhot 2a Talmud corpus, scenes registry, and Festival chat channels)
inside our native Foil 1.0 CLIM iOS desktop.
"""
from contextlib import ExitStack
from pathlib import Path
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

REPO = Path(__file__).resolve().parent.parent
ENKI = Path("/Users/test/dev/enki-three")
WISP_BUILD = ENKI / "build" / "nogfx-release-sljit"
HOST_WISP = REPO / "ios" / "build" / "host" / "wisp"
DEFAULT_WISP = HOST_WISP if HOST_WISP.exists() else (WISP_BUILD / "bin" / "wisp")
WISP_BIN = Path(os.environ.get("WISP", str(DEFAULT_WISP)))
EXPORT_SRC = REPO / "ios" / "tools" / "export_pack.c"
EXPORT_BIN = REPO / "ios" / "build" / "export_pack"
OUT_BUNDLE = REPO / "ios" / "build" / "clim-ios.bundle"

sys.path.insert(0, str(REPO / "x"))
import test_runner as tr  # noqa: E402
from eden_mounts import catalog, select, prepare as prepare_mounts, runtime_specs, ScanBridge, runtime_literal  # noqa: E402

WARMUP = "64"
NODE_NUM = 17  # 0x11


def build_export_tool():
    EXPORT_BIN.parent.mkdir(parents=True, exist_ok=True)
    if EXPORT_BIN.exists() and EXPORT_BIN.stat().st_mtime >= EXPORT_SRC.stat().st_mtime:
        return
    print("==> Building macOS host tool export_pack...")
    otool = subprocess.check_output(["otool", "-L", str(WISP_BIN)], text=True)
    lib_dirs = set()
    for line in otool.splitlines()[1:]:
        p = line.strip().split(" ", 1)[0]
        if p.startswith("/nix/store/"):
            lib_dirs.add(str(Path(p).parent))
    nix_flags = [f"-L{d}" for d in sorted(lib_dirs)] + [f"-Wl,-rpath,{d}" for d in sorted(lib_dirs)]
    extra_libs = []
    mesa_lib = ENKI / "build" / "mesa" / "release" / "libenki_mesa.a"
    if mesa_lib.exists():
        extra_libs.append(str(mesa_lib))
    for bdir in [ENKI / "build" / "debug", WISP_BUILD]:
        if (bdir / "lib" / "libplan.a").exists():
            plan_lib = str(bdir / "lib" / "libplan.a")
            axsys_lib = str(bdir / "lib" / "libaxsys.a")
            break
    cmd = [
        "clang", "-std=c23", "-O2",
        f"-I{ENKI}/pkg/axsys/include",
        f"-I{ENKI}/pkg/plan/include",
        f"-I{ENKI}/pkg/plan/src",
        f"-I{REPO}/ios/deps/sim/include",
        str(EXPORT_SRC),
        plan_lib,
        axsys_lib,
        *extra_libs,
        *nix_flags,
        "-L/opt/homebrew/lib",
        "-lgmp", "-llmdb", "-lcrypto", "-lsodium", "-lblake3", "-lsecp256k1",
        "-liconv", "-lc++", "-lpthread",
        "-o", str(EXPORT_BIN),
    ]
    subprocess.run(cmd, check=True)


def main():
    if not WISP_BIN.exists():
        raise SystemExit(f"wisp binary not found at {WISP_BIN}")

    build_export_tool()

    extras_dir = REPO / "extras"
    selected = select(extras_dir, ["shuin-chat"])
    print(f"==> Selected mounts: {[m.name for m in selected]}")

    print("==> Staging Eden compiler, shuin-chat library & Grove cache...")
    base = tr.stage(str(WISP_BIN), False, 600)
    template = tr.stage_modules(
        str(WISP_BIN), base, ["std", "plangrm", "eden", "foil-bootstrap"], 600
    )
    template = tr.stage_library(
        str(WISP_BIN),
        template,
        [
            (
                m.name,
                {mod: m.root / leaf for mod, leaf in m.manifest.get("modules", {}).items()},
            )
            for m in selected
        ],
        600,
        WARMUP,
    )
    template = tr.stage_grove(
        str(WISP_BIN),
        template,
        [
            (
                m.name,
                [
                    (
                        u["root"],
                        u.get("prelude", "stdlib/runtime"),
                        [m.root / leaf for leaf in u["files"]],
                    )
                    for u in m.manifest.get("grove", [])
                ],
            )
            for m in selected
        ],
        600,
        node=NODE_NUM,
        warmup=WARMUP,
    )

    with tempfile.TemporaryDirectory(prefix="shrine-ios-shuin-") as td:
        work = Path(td)
        shutil.copytree(REPO / "src", work / "src")
        snap = work / "snap"
        tr.copy_template(template, snap)

        # Prepare mount assets (run host prepare for dependencies like web/explorer,
        # skipping shuin-chat's wallet_host.py sidecar since iOS runs offline).
        with ExitStack() as cleanup:
            non_shuin = [m for m in selected if m.name != "shuin-chat"]
            prepared_deps = prepare_mounts(
                non_shuin, work, False, cleanup,
                {"node": f"0x{NODE_NUM:x}", "timeout": 300, "workspace": str(REPO)},
                require_sources=True,
            )
            by_name = {m.name: item for item in prepared_deps for m in [item[0]]}
            prepared = [
                by_name[m.name] if m.name in by_name else (m, m.root, [], None)
                for m in selected
            ]
            specs = runtime_specs(prepared, work / "src")

            with ScanBridge(prepared, work / "src") as scanner:
                script = "\n".join([
                    "(#bind opt (#module plangrm))",
                    "(Install opt:compileP6)",
                    "(#bind std (#module std))",
                    "(#import std)",
                    "(#bind reef (#module reef))",
                    "(#import reef)",
                    "(#bind newtype (#module newtype))",
                    "(#import newtype)",
                    "(#bind eden (#module eden))",
                    "(#bind bootstrap (#module foil-bootstrap))",
                    "(#bind context (#module foil-context))",
                    "(#bind subject (#module foil-subject))",
                    "(#bind source (#module foil-source))",
                    "(#bind foil (#module foil-new-env))",
                    "(#bind publication (#module foil-publication))",
                    "(define PreparedWorld eden:PreparedWorld)",
                    f'(define (ios-resolve name) (Weld [["x" {NODE_NUM}] ["ts" "lib"]] (source:module-segments name)))',
                    f'(define ios-slot [("x" {NODE_NUM}) ("ts" "compiler") ("ts" "artifact")])',
                    f'(define built-world (eden:prepare ("x" {NODE_NUM}) staged_library ios-resolve ios-slot 8130 {runtime_literal(specs)} {scanner.port} {runtime_literal(scanner.token)} "" 0))',
                    "(define shuin-ns (PreparedWorld.state built-world))",
                    '(print "SHUIN-WORLD-PREPARED")',
                    "(define sys-images (bootstrap:system-images staged_library))",
                    "(define policy-code (bootstrap:publisher-code staged_library))",
                    "(define prev-ctx (publication:compilation-context (Unpin (_0 policy-code))))",
                    "(define (clim-module-root name)",
                    "  (define img (find (lambda (pair) (Equal name (_0 pair))) sys-images))",
                    "  (If img (_0 (subject:sut-context (foil:perc-subject (Unpin (_1 (_0 img)))))) (ios-resolve name)))",
                    '(define clim-plan (source:prepare-publication (context:publication-key prev-ctx) (context:compiler-key prev-ctx) clim-module-root sys-images (lambda (path) 0) ["clim/ios_entry"]))',
                    "(define built-clim (publication:compile clim-plan (_1 policy-code)))",
                    '(define clim-img (_1 (_0 (find (lambda (pair) (Equal "clim/ios_entry" (_0 pair))) (_2 built-clim)))))',
                    '(define run-fn (foil:get-perc ["clim_ios" "run_shuin_chat"] (Unpin clim-img)))',
                    "(define ios-entry (lambda (args) (run-fn shuin-ns args)))",
                    '(#run (begin (Save (Pin ios-entry)) (print "IOS-BUNDLE-SAVED")))',
                    "",
                ])
                print("==> Activating shuin-chat mount & compiling clim/ios_entry...")
                env = dict(os.environ, PL_CODE_WARMUP=os.environ.get("PL_CODE_WARMUP", WARMUP))
                code, complete, secs = tr.run_process(
                    [str(WISP_BIN), "--file-root", str(work / "src"), "snap", "root", "_"],
                    work,
                    script,
                    420,
                    env,
                )
                log = (work / "out.log").read_text(errors="replace")
                if code != 0 or not complete or "IOS-BUNDLE-SAVED" not in log or '("ERROR"' in log:
                    for m in re.finditer(r'\("(?:ERROR|Error|error)"', log):
                        s = max(0, m.start() - 100)
                        print("--- ERROR CONTEXT ---", file=sys.stderr)
                        print(log[s : m.start() + 1200], file=sys.stderr)
                        break
                    print("--- LOG TAIL ---", file=sys.stderr)
                    print(log[-2000:], file=sys.stderr)
                    raise SystemExit(f"shuin-chat iOS build failed (code={code}, complete={complete})")
                print(f"    Activated shuin-chat & compiled CLIM in {secs:.1f}s")

        print("==> Exporting portable Silo PIN pack...")
        subprocess.run([str(EXPORT_BIN), str(snap), str(OUT_BUNDLE)], check=True)
        print(f"==> Wrote shuin-chat iOS bundle: {OUT_BUNDLE} ({OUT_BUNDLE.stat().st_size / 1024:.1f} KiB)")


if __name__ == "__main__":
    main()
