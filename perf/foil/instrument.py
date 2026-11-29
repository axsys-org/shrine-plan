"""Non-invasive Foil compiler instrumentation and cached snapshot staging.

Copies `src/` into a hash-keyed staging directory under `.check/perf-foil/`,
injects microsecond phase timers and white-box compiler counters into the copy
(never editing repository sources), and builds a reusable Wisp snapshot with
`foil-new-env`, `foil-source`, and `foil-test-context` preloaded and warmed up.
"""
from __future__ import annotations

import fcntl
import hashlib
import os
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(ROOT / "x"))
import test_runner as tr  # noqa: E402

INSTRUMENT_VERSION = "perf-foil-v1"

PERF_PROBE_RVR = r""";;;; Foil compiler performance probe (injected only into staged perf copies).
(#bind std (#module std))
(#import std)

;; Strict microsecond timer: forces start before running thunk, deep-forces
;; result before reading end, and emits ("PERF" phase microseconds).
(define (timed phase f)
  (define t0 (Now 0))
  (define r (Seq t0 (f 0)))
  (define d (DeepSeq r 0))
  (define t1 (Seq d (Now 0)))
  (Seq (print ("PERF" phase (Div (Sub t1 t0) 1000))) r))

;; Shallow-force timer for values containing caches or pinned DAGs that must
;; not be deeply traversed (e.g. construct-subject's [cache pins layers]).
(define (timed-shallow phase force-fn f)
  (define t0 (Now 0))
  (define r (Seq t0 (f 0)))
  (define d (Seq (force-fn r) 0))
  (define t1 (Seq d (Now 0)))
  (Seq (print ("PERF" phase (Div (Sub t1 t0) 1000))) r))

;; Lazy-argument value timer matching ez / lspan call sites: callers DeepSeq
;; prior dependencies before calling this so timing is strictly exclusive.
(define (timed-val phase v)
  (define t0 (Now 0))
  (define d (Seq t0 (DeepSeq v 0)))
  (define t1 (Seq d (Now 0)))
  (Seq (print ("PERF" phase (Div (Sub t1 t0) 1000))) v))

(define (mark tag mod)
  (Seq (print ("PERF-MOD" tag mod)) 0))

(define (count name val)
  (Seq (print ("PERF-CNT" name val)) 0))

(#export timed timed-shallow timed-val mark count)
"""


def find_wisp(explicit: str | None = None) -> str:
    """Locate a working Wisp executable from explicit arg, env, PATH, or nix flake."""
    candidates: list[str] = []
    if explicit:
        candidates.append(explicit)
    env_wisp = os.environ.get("WISP")
    if env_wisp:
        candidates.append(env_wisp)
    which_wisp = shutil.which("wisp")
    if which_wisp:
        candidates.append(which_wisp)

    for cand in candidates:
        p = Path(cand).resolve()
        if p.is_file() and os.access(p, os.X_OK):
            return str(p)

    # Fallback: resolve from the flake's eden devShell (which carries the locked wisp).
    if shutil.which("nix"):
        try:
            out = subprocess.check_output(
                ["nix", "develop", ".#eden", "-c", "which", "wisp"],
                cwd=ROOT,
                text=True,
                stderr=subprocess.DEVNULL,
                timeout=60,
            ).strip()
            if out and Path(out).is_file() and os.access(out, os.X_OK):
                return str(Path(out).resolve())
        except (subprocess.SubprocessError, OSError):
            pass

    local_wisp = ROOT / "wisp"
    if local_wisp.is_file() and os.access(local_wisp, os.X_OK):
        return str(local_wisp.resolve())

    raise RuntimeError(
        "Could not locate a working `wisp` binary. Run inside `nix develop .#eden` "
        "or pass `--wisp /path/to/wisp` / set WISP."
    )


def _replace_exact(text: str, old: str, new: str, label: str) -> str:
    count = text.count(old)
    if count != 1:
        raise RuntimeError(
            f"Instrumentation anchor mismatch for {label}: expected 1 match, found {count}"
        )
    return text.replace(old, new, 1)


