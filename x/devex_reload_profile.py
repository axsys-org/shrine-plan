"""Opt-in phase probes for profile-devex's disposable Reaver sources.

Times are inclusive wall-clock nanoseconds from Now, not CPU samples. Timers
force results at phase boundaries; nested intervals expose attribution and any
unassigned parent time. No cache inputs, compatibility checks, or publications
are removed. Instrumentation fails closed when a source anchor changes.
"""
import ast
import json
from pathlib import Path
import re
import statistics

import test_runner as runner


HELPER = '''(#bind std (#module std))
(#import std)
(define (timed label deps f)
  (define start (DeepSeq deps (Now 0)))
  (define result (Seq start (f 0)))
  (define end (DeepSeq result (Now 0)))
  (Seq (print ("DEVEX-PHASE" label start end)) result))
(#export timed)
'''


def instrument(source):
    reaver = Path(source) / 'reaver'
    (reaver / 'devex-measure.rvr').write_text(HELPER)

    def edit(name, changes):
        path = reaver / name
        text = path.read_text()
        for before, after in changes:
            if text.count(before) != 1:
                raise ValueError(f'Reload probe needs updating: {name}: {before}')
            text = text.replace(before, after, 1)
        path.write_text('(#bind measure (#module devex-measure))\n' + text)

    def timed(expression, label, deps='0'):
        return f'(measure:timed "{label}" {deps} (lambda (_) {expression}))'

    def wrap(expression, label, deps='0'):
        return expression, timed(expression, label, deps)

    edit('eden.rvr', [
        wrap('(incremental:prepare source:read-module (modules:read 0)\n'
             '    (context:publication-key origin) (context:compiler-key origin) self\n'
             '    root sys previous images ["stdlib/runtime"])',
             'core.prepare_plan'),
        wrap('(reload:compile plan images driver:empty-foil-cache)', 'core.compile_and_check', 'plan'),
        # Include the empty-delta shortcut, so every request has this phase.
        wrap('(Ifz (Sz (publication:definition-names plan)) state\n'
             '    (_0 (need-ok (publication:publish-local old slot code 0 0 state))))',
             'core.publish', 'code'),
        wrap('(Ice pinned)', 'core.ice', 'code'),
        wrap('(rebuild-core self system resolve slot (_0 (_0 prior)) (_1 (_0 prior)))', 'core.rebuild'),
        wrap('(source:prepare-publication-with read\n'
             '      (context:publication-key origin) (context:compiler-key origin)\n'
             '      root imported (previous state) (map _0 compile))', 'mount.prepare_plan'),
        wrap('(reload:compile prepared (images-at path state) (_1 (Unpin core-code)))',
             'mount.compile_and_check', 'prepared'),
        wrap('(publication:publish-local (Unpin core-pin)\n          slot code 0 0 state)',
             'mount.publish', 'code'),
        wrap('(need-ok ((tool ["eden" "refresh"]) (_0 local)))', 'candidate.refresh', 'local'),
        # The entire loaded fold is already forced by eden:prepare's result.
        ('  (define loaded\n    (foldl', '  (define loaded\n    (measure:timed "candidate.mounts" initial (lambda (_) (foldl'),
        ('      initial specs))\n  (define (hook', '      initial specs))))\n  (define (hook'),
        ('(define config (config-for installed))',
         '(define config ' + timed('(config-for installed)', 'candidate.routes', 'installed') + ')'),
        wrap('((draft-tool "reconcile") draft-ports editable)', 'candidate.reconcile', 'editable'),
    ])

    old_compile = '''  (define kept (retained plan images))
  (define code (pub:compile (prepare plan images) cache))
  (DeepSeq (map (lambda (old)
    (define before (Unpin (_1 (need (find (lambda (pair)
      (Equal (_0 pair) (_0 old))) images)))))
    (define after (pub:compiled-module code (_3 old)))
    (If (Equal (schema before (_1 old)) (schema after (_1 old))) 0
      (error ["reload-incompatible-type" (_1 old)]))) kept) code))'''
    new_compile = '''  (define kept (measure:timed "types.collect" plan (lambda (_) (retained plan images))))
  (define prepared (measure:timed "types.prepare" kept (lambda (_) (prepare plan images))))
  (define code (measure:timed "compile.modules" prepared (lambda (_) (pub:compile prepared cache))))
  (DeepSeq (measure:timed "types.check" code (lambda (_) (map (lambda (old)
    (define before (Unpin (_1 (need (find (lambda (pair)
      (Equal (_0 pair) (_0 old))) images)))))
    (define after (pub:compiled-module code (_3 old)))
    (If (Equal (schema before (_1 old)) (schema after (_1 old))) 0
      (error ["reload-incompatible-type" (_1 old)]))) kept))) code))'''
    edit('foil-reload.rvr', [(old_compile, new_compile)])

    old_publish = '''  (define ctx (compilation-context (Unpin (_0 compiled))))
  ((driver:get-perc ["compiler_publication" "local"] policy)
    (context:publication-key ctx) slot (force (definition-records compiled))
    ((driver:get-perc ["soul" "unsigned"] policy) now block) state))'''
    new_publish = '''  (define ctx (compilation-context (Unpin (_0 compiled))))
  (define records (measure:timed "publication.descriptors" compiled
    (lambda (_) (force (definition-records compiled)))))
  (measure:timed "publication.store" records (lambda (_)
    ((driver:get-perc ["compiler_publication" "local"] policy)
      (context:publication-key ctx) slot records
      ((driver:get-perc ["soul" "unsigned"] policy) now block) state))))'''
    edit('foil-publication.rvr', [(old_publish, new_publish)])

    interface = '''(compatibility:require-interface old
        (eden:module (PreparedWorld.images built) "stdlib/runtime")
        [["helm" "continue"]
         ["helm" "out_snapshot"]
         ["eden" "keeper"]
         ["eden" "enroll_missing_core_feet"]
         ["eden" "http_out_creds"]
         ["fs_foot" "continue"] ["fs_read" "read"]
         ["http_foot" "continue"]
         ["http_foot" "run_with_port"]
         ["http_foot" "fanout_continue"]
         ["http_out_foot" "continue"]
         ["timer_foot" "continue"]])'''
    dispatch = '''(Seq (DeepSeq (map (lambda (req)
            (Seq (Send (_2 req) (_3 req)) (Send (_0 req) (_1 req)))) requests) 0)
            (DeepSeq (map (lambda (req) (Send (_0 req) (_1 req))) facts) 0))'''
    edit('eden-reload.rvr', [
        wrap('(eden:prepare self system resolve slot port (map _0 given)\n          "" [($ReloadBase state images)])',
             'candidate.prepare'),
        wrap(interface, 'compatibility.interfaces', 'built'),
        wrap('((tool ["namespace" "create"]) self (_1 current) (_2 current))',
             'namespace.validate', '[built core]'),
        wrap('(DeepSeq [current access config requests continue members facts read-files] 0)',
             'bindings.force', '[built core valid]'),
        wrap('(keep current)', 'commit.persist'),
        wrap(dispatch, 'commit.dispatch'),
        wrap('(force (build 0))', 'candidate.build'),
        wrap('(Seq (SendCaps server card [0]) (Recv 0))', 'reload.exchange'),
    ])


