#!/usr/bin/env python3
"""Write data/base.json into a Shrine world through MCP. Replaying replaces the seeded records."""
import json
import sys
import time
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent
URL = (sys.argv[1] if len(sys.argv) > 1 else 'http://127.0.0.1:8150').rstrip('/') + '/mcp'
NODE = '/0x11'
BASE = NODE + '/user/harness'
WHO = 'fable'
FOLDERS = {'projects': 'Projects', 'tasks': 'Tasks', 'skills': 'Skills', 'memories': 'Memories'}


def rpc(method, params=None):
    body = json.dumps({'jsonrpc': '2.0', 'id': time.time_ns(), 'method': method, 'params': params or {}}).encode()
    request = urllib.request.Request(URL, body, {'Content-Type': 'application/json'})
    with urllib.request.urlopen(request, timeout=180) as response:
        reply = json.load(response)
    if 'error' in reply:
        raise RuntimeError(reply)
    return reply['result']


def tool(name, **arguments):
    result = rpc('tools/call', {'name': 'mcp/' + name, 'arguments': arguments})
    if result.get('isError'):
        raise RuntimeError(result)
    return result['structuredContent']


def write(records, **more):
    result = tool('write', records=records, who=WHO, **more)
    if result.get('refused'):
        raise RuntimeError(result)
    return result


def rec(path, **slots):
    return {'path': path, 'slots': {key: value for key, value in slots.items() if value not in ('', None)}}


def ref(path, care='x'):
    return {'type': 'reference', 'value': f'/h/{care}/0/{len(path.strip("/").split("/"))}{path}'}


def place(kind, item):
    return f'{BASE}/{item["layer"]}/{kind}/{item["id"]}'


def main():
    base = json.loads((ROOT / 'data/base.json').read_text())
    rpc('initialize')
    harness = base['harness']
    write([rec(NODE + '/agent/fable/plan', question='Show the harness as a base: projects as buildings, hands as units, tasks as a weft',
               steps='Seed projects, tasks, skills, memories and hands; keep counts as cells; serve the command surface',
               status='running')])

    records = [rec(BASE, kind='harness', **harness),
               rec(BASE + '/open', kind='layer', title='Surface', visible='teammates'),
               rec(BASE + '/sealed', kind='layer', title='Undercroft', visible='this node only'),
               rec(BASE + '/views', kind='cells', title='Counts'),
               rec(BASE + '/open/outposts', kind='folder', title='Outposts'),
               rec(BASE + '/sectors', kind='folder', title='Sectors')]
    for layer in ('open', 'sealed'):
        for folder, title in FOLDERS.items():
            records.append(rec(f'{BASE}/{layer}/{folder}', kind='folder', title=title))
    for sector in base['sectors']:
        records.append(rec(f'{BASE}/sectors/{sector["id"]}', title=sector['title'], plot=sector['plot']))
    for project in base['projects']:
        slots = {key: value for key, value in project.items() if key not in ('id', 'layer')}
        records.append(rec(place('projects', project), **slots))
    for skill in base['skills']:
        records.append(rec(place('skills', skill), **{k: v for k, v in skill.items() if k not in ('id', 'layer')}))
    for memory in base['memories']:
        records.append(rec(place('memories', memory), **{k: v for k, v in memory.items() if k not in ('id', 'layer')}))
    for outpost in base['outposts']:
        records.append(rec(f'{BASE}/open/outposts/{outpost["id"]}', **{k: v for k, v in outpost.items() if k != 'id'}))
    write(records)

    by_id = {task['id']: task for task in base['tasks']}
    records = []
    for task in base['tasks']:
        slots = {key: value for key, value in task.items() if key not in ('id', 'layer')}
        for need in task['after'].split():      # the weft's threads, as references the index can walk
            slots['needs/' + need] = ref(place('tasks', by_id[need]))
        records.append(rec(place('tasks', task), **slots))
    write(records)

    write([rec(f'{NODE}/agent/{agent["id"]}', **{k: v for k, v in agent.items() if k != 'id'}) for agent in base['agents']])

    wefts = {name: tool('read', path=NODE + '/weft/stdlib/' + name, care='x')['reference'] for name in ('by', 'count')}

    def cell(name, formula, source, **settings):
        return {'path': f'{BASE}/views/{name}', 'slots': {'sys/weft': {'type': 'reference', 'value': wefts[formula]},
                                                           'sys/tack': ref(source, 'y'), **settings}}
    write([cell('open_by_status', 'by', BASE + '/open/tasks', key='/status', op='count', into='/tasks'),
           cell('sealed_by_status', 'by', BASE + '/sealed/tasks', key='/status', op='count', into='/tasks'),
           cell('open_by_project', 'by', BASE + '/open/tasks', key='/project', op='count', into='/tasks'),
           cell('hands', 'by', NODE + '/agent', key='/status', op='count', into='/hands'),
           cell('memories', 'count', BASE + '/open/memories', into='/memories'),
           cell('skills', 'count', BASE + '/open/skills', into='/skills')])

    answers = tool('read', reads=[{'path': f'/x{BASE}/views/{name}'} for name in ('open_by_status', 'sealed_by_status', 'hands')])
    counts = {}
    for answer in answers['answers']:
        if 'error' in answer:
            raise RuntimeError(answer)
        counts[answer['path'].rsplit('/', 1)[-1]] = {
            child['path'].rsplit('/', 1)[-1]: next(value for key, value in child['properties'].items() if key not in ('/scale', '/value'))
            for child in answer.get('children', [])}
    done = write([{'path': NODE + '/agent/fable/scratch', 'action': 'cull'},
                  {'path': NODE + '/agent/fable/plan', 'action': 'poke', 'slots': {'status': 'seeded'}}])
    write([rec(NODE + '/agent/fable/seen', epoch=done['epoch'])])
    print(json.dumps({'epoch': done['epoch'], 'projects': len(base['projects']), 'tasks': len(base['tasks']),
                      'hands': len(base['agents']), 'cells': counts}, indent=1))


if __name__ == '__main__':
    main()