def _wrap_balanced_call(text: str, prefix: str, dependency: str) -> str:
    start = text.index(prefix)
    depth = 0
    end = -1
    for i in range(start, len(text)):
        c = text[i]
        if c == "(":
            depth += 1
        elif c == ")":
            depth -= 1
            if depth == 0:
                end = i
                break
    if end < 0:
        raise RuntimeError(f"Unbalanced expression starting at {prefix!r}")
    expr = text[start : end + 1]
    return text[:start] + f"(DeepSeq {dependency} {expr})" + text[end + 1 :]


def instrument_sources(src_dir: Path) -> None:
    """Apply non-invasive compiler timing & counter instrumentation to copied `src_dir`."""
    reaver = src_dir / "reaver"
    (reaver / "perf-probe.rvr").write_text(PERF_PROBE_RVR)

    # 1. foil-new-types.rvr: add world-stats helper for white-box TypeWorld counters.
    p = reaver / "foil-new-types.rvr"
    s = p.read_text()
    s += (
        "\n\n;; Perf instrumentation white-box counters.\n"
        "(define (perf-world-stats world)\n"
        "  [(Sz (rowify (cairn:tapax (TypeWorld.namespace world))))\n"
        "   (Sz (rowify (cairn:tapax (TypeWorld.overlays world))))\n"
        "   (Sz (rowify (cairn:tapax (TypeWorld.unfold-cache world))))\n"
        "   (Sz (rowify (cairn:tapax (TypeWorld.subtype-cache world))))\n"
        "   (TypeWorld.namespace-revision world)])\n"
    )
    p.write_text(s)

    # 2. foil-new-elab.rvr: time all 9 elaboration sub-passes exclusively + emit TypeWorld counters.
    p = reaver / "foil-new-elab.rvr"
    s = p.read_text()
    s = _replace_exact(
        s,
        "(#bind std (#module std))",
        "(#bind perf-probe (#module perf-probe))\n(#bind std (#module std))",
        "foil-new-elab bind perf-probe",
    )
    old_ez = (
        "(define (ez lbl v)\n"
        "  (define h (ZoneStart lbl))\n"
        "  (Seq h (Seq (DeepSeq v 0) (Seq (ZoneEnd h) v))))"
    )
    new_ez = (
        "(define (ez lbl v)\n"
        "  (perf-probe:timed-val (strWeld \"elab.\" lbl) v))"
    )
    s = _replace_exact(s, old_ez, new_ez, "foil-new-elab ez helper")

    # Force each pass's input before starting the next pass's timer so lazy dependencies
    # never smear across sub-phases.
    for label, dep in [
        ("e-seed-types", "[decls state0]"),
        ("e-refine-types", "seeded-types"),
        ("e-derive-sums", "refined-types"),
        ("e-seed-values", "derived-sums"),
        ("e-elab-decls", "seeded-values"),
        ("e-wf", "elabbed"),
        ("e-extend", "result"),
        ("e-retain", "extended"),
    ]:
        s = _wrap_balanced_call(s, f'(ez "{label}"', dep)

    # Emit white-box TypeWorld & resolution counters after e-retain completes (timed as
    # perf.counters so analysis can subtract counter-collection overhead from compile.total).
    old_elab_tail = (
        "  (define retained (ez \"e-retain\" (retain-resolutions extended)))\n"
        "  [retained (_1 result)])"
    )
    new_elab_tail = (
        "  (define retained (DeepSeq extended (ez \"e-retain\" (retain-resolutions extended))))\n"
        "  (define _stats\n"
        "    (DeepSeq retained\n"
        "      (perf-probe:timed \"perf.counters\" (lambda (_)\n"
        "        (let ((ws (nt:perf-world-stats (compiler-world retained))))\n"
        "          (Seq (perf-probe:count \"type_world_ns\" (_0 ws))\n"
        "          (Seq (perf-probe:count \"type_world_overlays\" (_1 ws))\n"
        "          (Seq (perf-probe:count \"unfold_cache_entries\" (_2 ws))\n"
        "          (Seq (perf-probe:count \"subtype_cache_entries\" (Ix 3 ws))\n"
        "          (Seq (perf-probe:count \"world_revision\" (Ix 4 ws))\n"
        "               (perf-probe:count \"resolutions_count\" (Sz (compiler-resolutions retained)))))))))))))\n"
        "  (Seq _stats [retained (_1 result)]))"
    )
    # Note: we already wrapped e-retain above, so match the wrapped version.
    old_elab_tail_wrapped = (
        "  (define retained (DeepSeq extended (ez \"e-retain\" (retain-resolutions extended))))\n"
        "  [retained (_1 result)])"
    )
    s = _replace_exact(s, old_elab_tail_wrapped, new_elab_tail, "foil-new-elab stats tail")
    p.write_text(s)

    # 3. foil-lower.rvr: time all lowering & const-materialization sub-passes exclusively + counters.
    p = reaver / "foil-lower.rvr"
    s = p.read_text()
    s = _replace_exact(
        s,
        "(#bind std (#module std))",
        "(#bind perf-probe (#module perf-probe))\n(#bind std (#module std))",
        "foil-lower bind perf-probe",
    )
    old_lspan = (
        "(define (lspan lbl v)\n"
        "  (define h (ZoneStart lbl))\n"
        "  (Seq h (Seq (DeepSeq v 0) (Seq (ZoneEnd h) v))))"
    )
    new_lspan = (
        "(define (lspan lbl v)\n"
        "  (perf-probe:timed-val (strWeld \"lower.\" lbl) v))"
    )
    s = _replace_exact(s, old_lspan, new_lspan, "foil-lower lspan helper")

    # Ensure strictly sequential forcing between lower sub-phases and emit lowerable_keys counter.
    old_lkeys = '(define paths (lspan "l-keys" (unit-own-lowerable-keys final own-keys)))'
    new_lkeys = (
        '(define paths (DeepSeq [final own-keys] (lspan "l-keys" (unit-own-lowerable-keys final own-keys))))\n'
        '  (Seq (perf-probe:count "lowerable_keys" (Sz paths)) 0)'
    )
    s = _replace_exact(s, old_lkeys, new_lkeys, "foil-lower l-keys")

    s = _replace_exact(
        s,
        '(lspan "l-ir" (lower-all 0))',
        '(DeepSeq paths (lspan "l-ir" (lower-all 0)))',
        "foil-lower l-ir",
    )
    s = _replace_exact(
        s,
        '(lspan "l-foldapp"\n               (fold-app (cgen:K 0)\n                 binds))',
        '(DeepSeq binds (lspan "l-foldapp" (fold-app (cgen:K 0) binds)))',
        "foil-lower l-foldapp",
    )
    s = _replace_exact(
        s,
        '(lspan "l-codegen" (cgen:compile-expr row-ir))',
        '(DeepSeq row-ir (lspan "l-codegen" (cgen:compile-expr row-ir)))',
        "foil-lower l-codegen",
    )
    s = _replace_exact(
        s,
        '(values-pin (lspan "l-pin" (Pin values)))',
        '(values-pin (DeepSeq values (lspan "l-pin" (Pin values))))',
        "foil-lower l-pin",
    )
    s = _replace_exact(
        s,
        '      (lspan "l-insert"\n        (let* ((n (Sz paths))',
        '      (DeepSeq values-pin (lspan "l-insert"\n        (let* ((n (Sz paths))',
        "foil-lower l-insert open",
    )
    s = _replace_exact(
        s,
        '          (ins-go 0 final-ax order0 order-set))))))',
        '          (ins-go 0 final-ax order0 order-set)))))))',
        "foil-lower l-insert close",
    )

    # Emit materialized_consts count at the end of materialize-consts-go.
    old_mc_tail = (
        '  (define final\n'
        '    (lspan "mc-walk"\n'
        '      (foldl walk [(sut-ax sut) cairn:empty-ax [] 0] (subject-order sut))))\n'
        '  ;; created keys already joined the order in the walk; the module\n'
        '  ;; delta walks the order (the slot-7 write log is retired)\n'
        '  (set-subject-order (_2 final) (snap 0 (lambda (z) (_0 final)) sut)))'
    )
    new_mc_tail = (
        '  (define final\n'
        '    (DeepSeq sut (lspan "mc-walk"\n'
        '      (foldl walk [(sut-ax sut) cairn:empty-ax [] 0] (subject-order sut)))))\n'
        '  (define mat-cnt (DeepSeq final (perf-probe:count "materialized_consts" (llen (Ix 3 final)))))\n'
        '  (Seq mat-cnt (set-subject-order (_2 final) (snap 0 (lambda (z) (_0 final)) sut))))'
    )
    s = _replace_exact(s, old_mc_tail, new_mc_tail, "foil-lower mc-walk tail")
    p.write_text(s)

    # 4. foil-new-env.rvr: time read/rex, sast, check_decls, imports, head, elab.init,
    #    materialize, delta, lower, lore, finalize + module enter/exit markers & counters.
    p = reaver / "foil-new-env.rvr"
    s = p.read_text()
    s = _replace_exact(
        s,
        "(#bind std (#module std))",
        "(#bind perf-probe (#module perf-probe))\n(#bind std (#module std))",
        "foil-new-env bind perf-probe",
    )
    old_elab_mod_info = (
        "(define (elab-mod-info-in compiler sut decls)\n"
        "  (define mod\n"
        "    (foil-new-elab:compiler-subject\n"
        "      (foil-new-elab:elab-mod compiler decls)))\n"
        "  (define final (foil-lower:materialize-consts mod))\n"
        "  (define declared\n"
        "    (map (lambda (d) (foil-subject:root-path final (Ix 1 d)))\n"
        "      (filter mod-decl? decls)))\n"
        "  (define delta\n"
        "    (foil-subject:subject-entry-delta sut final))\n"
        "  (define own-keys\n"
        "      (canonical-path-set (Weld declared (map (Ix 0) delta))))\n"
        "  (define lowered (foil-lower:lower-tc-unit sut final own-keys))\n"
        "  [(force lowered) own-keys])"
    )
    new_elab_mod_info = (
        "(define (elab-mod-info-in compiler sut decls)\n"
        "  (define mod\n"
        "    (Seq compiler (Seq sut (Seq decls\n"
        "      (perf-probe:timed \"phase.elaborate\" (lambda (_)\n"
        "        (foil-new-elab:compiler-subject\n"
        "          (foil-new-elab:elab-mod compiler decls))))))))\n"
        "  (define final\n"
        "    (Seq mod\n"
        "      (perf-probe:timed \"phase.materialize\" (lambda (_)\n"
        "        (foil-lower:materialize-consts mod)))))\n"
        "  (define own-keys\n"
        "    (Seq final\n"
        "      (perf-probe:timed \"phase.delta\" (lambda (_)\n"
        "        (let ((declared (map (lambda (d) (foil-subject:root-path final (Ix 1 d))) (filter mod-decl? decls)))\n"
        "              (delta (foil-subject:subject-entry-delta sut final)))\n"
        "          (canonical-path-set (Weld declared (map (Ix 0) delta))))))))\n"
        "  (define lowered\n"
        "    (Seq final (Seq own-keys\n"
        "      (perf-probe:timed \"phase.lower\" (lambda (_)\n"
        "        (force (foil-lower:lower-tc-unit sut final own-keys)))))))\n"
        "  (Seq lowered (Seq own-keys [lowered own-keys])))"
    )
    s = _replace_exact(s, old_elab_mod_info, new_elab_mod_info, "foil-new-env elab-mod-info-in")

    old_compile_inner = (
        "(define (compile-inner context compile cache mod rexn)\n"
        "  (define base (foil-builtins:for-context (contexts:require-context context)))\n"
        "  (define sast (foil-sast:parse-module-sast 0 rexn))\n"
        "  (define imps (stream (filter mod-import? sast)))\n"
        "  (define decls (filter (lambda (r) (Nil (mod-import? r))) sast))\n"
        "  (check-declarations decls)\n"
        "  (define res[cach prev-pins layers] (construct-subject compile cache base imps))\n"
        "  ;; The fresh head uses the context over the shared import pins; all\n"
        "  ;; naming authority (substrate, the whole import closure, own decls)\n"
        "  ;; is marked into it — the pinned tail layers carry entries only\n"
        "  (define headed (make-head-mounts context mod base prev-pins layers decls))\n"
        "  (define sut (_0 headed))\n"
        "  ;; Force the head — and through its visibility marks every import's\n"
        "  ;; compile — HERE, at driver level.  Left lazy, a failing import first\n"
        "  ;; fails inside the importer's per-declaration Try in foil-new-elab\n"
        "  ;; (run-decl-pass records it as that declaration's diagnostic), and the\n"
        "  ;; next declaration re-forces the same blackholed thunk: wisp reports\n"
        "  ;; that as a fatal <<loop>> instead of the import's error.  (The prev\n"
        "  ;; pins stop DeepSeq; the unpinned direct layers in the marks do not.)\n"
        "  (DeepSeq sut 0)\n"
        "  (define out\n"
        "    (elab-mod-info-in (foil-new-elab:compiler-for-mounts (_1 headed) sut) sut decls))\n"
        "  (define perc ($Perc rexn sast (iced (Pin (_0 out))) mod (_1 out)\n"
        "    (foil-lore:capture-lore rexn)))\n"
        "  ;; Publish only a completed result, including the requested root module.\n"
        "  (DeepSeq perc [(put-foil-cache (contexts:cache-key context mod) perc cach) perc]))"
    )
    new_compile_inner = (
        "(define (compile-inner context compile cache mod rexn)\n"
        "  (define _enter (perf-probe:mark \"enter\" mod))\n"
        "  ;; Force rexn before t-start so parse.read/parse.rex/parse.normalize finish\n"
        "  ;; cleanly before compile.total begins (zero overlap).\n"
        "  (define _rex-ready (Seq _enter (Seq rexn 0)))\n"
        "  (define t-start (Seq _rex-ready (Now 0)))\n"
        "  (define base\n"
        "    (Seq t-start\n"
        "      (perf-probe:timed-shallow \"head.builtins\" (lambda (b) b)\n"
        "        (lambda (_) (foil-builtins:for-context (contexts:require-context context))))))\n"
        "  (define sast\n"
        "    (Seq base\n"
        "      (perf-probe:timed \"parse.sast\" (lambda (_) (foil-sast:parse-module-sast 0 rexn)))))\n"
        "  (define imps (stream (filter mod-import? sast)))\n"
        "  (define decls (filter (lambda (r) (Nil (mod-import? r))) sast))\n"
        "  (define _chk\n"
        "    (Seq sast\n"
        "      (perf-probe:timed \"parse.check_decls\" (lambda (_) (check-declarations decls)))))\n"
        "  (define res\n"
        "    (Seq _chk\n"
        "      (perf-probe:timed-shallow \"imports.resolve\"\n"
        "        (lambda (r) (Seq (_0 r) (Seq (Sz (_1 r)) (Seq (Sz (_2 r)) 0))))\n"
        "        (lambda (_) (construct-subject compile cache base imps)))))\n"
        "  (define cach (_0 res))\n"
        "  (define prev-pins (_1 res))\n"
        "  (define layers (_2 res))\n"
        "  (define headed\n"
        "    (Seq res\n"
        "      (perf-probe:timed \"head.build\" (lambda (_)\n"
        "        (let ((h (make-head-mounts context mod base prev-pins layers decls)))\n"
        "          (DeepSeq (_0 h) h))))))\n"
        "  (define sut (_0 headed))\n"
        "  (define mounts (_1 headed))\n"
        "  (define comp\n"
        "    (Seq headed\n"
        "      (perf-probe:timed \"elab.init\" (lambda (_)\n"
        "        (foil-new-elab:compiler-for-mounts mounts sut)))))\n"
        "  (define out (Seq comp (elab-mod-info-in comp sut decls)))\n"
        "  (define lore\n"
        "    (Seq out\n"
        "      (perf-probe:timed \"lore.capture\" (lambda (_) (foil-lore:capture-lore rexn)))))\n"
        "  (define perc\n"
        "    (Seq lore\n"
        "      (perf-probe:timed \"finalize\" (lambda (_)\n"
        "        (let ((p ($Perc rexn sast (iced (Pin (_0 out))) mod (_1 out) lore)))\n"
        "          (DeepSeq p p))))))\n"
        "  (define ret [(put-foil-cache (contexts:cache-key context mod) perc cach) perc])\n"
        "  (define t-end (Seq perc (Seq (_0 ret) (Now 0))))\n"
        "  (define _cnts\n"
        "    (Seq t-end\n"
        "      (perf-probe:timed \"perf.counters\" (lambda (_)\n"
        "        (Seq (perf-probe:count \"sast_decls\" (Sz (filter mod-decl? decls)))\n"
        "        (Seq (perf-probe:count \"sast_imports\" (Sz (filter mod-import? sast)))\n"
        "        (Seq (perf-probe:count \"own_keys\" (Sz (_1 out)))\n"
        "             (perf-probe:count \"visible_marks\"\n"
        "               (If (foil-subject:sut-visible sut)\n"
        "                 (Sz (rowify (ca:tapax (foil-subject:sut-visible sut)))) 0)))))))))\n"
        "  (define _tot (Seq _cnts (print (\"PERF\" \"compile.total\" (Div (Sub t-end t-start) 1000)))))\n"
        "  (Seq _tot (Seq (perf-probe:mark \"exit\" mod) ret)))"
    )
    s = _replace_exact(s, old_compile_inner, new_compile_inner, "foil-new-env compile-inner")

    old_read_mod = (
        "(define (read-module mod)\n"
        "  (foil-sast:parse-foil-rex\n"
        "    (read-text-file (strcat [\"foil/\" mod \".foil\"]))))"
    )
    new_read_mod = (
        "(define (read-module mod)\n"
        "  (define _re (perf-probe:mark \"read-enter\" mod))\n"
        "  (define txt (Seq _re (perf-probe:timed \"parse.read\" (lambda (_) (read-text-file (strcat [\"foil/\" mod \".foil\"]))))))\n"
        "  (define _cb (Seq txt (perf-probe:count \"source_bytes\" (Bytes txt))))\n"
        "  (define rexn (Seq _cb (DeepSeq txt (perf-probe:timed \"parse.rex\" (lambda (_) (foil-sast:parse-foil-rex txt))))))\n"
        "  (Seq rexn (Seq (perf-probe:mark \"read-exit\" mod) rexn)))"
    )
    s = _replace_exact(s, old_read_mod, new_read_mod, "foil-new-env read-module")
    p.write_text(s)

    # 5. foil-source.rvr: time new-imports normalization cleanly inside read-module.
    p = reaver / "foil-source.rvr"
    s = p.read_text()
    s = _replace_exact(
        s,
        "(#bind std (#module std))",
        "(#bind perf-probe (#module perf-probe))\n(#bind std (#module std))",
        "foil-source bind perf-probe",
    )
    old_src_read = "(define (read-module name) (new-imports (driver:read-module name)))"
    new_src_read = (
        "(define (read-module name)\n"
        "  (define raw (driver:read-module name))\n"
        "  (define _e (Seq raw (perf-probe:mark \"norm-enter\" name)))\n"
        "  (define out (Seq _e (DeepSeq raw (perf-probe:timed \"parse.normalize\" (lambda (_) (new-imports raw))))))\n"
        "  (Seq out (Seq (perf-probe:mark \"norm-exit\" name) out)))"
    )
    s = _replace_exact(s, old_src_read, new_src_read, "foil-source read-module")
    p.write_text(s)


