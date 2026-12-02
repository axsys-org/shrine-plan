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

    def check(language):
        directory = work / language
        copy_template(template, directory / 'snap')
        setup = reaver if language == 'reaver' else foil
        checks = []
        for index, (primop, function, arguments) in enumerate(cases):
            if language == 'reaver':
                call = f'crypto:{primop}'
            else:
                checks.append(
                    f'(define invoke_{index} (driver:get-perc '
                    f'["crypto_fixture" "{function}"] (_1 loaded)))')
                call = f'invoke_{index}'
            checks.append(
                f'(define outcome_{index} (Try (lambda (ignored) '
                f'({call} {arguments})) 0))')
            checks.append(
                f'assert(Equal (1 "{errors[primop]}") outcome_{index})')
        program = (setup
                   + '(print "CRYPTO-ERROR-READY")\n'
                   + '\n'.join(checks) + '\n'
                   + '(print "TEST-RUN-DONE")\n')
        code, finished, _ = run_process(
            [wisp, '--file-root', str(ROOT / 'src'), 'snap', 'root', '_'],
            directory, program, 120)
        log = (directory / 'out.log').read_text()
        assert finished and code == 0, (language, directory)
        assert '"CRYPTO-ERROR-READY"' in log, directory
        assert '("ERROR"' not in log, directory
        assert '"TEST-RUN-DONE"' in log, directory

    with ThreadPoolExecutor(max_workers=2) as pool:
        list(pool.map(check, ('reaver', 'foil')))
    print('CRYPTO-ERRORS-PASS', flush=True)


if __name__ == '__main__':
    main()
