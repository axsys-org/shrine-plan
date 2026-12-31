#!/usr/bin/env python3
"""
Builds a minimal standalone iOS Silo PIN pack (`ios/build/grove-chat-ios.bundle`)
for the 3-way Grove Chat client app (`ShrineGroveChat`).

Selects ONLY `grove-chat-client` (which depends ONLY on `codecs`, `mesa`, and
`grove-chat-contract` — ZERO `grove-chat-server`, ZERO `room.grove`, ZERO
`shuin-chat`, ZERO `explorer`, ZERO Metal/desktop renderer).
"""
from contextlib import ExitStack
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile

REPO = Path(__file__).resolve().parent.parent
ENKI = Path(os.environ.get("ENKI_DIR", str(REPO.parent / "enki-three"))).resolve()
WISP_BUILD = ENKI / "build" / "release-sljit"
HOST_WISP = REPO / "ios" / "build" / "host" / "wisp"
DEFAULT_WISP = HOST_WISP if HOST_WISP.exists() else (WISP_BUILD / "bin" / "wisp")
WISP_BIN = Path(os.environ.get("WISP", str(DEFAULT_WISP)))
EXPORT_SRC = REPO / "ios" / "tools" / "export_pack.c"
EXPORT_BIN = REPO / "ios" / "build" / "export_pack"
OUT_BUNDLE = REPO / "ios" / "build" / "grove-chat-ios.bundle"

sys.path.insert(0, str(REPO / "x"))
import test_runner as tr  # noqa: E402
from eden_mounts import select, prepare as prepare_mounts, runtime_specs, ScanBridge, runtime_literal  # noqa: E402

WARMUP = "64"
# Canonical Mesa Ed25519 identity for dev_seed(102) in domain "urbtc".
CLIENT_NODE_NUM = 316437308552144890901832403533103324233


def build_export_tool():
    EXPORT_BIN.parent.mkdir(parents=True, exist_ok=True)
    if (
        EXPORT_BIN.exists()
        and EXPORT_BIN.stat().st_mtime >= EXPORT_SRC.stat().st_mtime
        and EXPORT_BIN.stat().st_mtime >= WISP_BIN.stat().st_mtime
    ):
        return
    print("==> Rebuilding macOS host tools via ios/build-ios-host-tools.sh...")
    subprocess.run(
        ["bash", str(REPO / "ios" / "build-ios-host-tools.sh")],
        env=dict(os.environ, ENKI_DIR=str(ENKI)),
        check=True,
    )


def main():
    if not WISP_BIN.exists():
        raise SystemExit(f"wisp binary not found at {WISP_BIN}")

    build_export_tool()

    extras_dir = REPO / "extras"
    selected = select(extras_dir, ["grove-chat-client"])
    names = [m.name for m in selected]
    print(f"==> Selected minimal client mounts: {names}")
    assert "grove-chat-server" not in names, "client bundle must NEVER include server mount!"
    assert "shuin-chat" not in names, "minimal bundle must NOT include shuin-chat!"

    print("==> Staging Eden compiler, grove-chat-client library & Grove cache...")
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
        node=CLIENT_NODE_NUM,
        warmup=WARMUP,
    )

    with tempfile.TemporaryDirectory(prefix="shrine-ios-grove-chat-") as td:
        work = Path(td)
        shutil.copytree(REPO / "src", work / "src")
        snap = work / "snap"
        tr.copy_template(template, snap)

        with ExitStack() as cleanup:
            prepared = prepare_mounts(
                selected, work, False, cleanup,
                {"node": f"0x{CLIENT_NODE_NUM:x}", "timeout": 300, "workspace": str(REPO)},
                require_sources=True,
            )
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
                    "(#bind quip (#module quip))",
                    "(define PreparedWorld eden:PreparedWorld)",
                    f'(define (ios-resolve name) (Weld [["x" {CLIENT_NODE_NUM}] ["ts" "lib"]] (source:module-segments name)))',
                    f'(define ios-slot [(quip:IOTA-X {CLIENT_NODE_NUM}) (quip:IOTA-TS "compiler") (quip:IOTA-TS "artifact")])',
                    f'(define built-world (eden:prepare (quip:IOTA-X {CLIENT_NODE_NUM}) staged_library ios-resolve ios-slot 8130 {runtime_literal(specs)} {scanner.port} {runtime_literal(scanner.token)} "" 0))',
                    "(define client-ns (PreparedWorld.state built-world))",
                    '(print "GROVE-CHAT-CLIENT-WORLD-PREPARED")',
                    "(define sys-images (bootstrap:system-images staged_library))",
                    "(define policy-code (bootstrap:publisher-code staged_library))",
                    "(define prev-ctx (publication:compilation-context (Unpin (_0 policy-code))))",
                    "(define (widgets-module-root name)",
                    "  (define img (find (lambda (pair) (Equal name (_0 pair))) sys-images))",
                    "  (If img (_0 (subject:sut-context (foil:perc-subject (Unpin (_1 (_0 img)))))) (ios-resolve name)))",
                    '(define entry-plan (source:prepare-publication (context:publication-key prev-ctx) (context:compiler-key prev-ctx) widgets-module-root sys-images (lambda (path) 0) ["clim/widgets/grove_chat_entry"]))',
                    "(define built-entry (publication:compile entry-plan (_1 policy-code)))",
                    '(define entry-img (_1 (_0 (find (lambda (pair) (Equal "clim/widgets/grove_chat_entry" (_0 pair))) (_2 built-entry)))))',
                    '(define gov-pub-fn (foil:get-perc ["grove_chat_widgets" "precompute_gov"] (Unpin entry-img)))',
                    "(define client-gov (Force (gov-pub-fn client-ns)))",
                    '(define widgets-fn (foil:get-perc ["grove_chat_widgets" "boot_with_gov"] (Unpin entry-img)))',
                    "(define ios-entry (lambda (args) (widgets-fn client-ns client-gov)))",
                    '(#run (begin (Save (Pin ios-entry)) (print "GROVE-CHAT-BUNDLE-SAVED")))',
                    "",
                ])

                print("==> Activating grove-chat-client mount & compiling clim/widgets/grove_chat_entry...")
                code, complete, sec = tr.run_process(
                    [str(WISP_BIN), "--file-root", str(work / "src"), "snap", "root", "_"],
                    work,
                    script,
                    600,
                    dict(os.environ, PL_CODE_WARMUP=WARMUP),
                )
                log = (work / "out.log").read_text(errors="replace")
                if code != 0 or not complete or "GROVE-CHAT-BUNDLE-SAVED" not in log or '("ERROR"' in log:
                    import re
                    for m in re.finditer(r'\("(?:ERROR|Error|error)"', log):
                        print("--- ERROR CONTEXT ---")
                        print(log[max(0, m.start() - 120): m.start() + 1000])
                        break
                    print("--- LOG TAIL ---")
                    print(log[-2000:])
                    raise SystemExit(f"grove-chat bundle build failed (rc={code}, complete={complete})")
                print(f"    Built grove-chat-client world & UIKit entry in {sec:.1f}s")

        print("==> Exporting portable minimal Silo PIN pack...")
        OUT_BUNDLE.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(
            [str(EXPORT_BIN), str(snap), str(OUT_BUNDLE)],
            check=True,
        )
        size_kb = OUT_BUNDLE.stat().st_size / 1024.0
        print(f"==> Wrote minimal Grove Chat iOS bundle: {OUT_BUNDLE} ({size_kb:.1f} KiB)")


if __name__ == "__main__":
    main()