def _stage_digest(wisp: str, instrumented: bool) -> str:
    h = hashlib.sha256()
    h.update(INSTRUMENT_VERSION.encode())
    h.update(b"inst" if instrumented else b"raw")
    h.update(Path(__file__).read_bytes())
    inputs = [
        *tr.compiler_files(),
        *(ROOT / "src/plan").glob("*.plan"),
        ROOT / "src/reaver/foil-source.rvr",
        ROOT / "src/reaver/foil-publication.rvr",
        ROOT / "src/reaver/foil-bootstrap.rvr",
        ROOT / "src/reaver/foil-test-context.rvr",
        ROOT / "src/reaver/foil-test-deps.rvr",
        ROOT / "src/foil/sys/types.foil",
        ROOT / "src/foil/sys/shrine.foil",
        ROOT / "src/foil/sys/slots.foil",
        ROOT / "src/foil/modules.tsv",
        Path(wisp),
        ROOT / "x/stage-lib",
    ]
    seen: set[Path] = set()
    for p in sorted(inputs):
        rp = p.resolve()
        if rp in seen or not rp.is_file():
            continue
        seen.add(rp)
        rel = str(rp.relative_to(ROOT)) if rp.is_relative_to(ROOT) else str(rp)
        h.update(rel.encode())
        h.update(rp.read_bytes())
    return h.hexdigest()[:16]


