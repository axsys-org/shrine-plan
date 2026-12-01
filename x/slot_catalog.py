#!/usr/bin/env python3
"""Validate reaver.slots/v2 and generate the shared Foil vocabulary."""
import argparse
import json
from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parent.parent
CATALOG = ROOT / 'slots/system.slots.json'


def load(path):
    def unique(pairs):
        out = {}
        for key, value in pairs:
            if key in out:
                raise ValueError(f'duplicate JSON member: {key}')
            out[key] = value
        return out
    doc = json.loads(path.read_text(), object_pairs_hook=unique)
    if not isinstance(doc, dict) or set(doc) != {'format', 'slots'} or doc['format'] != 'reaver.slots/v2':
        raise ValueError('expected reaver.slots/v2 with format and slots fields')
    if not isinstance(doc['slots'], list) or not doc['slots']:
        raise ValueError('slots must be a nonempty array')
    seen = set()
    for slot in doc['slots']:
        if not isinstance(slot, dict) or set(slot) != {'path', 'title', 'summary'}:
            raise ValueError(f'invalid slot fields: {slot}')
        key = slot['path']
        if not isinstance(key, str) or not re.fullmatch(r'/sys(?:/[a-z][a-z0-9_]*)+', key):
            raise ValueError(f'invalid canonical system slot path: {key}')
        if key in seen:
            raise ValueError(f'duplicate slot: {key}')
        seen.add(key)
        for field in ['title', 'summary']:
            if not isinstance(slot[field], str) or not slot[field].strip() or '\n' in slot[field] or '\r' in slot[field]:
                raise ValueError(f'{key}: {field} must be nonempty single-line text')
    for key in seen:
        if any(other.startswith(key + '/') for other in seen):
            raise ValueError(f'slot is also a namespace prefix: {key}')
    return sorted(doc['slots'], key=lambda slot: slot['path'])


def wrap_comment(indent, text, limit=72):
    prefix = indent + "' "
    width = limit - len(prefix.encode('utf-8'))
    words = text.split(' ')
    lines = []
    cur = ''
    for word in words:
        cand = word if not cur else cur + ' ' + word
        if cur and len(cand.encode('utf-8')) > width:
            lines.append(prefix + cur)
            cur = word
        else:
            cur = cand
    if cur:
        lines.append(prefix + cur)
    return lines


def declarations(slots, aliases=False, gutter=' '):
    lines = []
    prior = []
    for slot in slots:
        parts = slot['path'].split('/')[2:]
        shared = 0
        while shared < min(len(prior), len(parts) - 1) and prior[shared] == parts[shared]:
            shared += 1
        for depth in range(shared, len(parts)):
            lines.append(gutter + '  ' * depth + '+ ' + parts[depth])
        indent = gutter + '  ' * len(parts)
        if not aliases:
            lines.extend(wrap_comment(indent, slot['title']))
            lines.extend(wrap_comment(indent, slot['summary']))
        lines.extend([indent + '^ path', indent + ("'" + slot['path'])])
        prior = parts
    return '\n'.join(lines) + '\n'


def replace_generated(text, name, body):
    begin = "' BEGIN GENERATED " + name + "\n"
    end = "' END GENERATED " + name + "\n"
    if text.count(begin) != 1 or text.count(end) != 1:
        raise ValueError('expected exactly one generated section: ' + name)
    start = text.index(begin) + len(begin)
    finish = text.index(end)
    if finish > start and text[finish - 1] == ' ' and (finish - 1 == start or text[finish - 2] == '\n'):
        finish -= 1
    if finish < start:
        raise ValueError('reversed generated section: ' + name)
    return text[:start] + body + text[finish:]


def generated_file(module, name, body):
    return replace_generated((ROOT / 'src/foil' / (module + '.foil')).read_text(), name, body)


