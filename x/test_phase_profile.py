"""Opt-in test phase probes; only instrument the runner's frozen source copy.

Timers force phase results. Failed/incomplete spans are rejected, never treated
as successful timing samples. No compiler keys, cache lifetimes or tests change.
"""
import json
from pathlib import Path
import re

from devex_reload_profile import number
import test_runner as runner


HELPER = '''(#bind std (#module std))
(#import std)
(define (mark event name scope)
  (define now (Now 0))
  (Seq (print (event name scope now)) now))
(define (begin name scope) (mark "TEST-PHASE-BEGIN" name scope))
(define (end name scope) (mark "TEST-PHASE-END" name scope))
(define (timed name scope deps f)
  (define start (DeepSeq deps (begin name scope)))
  (define result (Seq start (f 0)))
  (Seq (DeepSeq result (end name scope)) result))
(#export begin end timed)
'''


def timed(expression, name, scope, deps='0'):
    return f'(test_measure:timed {runner.rvr_string(name)} {scope} {deps} (lambda (_) {expression}))'


def mark(event, name, scope):
    return f'(Seq (test_measure:{event} {runner.rvr_string(name)} {runner.rvr_string(scope)}) 0)'


def instrument(source):
    source = Path(source) / 'reaver'
    (source / 'test-measure.rvr').write_text(HELPER)
    path = source / 'foil-test-runner.rvr'
    text = path.read_text()
    changes = [
        ('(test-cache:module cache mod)', timed('(test-cache:module cache mod)', 'artifact.select', 'mod', 'cache')),
        ('(deps:prepare cache [mod])', timed('(deps:prepare cache [mod])', 'prepare', 'mod', 'cache')),
        ('(publication:compile plan cache)', timed('(publication:compile plan cache)', 'compile', 'mod', 'plan')),
        ('''(foil:compile-context
                         (publication:compilation-context plan)
                         (lambda (name) (error ["unprepared-test-source" name]))
                         (_1 built) mod)''', timed('''(foil:compile-context
                         (publication:compilation-context plan)
                         (lambda (name) (error ["unprepared-test-source" name]))
                         (_1 built) mod)''', 'artifact.select', 'mod', 'built')),
        ('''(If (Equal kind "native") (native entry) (docs entry))''', timed('''(If (Equal kind "native") (native entry) (docs entry))''', 'execute', 'mod', 'entry')),
        ('''  (define case-unit (abi:constructor entry ["unit"]))
  (define cases (foil:source-entry-val ["tests"] sut))''',
         '''  (define setup (test_measure:timed "native.setup" mod entry
    (lambda (_) [(abi:constructor entry ["unit"]) (foil:source-entry-val ["tests"] sut)])))
  (define case-unit (_0 setup))
  (define cases (_1 setup))'''),
        ('((_1 c) case-unit)', timed('((_1 c) case-unit)', 'case.execute', '(strcat [mod "/" name])', '[c case-unit]')),
        ('(doctest:bundle-with (foil:perc-world entry) (foil:perc-subject entry))',
         timed('(doctest:bundle-with (foil:perc-world entry) (foil:perc-subject entry))', 'docs.setup', 'mod', 'entry')),
        ('(doctest:run-doctest subj dt)', timed('(doctest:run-doctest subj dt)', 'case.execute', '(strcat [mod "/" name])', '[subj dt]')),
    ]
    for before, after in changes:
        if text.count(before) != 1:
            raise ValueError(f'Test phase probe needs updating: {before}')
        text = text.replace(before, after, 1)
    path.write_text('(#bind test_measure (#module test-measure))\n' + text)
    path = source / 'foil-test-cache.rvr'
    text = path.read_text()
    for expression, name, scope, deps in [
        ('(refresh cache changed)', 'cache.invalidate', '"cache"', '[cache changed]'),
        ('(deps:prepare compacted missing)', 'prepare', '"batch"', '[compacted missing]'),
        ('(publication:compile plan compacted)', 'compile', '"batch"', '[plan compacted]'),
    ]:
        # refresh also occurs in its definition and the legacy prepare helper.
        if name == 'cache.invalidate':
            before = '(define seed ' + expression + ')'
            after = '(define seed ' + timed(expression, name, scope, deps) + ')'
        else:
            before, after = expression, timed(expression, name, scope, deps)
        if text.count(before) != 1:
            raise ValueError(f'Test cache phase probe needs updating: {before}')
        text = text.replace(before, after, 1)
    path.write_text('(#bind test_measure (#module test-measure))\n' + text)


def parse(log):
    pattern = re.compile(r'^\("TEST-PHASE-(BEGIN|END)"\s+' + r'\s+'.join([runner.ATOM] * 3) + r'\)\s*$', re.M)
    matches = list(pattern.finditer(log))
    if len(matches) != len(re.findall(r'^\("TEST-PHASE-', log, re.M)):
        raise ValueError('Malformed test phase record')
    rows, stack = [], []
    previous = None
    for match in matches:
        event, name, scope, timestamp = match.groups()
        name, scope, timestamp = runner.decode_atom(name), runner.decode_atom(scope), number(timestamp)
        if previous is not None and timestamp < previous:
            raise ValueError('Test phase clock moved backwards')
        previous = timestamp
        if event == 'BEGIN':
            row = dict(id=len(rows), name=name, scope=scope, start_ns=timestamp,
                       parent=stack[-1]['id'] if stack else None)
            rows.append(row)
            stack.append(row)
        else:
            if not stack or (stack[-1]['name'], stack[-1]['scope']) != (name, scope):
                raise ValueError('Mismatched test phase boundary')
            row = stack.pop()
            row.update(end_ns=timestamp, seconds=(timestamp - row['start_ns']) / 1e9)
    if stack or not rows:
        raise ValueError('Incomplete test phase recording')
    if sum(row['parent'] is None for row in rows) != 1 or rows[0]['name'] != 'runtime.group':
        raise ValueError('Expected one runtime.group phase enclosing the worker')
    for row in rows:
        row['exclusive_seconds'] = row['seconds'] - sum(c['seconds'] for c in rows if c['parent'] == row['id'])
    return rows


def save(directory, phases):
    directory = Path(directory)
    (directory / 'phases.json').write_text(json.dumps(phases, indent=2) + '\n')
    trace = []
    for lane, key in enumerate(('preparation_runtime', 'runtime')):
        rows = phases.get(key, [])
        origin = rows[0]['start_ns'] if rows else 0
        trace.extend(dict(name=row['name'], cat=key, ph='X', pid=1, tid=lane,
                          ts=(row['start_ns']-origin)/1000, dur=row['seconds']*1e6,
                          args=dict(scope=row['scope'], exclusive_seconds=row['exclusive_seconds'])) for row in rows)
    (directory / 'phases.trace.json').write_text(json.dumps(dict(traceEvents=trace)) + '\n')