def ensure_boot_snapshot(wisp: str, timeout: float = 900) -> Path:
    """Return the cached boot snapshot (plan + std + rex + quip, no foil-* cached)."""
    cache = ROOT / ".check"
    cache.mkdir(exist_ok=True)
    planhash = tr.digest([*(ROOT / "src/plan").glob("*.plan"), Path(wisp), ROOT / "x/stage-lib"])
    boot_files = [
        ROOT / "src/reaver" / (m + ".rvr")
        for m in tr.reaver_closure(["std", "quip", "rex"])
        if (ROOT / "src/reaver" / (m + ".rvr")).exists()
    ]
    boot = cache / ("boot-" + planhash + "-" + tr.digest(boot_files))
    if (boot / "arena.dat").is_file():
        return boot

    with (cache / "stage.lock").open("w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if (boot / "arena.dat").is_file():
            return boot
        tmp = Path(tempfile.mkdtemp(prefix="perf-boot-", dir=cache))
        env = dict(os.environ, WISP=wisp, TEST_ROOT=str(ROOT))
        code, complete, _ = tr.run_process(
            ["sh", "-ec", '. "$TEST_ROOT/x/stage-lib"; stage_repl "$WISP" "$TEST_ROOT"'],
            tmp,
            "",
            timeout,
            env,
        )
        log = (tmp / "out.log").read_text(errors="replace")
        if code or not complete or tr.ERROR.search(log):
            raise RuntimeError(f"Boot snapshot staging failed: {tmp}/out.log")
        tr.copy_snapshot(tmp / "snap", boot)
        shutil.rmtree(tmp, ignore_errors=True)
        return boot


def ensure_staged(
    wisp: str,
    *,
    instrumented: bool = True,
    fresh: bool = False,
    timeout: float = 900,
) -> tuple[Path, Path]:
    """Ensure a cached snapshot + src tree with Foil compiler & system context preloaded.

    Returns `(snapshot_dir, staged_src_dir)`.
    """
    perf_cache = ROOT / ".check" / "perf-foil"
    perf_cache.mkdir(parents=True, exist_ok=True)
    digest = _stage_digest(wisp, instrumented)
    kind = "inst" if instrumented else "raw"
    stage_dir = perf_cache / f"stage-{kind}-{digest}"
    ready = stage_dir / "ready"

    with (perf_cache / "stage.lock").open("w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if ready.exists() and (stage_dir / "snap" / "arena.dat").is_file() and not fresh:
            return stage_dir / "snap", stage_dir / "src"

        if stage_dir.exists():
            shutil.rmtree(stage_dir)
        tmp = Path(tempfile.mkdtemp(prefix=f"staging-{kind}-", dir=perf_cache))
        try:
            shutil.copytree(ROOT / "src", tmp / "src")
            if instrumented:
                instrument_sources(tmp / "src")
            boot = ensure_boot_snapshot(wisp, timeout=timeout)
            tr.copy_snapshot(boot, tmp / "snap")

            # Load the compiler chain + foil-test-context (which compiles sys/* once)
            # and run a tiny warmup compile so bytecode/laws are warm in the snapshot.
            warmup_src = (
                '(#bind std (#module std))\n'
                '(#import std)\n'
                '(#bind reef (#module reef))\n'
                '(#import reef)\n'
                '(#bind driver (#module foil-new-env))\n'
                '(#bind source (#module foil-source))\n'
                '(#bind fixture (#module foil-test-context))\n'
                '(#bind pub (#module foil-publication))\n'
                '(#bind warmup-res (source:compile (fixture:files driver:empty-foil-cache ["test_fixtures/demo"]) driver:empty-foil-cache "test_fixtures/demo"))\n'
                '(DeepSeq warmup-res (print "PERF-STAGE-DONE"))\n'
            )
            print(
                f"Staging {'instrumented' if instrumented else 'uninstrumented'} "
                f"Foil compiler snapshot ({digest})...",
                file=sys.stderr,
                flush=True,
            )
            code, complete, secs = tr.run_process(
                [wisp, "--file-root", str(tmp / "src"), "snap", "root", "_"],
                tmp,
                warmup_src,
                timeout,
            )
            log = (tmp / "out.log").read_text(errors="replace")
            if code or not complete or '"PERF-STAGE-DONE"' not in log or tr.ERROR.search(log):
                raise RuntimeError(
                    f"Staging failed (code={code}, complete={complete}, {secs:.1f}s); "
                    f"inspect {tmp}/out.log"
                )
            print(
                f"Staged {kind} snapshot in {secs:.1f}s -> {stage_dir}",
                file=sys.stderr,
                flush=True,
            )
            (tmp / "ready").write_text(f"{digest}\n")
            tmp.rename(stage_dir)
        except BaseException:
            # Keep failed staging dir for debugging only on unexpected failure
            raise
        return stage_dir / "snap", stage_dir / "src"