def number(atom):
    if atom.startswith('"'):
        quoted = '"' + atom[1:-1].replace('""', '\\"') + '"'
        return int.from_bytes(ast.literal_eval(quoted).encode('latin1'), 'little')
    return int(atom)


def workload(log):
    matches = list(re.finditer(r'^\("CORE-RELOAD"\s+' + runner.ATOM + r'\s+' + runner.ATOM + r'\)\s*$', log, re.M))
    if len(matches) != 1:
        raise ValueError('Expected one core reload module-count record')
    return dict(compiled_modules=number(matches[0][1]), reused_modules=number(matches[0][2]))


def parse(log):
    pattern = r'^\("DEVEX-PHASE"\s+' + r'\s+'.join([runner.ATOM] * 3) + r'\)\s*$'
    matches = list(re.finditer(pattern, log, re.M))
    if len(matches) != len(re.findall(r'^\("DEVEX-PHASE"', log, re.M)):
        raise ValueError('Malformed reload timing record')
    rows = [dict(name=runner.decode_atom(m[1]), start_ns=number(m[2]), end_ns=number(m[3]))
            for m in matches]
    rows.sort(key=lambda r: (r['start_ns'], -r['end_ns']))
    for i, row in enumerate(rows):
        if row['end_ns'] < row['start_ns']:
            raise ValueError(f'Clock moved backwards: {row}')
        row.update(id=i, seconds=(row['end_ns'] - row['start_ns']) / 1e9, parent=None)
        # These probes cover serial work inside one request. Concurrent foot
        # continuations are not instrumented or inferred from dispatch duration.
        parents = [p for p in rows[:i] if p['start_ns'] <= row['start_ns'] and p['end_ns'] >= row['end_ns']]
        if parents:
            row['parent'] = parents[-1]['id']
    for row in rows:
        children = sorted((c['start_ns'], c['end_ns']) for c in rows if c['parent'] == row['id'])
        previous = row['start_ns']
        for start, end in children:
            if start < previous:
                raise ValueError('Overlapping sibling phases; cannot compute exclusive time')
            previous = end
        row['exclusive_seconds'] = row['seconds'] - sum((end - start) / 1e9 for start, end in children)
    required = ['reload.exchange', 'candidate.build', 'candidate.prepare', 'core.rebuild',
                'core.prepare_plan', 'core.compile_and_check', 'core.publish', 'core.ice',
                'compatibility.interfaces', 'namespace.validate', 'bindings.force',
                'commit.persist', 'commit.dispatch']
    for name in required:
        if sum(row['name'] == name for row in rows) != 1:
            raise ValueError(f'Expected one completed {name} phase')
    if sum(row['parent'] is None for row in rows) != 1 or rows[0]['name'] != 'reload.exchange':
        raise ValueError('Reload phases are not contained in one exchange')
    return rows


