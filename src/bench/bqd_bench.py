#!/usr/bin/env python3
"""Run bqd_bench with one process per (row, shape), one process at a time, and merge the output.

In one process a row's result depends on the rows before it (allocator state), and parallel
processes compete for cores, cache and memory bandwidth. See doc/bench.md.
"""

import argparse
import fnmatch
import os
import statistics
import subprocess
import sys
import time

PRESETS = {
    'default': {'shapes': ['default'], 'rows': ['*']},
    'all': {'shapes': ['all'], 'rows': ['*']},
    'pmr-gate': {'shapes': ['wide-64Ki', 'records-16Ki', 'tree-8^6', 'chain-60'],
                 'rows': ['*pmr*']},
    'small': {'shapes': ['small'], 'rows': ['*']},
    'many': {'shapes': ['many'], 'rows': ['*']},
    'large': {'shapes': ['large'], 'rows': ['*'], 'samples': 5, 'seconds': 0.3},
}

FLOOR = 'memcpy'


def list_binary(binary):
    output = subprocess.run([binary, '--list'], check=True, capture_output=True, text=True).stdout
    shapes, rows = [], []
    for line in output.splitlines():
        kind, name, *rest = line.split()
        if kind == 'shape':
            shapes.append((name, rest[0], rest[1] == 'default'))
        elif kind == 'row':
            rows.append(name)
    return shapes, rows


def select_shapes(shapes, selectors):
    chosen = []
    for name, family, in_default in shapes:
        if (name in selectors or 'all' in selectors
                or (in_default and ('default' in selectors or family in selectors))):
            chosen.append(name)
    return chosen


def select_rows(rows, patterns):
    return [row for row in rows if any(fnmatch.fnmatchcase(row, p) for p in patterns)]


def pin_this_process(cpu):
    """Windows: child processes inherit the affinity of this process."""
    if sys.platform != 'win32':
        sys.exit('--cpu is not supported on this platform')
    import ctypes
    kernel32 = ctypes.WinDLL('kernel32', use_last_error=True)
    kernel32.GetCurrentProcess.restype = ctypes.c_void_p
    kernel32.SetProcessAffinityMask.argtypes = [ctypes.c_void_p, ctypes.c_size_t]
    if not kernel32.SetProcessAffinityMask(kernel32.GetCurrentProcess(), 1 << cpu):
        sys.exit(f'--cpu={cpu}: SetProcessAffinityMask failed ({ctypes.get_last_error()})')


def run_one(binary, shape, row, timing, cpu, entries):
    command = [binary, f'--shape={shape}', f'--format={row}', *timing]
    if row != FLOOR:
        command.append('--no-floor')
    pin = None
    if cpu is not None and hasattr(os, 'sched_setaffinity'):
        pin = lambda: os.sched_setaffinity(0, {cpu})
    result = subprocess.run(command, capture_output=True, text=True, preexec_fn=pin)
    if result.returncode != 0:
        sys.exit(f'bqd_bench failed: {" ".join(command)}\n{result.stderr}')
    lines = []
    for line in result.stdout.splitlines():
        fields = line.split()
        if line.startswith('# '):
            entries[shape] = int(fields[2])
            continue
        if line.startswith('shape ') or len(fields) < 6:
            continue
        lines.append(fields)
    return lines


def parse_result(fields):
    """shape family format op bytes ns/doc [ns/entry GiB/s ratio] [note...]"""
    shape, family, row, op, size = fields[:5]
    ns = None if fields[5] == 'failed' else float(fields[5])
    note = ' '.join(fields[6:] if ns is None else fields[9:])
    return (shape, family, row, op, int(size)), ns, note


def binary_name(args):
    return os.path.basename(args.binary)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary', help='path to bqd_bench (or bqd_bench.exe)')
    parser.add_argument('--preset', choices=sorted(PRESETS), default='default')
    parser.add_argument('--shape', help='comma list: names, families, default or all')
    parser.add_argument('--format', help='comma list of row names or patterns (fnmatch)')
    parser.add_argument('--samples', type=int)
    parser.add_argument('--seconds', type=float)
    parser.add_argument('--warmup', type=float, help='untimed seconds before the samples')
    parser.add_argument('--quick', action='store_true')
    parser.add_argument('--repeat', type=int, default=3,
                        help='rounds: run each process N times (default 3); report the median and the spread')
    parser.add_argument('--cpu', type=int, help='pin each process to this CPU')
    parser.add_argument('--raw', help='append every single result to this file')
    args = parser.parse_args()

    if args.cpu is not None and not hasattr(os, 'sched_setaffinity'):
        pin_this_process(args.cpu)
    preset = PRESETS[args.preset]
    shapes, rows = list_binary(args.binary)
    shape_names = select_shapes(shapes, args.shape.split(',') if args.shape else preset['shapes'])
    row_patterns = args.format.split(',') if args.format else preset['rows']
    row_names = select_rows(rows, row_patterns)
    if not shape_names:
        sys.exit(f'no shape of {binary_name(args)} matches the selection')
    if not row_names:
        sys.exit(f'no row of {binary_name(args)} matches {",".join(row_patterns)}')
    if FLOOR not in row_names:
        row_names.insert(0, FLOOR)

    if not args.quick:
        args.samples = args.samples or preset.get('samples')
        args.seconds = args.seconds or preset.get('seconds')
    timing = []
    if args.quick:
        timing.append('--quick')
    if args.samples:
        timing.append(f'--samples={args.samples}')
    if args.seconds:
        timing.append(f'--seconds={args.seconds}')
    if args.warmup is not None:
        timing.append(f'--warmup={args.warmup}')

    results = {}
    entries = {}
    started = time.monotonic()
    raw = open(args.raw, 'a') if args.raw else None
    for round_index in range(args.repeat):
        for shape in shape_names:
            for row in row_names:
                for fields in run_one(args.binary, shape, row, timing, args.cpu, entries):
                    key, ns, note = parse_result(fields)
                    entry = results.setdefault(key, {'ns': [], 'note': note})
                    if ns is not None:
                        entry['ns'].append(ns)
                    if raw:
                        raw.write(f'{round_index} {" ".join(key[:4])} {ns}\n')
    if raw:
        raw.close()
    elapsed = time.monotonic() - started

    floors = {}
    for (shape, _, row, op, _), entry in results.items():
        if row == FLOOR and entry['ns']:
            floors[(shape, op)] = statistics.median(entry['ns'])

    print(f'{"shape":13} {"family":6} {"format":17} {"op":4} {"bytes":>10}  {"ns/doc":>14} {"ns/entry":>10} '
          f'{"x memcpy":>9} {"spread":>7}')
    for (shape, family, row, op, size), entry in results.items():
        values = entry['ns']
        if not values:
            print(f'{shape:13} {family:6} {row:17} {op:4} {size:10}  {"failed":>14}  {entry["note"]}')
            continue
        ns = statistics.median(values)
        per_entry = ns / entries[shape] if entries.get(shape) else 0
        floor = floors.get((shape, op))
        ratio = f'{ns / floor:9.1f}' if floor else f'{"-":>9}'
        spread = f'{(max(values) - min(values)) / ns * 100:6.1f}%' if len(values) > 1 else f'{"-":>7}'
        print(f'{shape:13} {family:6} {row:17} {op:4} {size:10}  {ns:14.0f} {per_entry:10.2f} {ratio} {spread}  '
              f'{entry["note"]}'.rstrip())
    print(f'# {len(shape_names)} shapes, {len(row_names)} rows, {args.repeat} rounds, '
          f'{elapsed:.0f} s')


if __name__ == '__main__':
    main()
