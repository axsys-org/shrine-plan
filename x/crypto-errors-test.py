"""Crypto validation failures must be catchable through both bindings.

Each case checks the PLAN exception payload and successful recovery with Try.
Ed25519Verify's total behavior is tested in crypto-tests.
"""
from concurrent.futures import ThreadPoolExecutor
import os
from pathlib import Path
import shutil
import tempfile

from test_runner import ROOT, copy_template, run_process, stage


def main():
    wisp = os.environ.get('WISP') or shutil.which('wisp')
    if not wisp:
        raise SystemExit('Set WISP or enter nix develop')
    template = stage(wisp, False, 900)
    work = Path(tempfile.mkdtemp(prefix='crypto-errors-', dir=ROOT / '.check'))
    print('Crypto validation logs:', work, flush=True)
    cases = [
        ('Blake3', 'digest', '0'),
        ('Sha256', 'sha', '0'),
        ('Blake3Keyed', 'keyed', '(Bex 248) 1'),
        ('Blake3Keyed', 'keyed', '(Bex 264) 1'),
        ('Blake3Keyed', 'keyed', '(Bex 256) 0'),
        ('HmacSha256', 'hmac', '0 1'),
        ('HmacSha256', 'hmac', '1 0'),
        ('Ed25519PublicKey', 'public_key', '(Bex 248)'),
        ('Ed25519PublicKey', 'public_key', '(Bex 264)'),
        ('Ed25519Sign', 'sign', '(Bex 248) 1'),
        ('Ed25519Sign', 'sign', '(Bex 264) 1'),
        ('Ed25519Sign', 'sign', '(Bex 256) 0'),
        ('BatHash', 'bat_digest', '0'),
    ]
    errors = {
        'Blake3': 'Blake3: expected a byte bar',
        'Sha256': 'Sha256: expected a byte bar',
        'Blake3Keyed': 'Blake3Keyed: expected a 32-byte key bar and message bar',
        'HmacSha256': 'HmacSha256: expected key and message byte bars',
        'Ed25519PublicKey': 'Ed25519PublicKey: expected a 32-byte seed bar',
        'Ed25519Sign': 'Ed25519Sign: expected a 32-byte seed bar and message bar',
        'BatHash': 'BatHash: malformed BAT',
    }
    common = '(#bind std (#module std))\n(#import std)\n'
    reaver = common + '(#bind crypto (#module crypto))\n'
    foil = common + '''(#bind fixture (#module foil-test-context))
(#bind source (#module foil-source))
(#bind driver (#module foil-new-env))
(define loaded (source:compile (fixture:files 0 ["test_fixtures/crypto"])
  0 "test_fixtures/crypto"))
'''

    def check(job):
        language, index = job
        primop, function, arguments = cases[index]
        directory = work / f'{language}-{index}'
        copy_template(template, directory / 'snap')
        if language == 'reaver':
            setup, call = reaver, f'crypto:{primop}'
        else:
            setup = foil + ('(define invoke (driver:get-perc '
                            f'["crypto_fixture" "{function}"] (_1 loaded)))\n')
            call = 'invoke'
        program = setup + ('(print "CRYPTO-ERROR-READY")\n'
                           '(define outcome (Try (lambda (ignored) '
                           f'({call} {arguments})) 0))\n'
                           f'assert(Equal (1 "{errors[primop]}") outcome)\n'
                           '(print "TEST-RUN-DONE")\n')
        code, finished, _ = run_process(
            [wisp, '--file-root', str(ROOT / 'src'), 'snap', 'root', '_'],
            directory, program, 120)
        log = (directory / 'out.log').read_text()
        assert finished and code == 0, (language, primop, arguments, directory)
        assert '"CRYPTO-ERROR-READY"' in log, directory
        assert '("ERROR"' not in log, directory
        assert '"TEST-RUN-DONE"' in log, directory

    with ThreadPoolExecutor(max_workers=2) as pool:
        list(pool.map(check, [(language, index) for language in ('reaver', 'foil')
                              for index in range(len(cases))]))
    print('CRYPTO-ERRORS-PASS', flush=True)


if __name__ == '__main__':
    main()