def save(output, samples):
    output = Path(output)
    (output / 'reload-phases.json').write_text(json.dumps(samples, indent=2) + '\n')
    origin = min(row['start_ns'] for s in samples for row in s['phases'])
    trace = [dict(name=row['name'], cat='reload', ph='X', pid=1, tid=1,
                  ts=(row['start_ns'] - origin) / 1000, dur=(row['end_ns'] - row['start_ns']) / 1000,
                  args=dict(scenario=s['scenario'], event_id=s['event_id'],
                            exclusive_seconds=row['exclusive_seconds']))
             for s in samples for row in s['phases']]
    (output / 'reload-phases.trace.json').write_text(json.dumps(dict(traceEvents=trace)) + '\n')
    lines = ['# Reload phase timings', '',
             'Wall time in seconds. Inclusive parents contain their children; do not add them.',
             'Exclusive time subtracts direct child intervals. Dispatch measures sends, not foot completion.',
             'Runtime traces use their own clock, normalized to the first exchange; client traces are separate.', '']
    for scenario in dict.fromkeys(s['scenario'] for s in samples):
        chosen = [s for s in samples if s['scenario'] == scenario]
        clients = [s['client_seconds'] for s in chosen]
        lines += [f'## {scenario}', '',
                  f'Client median {statistics.median(clients):.6f} s; n={len(chosen)}.', '',
                  '| Phase path | n | Inclusive median | Inclusive range | Exclusive median |',
                  '|---|---:|---:|---:|---:|']
        groups = {}
        for sample in chosen:
            for row in sample['phases']:
                names = [row['name']]
                parent = row['parent']
                while parent is not None:
                    above = sample['phases'][parent]
                    names.append(above['name'])
                    parent = above['parent']
                groups.setdefault(' / '.join(reversed(names)), []).append(row)
        for path, rows in groups.items():
            inclusive = [r['seconds'] for r in rows]
            exclusive = [r['exclusive_seconds'] for r in rows]
            lines.append(f'| {path} | {len(rows)} | {statistics.median(inclusive):.6f} | '
                         f'{min(inclusive):.6f}–{max(inclusive):.6f} | {statistics.median(exclusive):.6f} |')
        lines.append('')
    (output / 'reload-phases.md').write_text('\n'.join(lines))
