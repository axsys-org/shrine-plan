"""Compare Linux heap page policies on the same installed Foil recipe and scroll positions."""
import argparse
import hashlib
import json
from math import ceil
import os
from pathlib import Path
import platform
import struct
import subprocess
from time import monotonic_ns, sleep


def child_stats(pid):
    proc = Path('/proc') / str(pid)
    # Split after the parenthesized executable name. Linux proc_pid_stat
    # fields 10/12 count faults, 14/15 are CPU ticks, and 24 is RSS in pages.
    stat = (proc / 'stat').read_text().rsplit(')', 1)[1].split()
    running, waiting, _ = (proc / 'schedstat').read_text().split()
    return dict(runningNs=int(running), runnableWaitNs=int(waiting), minorFaults=int(stat[7]),
                majorFaults=int(stat[9]), userTicks=int(stat[11]), kernelTicks=int(stat[12]), rssPages=int(stat[21]))


def read_trial(executable, huge, steps, pause_ms):
    env = dict(os.environ, PL_HEAP_HUGE=str(huge))
    child = subprocess.Popen([executable], stdin=subprocess.PIPE, stdout=subprocess.PIPE, env=env, bufsize=0)
    observations = []
    try:
        def read(n):
            data = bytearray()
            while len(data) < n:
                chunk = child.stdout.read(n - len(data))
                if not chunk:
                    raise ValueError('Local recipe closed before completing a message')
                data.extend(chunk)
            return data

        if read(37) != b'GPR1' + bytes.fromhex(executable.name) + b'\x01':
            raise ValueError('Executable does not serve the requested pin')
        for index in range(steps + 1):
            sleep(pause_ms / 1000)
            offset = 2400000 + index * 240
            request = struct.pack('<4I', 100000, 616, 240, offset)
            before = child_stats(child.pid)
            start = monotonic_ns()
            child.stdin.write(request)
            length, = struct.unpack('<I', read(4))
            header = monotonic_ns()
            if not 0 < length <= 8 << 20:
                raise ValueError(f'Invalid response size of {length} bytes')
            body = read(length)
            received = monotonic_ns()
            page = json.loads(body)
            decoded = monotonic_ns()
            after = child_stats(child.pid)
            if (page['count'], page['offset'], page['first'], len(page['rows'])) != (100000, offset, offset // 48 - 2, 9):
                raise ValueError(f'Incorrect fresh page for offset {offset}')
            observations.append(dict(offset=offset, firstUse=index == 0, headerNs=header-start, readNs=received-header,
                                     decodeNs=decoded-received, totalNs=decoded-start, bytes=length,
                                     pageSHA256=hashlib.sha256(body).hexdigest(), rssPages=after['rssPages'],
                                     **{k: after[k]-before[k] for k in before if k != 'rssPages'},
                                     rssChangePages=after['rssPages']-before['rssPages']))
        smaps = (Path('/proc') / str(child.pid) / 'smaps_rollup').read_text()
        huge_kib = int(next(line.split()[1] for line in smaps.splitlines() if line.startswith('AnonHugePages:')))
        return dict(PL_HEAP_HUGE=huge, finalAnonHugeKiB=huge_kib, samples=observations)
    finally:
        child.terminate()
        child.wait()
        child.stdin.close()
        child.stdout.close()


def summarize(trials):
    groups = {}
    for mode in (1, 0):
        samples = [sample for t in trials if t['PL_HEAP_HUGE'] == mode for sample in t['samples'][1:]]
        stats = {}
        for field in ('totalNs', 'headerNs', 'readNs', 'decodeNs', 'runningNs', 'runnableWaitNs', 'minorFaults'):
            values = sorted(sample[field] for sample in samples)
            stats[field] = {f'p{q}': values[ceil(len(values)*q/100)-1] for q in (50, 95, 99, 100)}
        groups[str(mode)] = dict(samples=len(samples), percentiles=stats)
    return groups


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('executable', type=Path, help='installed recipe bundle with the published pin as its filename')
    p.add_argument('report', type=Path)
    p.add_argument('--rounds', type=int, default=4, help='even number of paired policy trials')
    p.add_argument('--steps', type=int, default=128, help='fresh pages per process after first use')
    p.add_argument('--pause-ms', type=float, default=6)
    args = p.parse_args()
    if args.rounds < 2 or args.rounds % 2 or not 1 <= args.steps <= 9998 or args.pause_ms < 0:
        p.error('expected even positive rounds, 1–9998 steps and a nonnegative pause')
    executable = args.executable.resolve(strict=True)
    thp = Path('/sys/kernel/mm/transparent_hugepage')
    trials = []
    for i in range(args.rounds):
        for huge in ((1, 0) if i % 2 == 0 else (0, 1)):
            trials.append(read_trial(executable, huge, args.steps, args.pause_ms))
    reference = [s['pageSHA256'] for s in trials[0]['samples']]
    if any([s['pageSHA256'] for s in trial['samples']] != reference for trial in trials):
        raise ValueError('Heap policy trials returned different prepared page bytes')
    report = dict(recipePin=executable.name, executableSHA256=hashlib.sha256(executable.read_bytes()).hexdigest(),
                  kernel=platform.release(), pageBytes=os.sysconf('SC_PAGE_SIZE'), ticksPerSecond=os.sysconf('SC_CLK_TCK'),
                  transparentHugePages={name: (thp/name).read_text().strip() for name in ('enabled','defrag','hpage_pmd_size')},
                  steps=args.steps, pauseMs=args.pause_ms, rounds=args.rounds, summary=summarize(trials), trials=trials)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2) + '\n')
    print(json.dumps(report['summary'], indent=2))


if __name__ == '__main__':
    main()
