"""Serve the Goo panel's Foil-authored transition from a resident Wisp evaluator."""
import argparse
import contextlib
import json
import os
import re
from pathlib import Path
import shutil
import signal
import socket
import statistics
import struct
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parents[4]
sys.path[:0] = [str(ROOT / 'x'), str(ROOT / 'extras/x')]
import test_runner
from fixture_sources import materialize

# Input reads one pipe write per synchronous request; Print writes a cord.
# A high sentinel byte makes zero and all leading zero bytes unambiguous.
SERVICE = """
(#bind std (#module std))
(#import std)
(#bind opt (#module plangrm))
(Install opt:compileP6)
(#bind src (#module foil-source))
(#bind fixture (#module foil-test-context))
(#bind driver (#module foil-new-env))
(#bind reef (#module reef))
(define (batch curve n total)
  (If (Eq n 0) total
    (let ((next (Add total (curve (Mod (Mul n 41497) 1000001)))))
      (Seq next (batch curve (Dec n) next)))))
(define (serve curve)
  (define packet (Input 5))
  (define msg (reef:bignat-to-text packet))
  (define arg (Rsh msg 8))
  (If (Le packet 1) 0
    (let ((v (If (Eq (Mod msg 256) 83) (curve arg)
                 (batch (If (Eq (Mod msg 256) 66) curve (lambda (x) x)) arg 0))))
      (Seq (Print (Add (Lsh 1 64) v)) (serve curve)))))
(define (run ignored)
  (define name POLICY_MODULE)
  (define built (src:compile (fixture:files 0 [name]) 0 name))
  (define subject (driver:perc-subject (_1 built)))
  (define policy (driver:source-entry-val POLICY_PATH subject))
  (define curve POLICY_PIN)
  (define duration POLICY_DURATION)
  (If (IsPin curve)
    (Seq (Print (PinHash curve)) (Seq (Print (Add (Lsh 1 64) duration)) (serve (Unpin curve))))
    (Throw "expect a Foil curve pin")))
(#run (run 0))
"""

@contextlib.contextmanager
def sampler(wisp, policy=("goo_app/prepared_tests", "goo_prepared_tests", "code_block_motion"), mounts=(), *, direct_pin=False, source_override=None):
    """Yield a compiled unary natural pin and its synchronous query. Motion policies also carry duration."""
    with tempfile.TemporaryDirectory(prefix='goo-motion-') as tmp:
        work = Path(tmp)
        materialize(ROOT, ROOT / 'extras', work / 'src', ['goo', *mounts], native_tests=True)
        test_runner.copy_template(test_runner.stage(wisp, False, 300), work / 'snap')
        module, namespace, entry = policy
        if not re.fullmatch(r'[A-Za-z0-9_]+(?:/[A-Za-z0-9_]+)*', module) or not all(
                re.fullmatch(r'[A-Za-z0-9_]+', part) for part in (namespace, entry)):
            raise ValueError("invalid Foil motion policy path")
        if source_override:
            (work / 'src/foil' / (module + '.foil')).write_bytes(Path(source_override).read_bytes())
        source = SERVICE.replace('POLICY_PIN', 'policy' if direct_pin else
            '((driver:source-entry-val ["goo_motion" "curve_pin"] subject) policy)').replace(
            'POLICY_DURATION', '0' if direct_pin else
            '((driver:source-entry-val ["goo_motion" "duration"] subject) policy)').replace('POLICY_MODULE', json.dumps(module)).replace(
            'POLICY_PATH', f'[{json.dumps(namespace)} {json.dumps(entry)}]')
        (work / 'src/motion.rvr').write_text(source)
        log = work / 'wisp.log'
        with log.open('wb') as err, subprocess.Popen([wisp, '--file-root', str(work/'src'), 'snap', 'root', '_', 'motion.rvr'],
                              cwd=work, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=err) as proc:
            def read_value(length):
                raw = proc.stdout.read(length + 1)
                if len(raw) != length + 1 or raw[-1] != 1:
                    with log.open('rb') as saved:
                        saved.seek(max(0, log.stat().st_size - 2048))
                        detail = saved.read().decode(errors='replace')
                    raise RuntimeError(f'Wisp returned invalid motion data: {raw!r}\n{detail}')
                return raw[:-1]
            try:
                digest = read_value(32).hex()
                duration = int.from_bytes(read_value(8), 'little')
                def query(op, arg):
                    proc.stdin.write(struct.pack('<cI', op, arg))
                    proc.stdin.flush()
                    return int.from_bytes(read_value(8), 'little')
                yield digest, duration, query
            finally:
                proc.terminate()