def outputs(slots):
    banner = (
        " ' Generated from slots/system.slots.json by x/slot_catalog.py;\n"
        " ' edit the catalog.\n"
    )
    system = "~~ next\n-* '/sys/types\n\n" + banner + declarations(slots)
    # Foil's transitive imports do not retain a direct import's at= prefix.
    # Emit the same catalog constants under a namespace instead of importing
    # sys/slots, whose bare form/res/etc. would shadow application types.
    facade = banner + ' + system_vocabulary\n'
    facade += declarations(slots, True, gutter='   ')
    facade += '''   + locate
     ' Dynamic families use the same fixed system authority.
     \\ suffix=path
     ^ path
     | row/weld[iota] suffix ['sys]
   + source_slot
     \\ name=iota
     ^ path
     | system_vocabulary/locate ['fs 'source name]
'''
    def cord(value):
        return '"' + value.replace('"', '""') + '"'

    def format_str_arg(value, indent, limit=72):
        lit = cord(value)
        if len((indent + lit).encode('utf-8')) <= limit:
            return [indent + lit]
        # Split into <= limit byte chunks wrapped in (str/cat_all [...])
        chunks = []
        cur = ''
        max_chunk = limit - len((indent + '    ""').encode('utf-8'))
        for word in value.split(' '):
            piece = word if not cur else ' ' + word
            if cur and len(cord(cur + piece).encode('utf-8')) > max_chunk:
                chunks.append(cur + ' ')
                cur = word
            else:
                cur = cur + piece
        if cur:
            chunks.append(cur)
        out = [indent + '| str/cat_all']
        for idx, ch in enumerate(chunks):
            open_b = '[' if idx == 0 else ' '
            close_b = ']' if idx == len(chunks) - 1 else ''
            out.append(indent + '  ' + open_b + cord(ch) + close_b)
        return out

    def format_entry(slot):
        head = "       | slot_documentation/entry '" + slot['path'] + ' ' + cord(slot['title'])
        if len(head.encode('utf-8')) <= 72:
            lines = [head]
        else:
            lines = [
                "       | slot_documentation/entry '" + slot['path'],
                '         ' + cord(slot['title']),
            ]
        lines.extend(format_str_arg(slot['summary'], '         '))
        return lines

    chunks = []
    cur_lines = []
    for slot in slots:
        entry_lines = format_entry(slot)
        if cur_lines and len(cur_lines) + len(entry_lines) > 34:
            chunks.append(cur_lines)
            cur_lines = []
        cur_lines.extend(entry_lines)
    if cur_lines:
        chunks.append(cur_lines)

    seed_lines = [
        banner.rstrip('\n'),
        ' + slot_documentation',
        '   + entry',
        '     \\ p=path title=str summary=str',
        '     ^ {* path str str}',
        '     (* p title summary)',
        '',
    ]
    for idx, ch_lines in enumerate(chunks):
        seed_lines.append(f'   + entries_{idx}')
        seed_lines.append('     ^ row[{* path str str}]')
        seed_lines.append('     *')
        seed_lines.extend(ch_lines)
        seed_lines.append('')
    seed_lines.append('   + entries')
    seed_lines.append('     ^ row[{* path str str}]')
    seed_lines.append('     = chunks=row[row[{* path str str}]]')
    refs = [f'slot_documentation/entries_{idx}' for idx in range(len(chunks))]
    row_lines = []
    cur_row = ''
    for ref in refs:
        cand = ref if not cur_row else cur_row + ' ' + ref
        if cur_row and len(('        ' + cand + ']').encode('utf-8')) > 72:
            row_lines.append(cur_row)
            cur_row = ref
        else:
            cur_row = cand
    if cur_row:
        row_lines.append(cur_row)
    for idx, rl in enumerate(row_lines):
        open_b = '[' if idx == 0 else ' '
        close_b = ']' if idx == len(row_lines) - 1 else ''
        seed_lines.append('       ' + open_b + rl + close_b)
    seed_lines.extend([
        '     | chunks.fold row[{* path str str}]/empty',
        '     \\ acc=_ chunk=_',
        '     | acc.weld chunk',
        '',
        '   + cards',
        '     ^ axal[myth]',
        '     = entries slot_documentation/entries',
        '       no_t    row[{* src=text want=text}]/empty',
        '     | entries.fold (axal/new[myth] ./none)',
        '     \\ out=_ {* name=_ title=_ summary=_}',
        '     = card=myth | myth/sing bond/lede (pails/t title)',
        '     | out.put name card.put(bond/help lore("" [summary] no_t))',
    ])
    seeds = '\n'.join(seed_lines) + '\n'
    return {ROOT / 'src/foil/sys/slots.foil': system,
            ROOT / 'src/foil/stdlib/base.foil': generated_file('stdlib/base', 'system_vocabulary', facade),
            ROOT / 'src/foil/stdlib/runtime/slot_documentation.foil': generated_file(
                'stdlib/runtime/slot_documentation', 'slot_documentation', seeds)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--check', action='store_true', help='validate catalog and reject stale generated Foil')
    args = parser.parse_args()
    try:
        slots = load(CATALOG)
        stale = []
        for path, text in outputs(slots).items():
            if args.check:
                if not path.exists() or path.read_text() != text:
                    stale.append(str(path.relative_to(ROOT)))
            else:
                path.write_text(text)
        if stale:
            raise ValueError('stale generated files: ' + ', '.join(stale) + '; run python3 x/slot_catalog.py')
    except (ValueError, TypeError, OSError) as error:
        print(error, file=sys.stderr)
        return 1
    print(f'{len(slots)} documented system slots; generated declarations ' + ('verified' if args.check else 'updated'))
    return 0


if __name__ == '__main__':
    sys.exit(main())