def main():
    def stop(signum, frame):
        raise SystemExit(128 + signum)

    signal.signal(signal.SIGTERM, stop)
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('socket', type=Path, nargs='?')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--sample-at', type=int, nargs='+', metavar='U',
                      help='Sample normalized progress in millionths, in the supplied order')
    mode.add_argument('--bench', action='store_true', help='Time batches of Wisp applications')
    parser.add_argument('--wisp', default=os.environ.get('WISP') or shutil.which('wisp'))
    parser.add_argument('--policy', nargs=3, metavar=('MODULE', 'NAMESPACE', 'ENTRY'),
                        default=('goo_app/prepared_tests', 'goo_prepared_tests', 'code_block_motion'),
                        help='Foil declaration holding the transition')
    parser.add_argument('--mount', action='append', default=[], help='additional Foil source mount')
    args = parser.parse_args()
    if not args.wisp:
        parser.error('set WISP or provide --wisp')
    if args.sample_at is not None:
        if any(u < 0 or u > 1000000 for u in args.sample_at):
            parser.error('progress must be in the interval 0 through 1000000')
        with sampler(args.wisp, args.policy, args.mount) as (digest, duration, query):
            print(json.dumps({'pin': digest, 'duration_ns': duration,
                              'samples': [{'u': u, 'progress': query(b'S', u)}
                                          for u in args.sample_at]}))
        return
    if args.bench:
        with sampler(args.wisp, args.policy, args.mount) as (digest, duration, query):
            count = 8192
            totals = {b'B': [], b'C': []}
            samples = [(n * 41497) % 1000001 for n in range(1, count + 1)]
            expected = {b'B': sum(1000000 - (1000000 - u)**3 // 10**12 for u in samples),
                        b'C': sum(samples)}
            for repetition in range(32):
                for op in ([b'B', b'C'] if repetition % 2 == 0 else [b'C', b'B']):
                    start = time.monotonic_ns()
                    result = query(op, count)
                    elapsed = time.monotonic_ns() - start
                    if result != expected[op]:
                        raise ValueError(f'Wrong Wisp batch checksum for {op!r}: {result}')
                    if repetition >= 2:
                        totals[op].append(elapsed / count)
            print(json.dumps({'pin': digest, 'samples_per_batch': count, 'batches': 30,
                              'curve_batch_ns_per_sample': totals[b'B'],
                              'identity_batch_ns_per_sample': totals[b'C'],
                              'curve_median_ns_per_sample': statistics.median(totals[b'B']),
                              'identity_median_ns_per_sample': statistics.median(totals[b'C']),
                              'paired_incremental_median_ns_per_sample':
                                  statistics.median(b-c for b, c in zip(totals[b'B'], totals[b'C']))}))
        return
    if args.socket is None:
        parser.error('supply a socket path or --bench')
    with sampler(args.wisp, args.policy, args.mount) as (digest, duration, query), socket.socket(socket.AF_UNIX) as server:
        server.bind(str(args.socket))
        try:
            server.listen()
            print(json.dumps({'curve': digest, 'duration_ns': duration}), flush=True)
            while True:
                conn, _ = server.accept()
                with conn, conn.makefile('rb') as incoming:
                    for line in incoming:
                        if line == b'I\n':
                            result = f'{digest} {duration}'
                        else:
                            words = line.split()
                            if len(words) != 2 or words[0] != b'S' or not words[1].isdigit():
                                break
                            arg = int(words[1])
                            if arg > 1000000:
                                break
                            result = str(query(b'S', arg))
                        try:
                            conn.sendall((result + '\n').encode())
                        except BrokenPipeError:
                            break
        finally:
            args.socket.unlink(missing_ok=True)

if __name__ == '__main__':
    main()
