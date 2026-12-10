#!/usr/bin/env python3
"""Compressed Documents: bqd and bqz loads and saves against the lz4 CLI, per corpus file.

Generates the synthetic corpus with compress_bench (if a file is missing), copies the real samples
from dep/bqd-samples, then for each file runs compress_bench processes (bqd rows pinned to --cpu,
bqz rows pinned to --bqz-cpus) and the pinned lz4 CLI (size, in-memory speed, file-to-file wall
time), and checks that the CLI and bqz read each other's frames. The lz4 CLI comes from --lz4=PATH,
then BQ_LZ4_CLI; without one, the lz4 columns and CLI checks are skipped. See doc/bench.md.
"""

import argparse
import filecmp
import os
import re
import shutil
import statistics
import subprocess
import sys
import tempfile
import time

PROJECT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..'))
LZ4_FLAGS = ['-1', '-B7', '-BI', '-T1']
LOADS = ['doc-buffer', 'doc-path', 'view-buffer', 'view-path']
SAVES = ['bqd-save']
BQZ_LOADS = ['bqz-doc-buffer/1', 'bqz-doc-buffer/4', 'bqz-doc-path/1', 'bqz-doc-path/4',
             'bqz-view-buffer/1', 'bqz-view-buffer/8', 'bqz-view-path/1', 'bqz-view-path/8']
BQZ_SAVES = ['bqz-save/1', 'bqz-save/4']
BENCH_LINE = re.compile(r':\s*(\d+)\s*->\s*(\d+)\s*\(\s*[\d.]+\),\s*([\d.]+) MB/s,\s*([\d.]+) MB/s')


def lz4_cli(option, environ):
    return option or environ.get('BQ_LZ4_CLI') or None


def lz4_version(lz4):
    output = subprocess.run([lz4, '-V'], check=True, capture_output=True, text=True)
    return re.search(r'v[\d.]+', output.stdout + output.stderr).group(0)


def list_shapes(binary):
    output = subprocess.run([binary, '--list'], check=True, capture_output=True, text=True).stdout
    return [(fields[1], fields[2] == 'default') for fields in map(str.split, output.splitlines())]


def select_shapes(shapes, selection):
    if not selection:
        return [name for name, in_default in shapes if in_default]
    wanted = selection.split(',')
    return [name for name, _ in shapes if 'all' in wanted or name in wanted]


def corpus_files(args, binary):
    os.makedirs(args.corpus, exist_ok=True)
    files = []
    missing = []
    for name in select_shapes(list_shapes(binary), args.shape):
        path = os.path.join(args.corpus, name + '.bqd')
        if not os.path.exists(path):
            missing.append(name)
        files.append(path)
    if missing:
        subprocess.run([binary, f'--generate={args.corpus}', f'--shape={",".join(missing)}'],
                       check=True, stdout=subprocess.DEVNULL)
    if args.samples_dir and os.path.isdir(args.samples_dir) and not args.no_samples:
        target = os.path.join(args.corpus, 'samples')
        os.makedirs(target, exist_ok=True)
        for name in sorted(os.listdir(args.samples_dir)):
            if name.endswith('.bqd'):
                path = os.path.join(target, name)
                shutil.copyfile(os.path.join(args.samples_dir, name), path)
                files.append(path)
    return files


def pinned(cpus):
    if cpus is None or not hasattr(os, 'sched_setaffinity'):
        return None
    return lambda: os.sched_setaffinity(0, {cpus} if isinstance(cpus, int) else set(cpus))


def cpu_list(text):
    return [int(cpu) for cpu in text.split(',')]


def wall_seconds(command, repeat, cpu):
    times = []
    for _ in range(repeat):
        start = time.perf_counter()
        subprocess.run(command, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       preexec_fn=pinned(cpu))
        times.append(time.perf_counter() - start)
    return statistics.median(times)


def lz4_measure(lz4, path, args):
    packed = path + '.lz4'
    subprocess.run([lz4, *LZ4_FLAGS, '-f', '-q', path, packed], check=True,
                   stderr=subprocess.DEVNULL)
    result = {'lz4-bytes': os.path.getsize(packed)}
    result['cli-comp'] = wall_seconds([lz4, *LZ4_FLAGS, '-f', '-q', path, packed], args.repeat,
                                      args.cpu)
    result['cli-dec'] = wall_seconds([lz4, '-d', '-f', '-q', packed, os.devnull], args.repeat,
                                     args.cpu)
    bench = subprocess.run([lz4, f'-b{LZ4_FLAGS[0][1:]}', *LZ4_FLAGS[1:], f'-i{args.lz4_seconds}',
                            path], check=True, capture_output=True, text=True,
                           preexec_fn=pinned(args.cpu))
    matches = BENCH_LINE.findall((bench.stdout + bench.stderr).replace('\r', '\n'))
    if matches:
        _, _, comp, dec = matches[-1]
        result['mem-comp'] = float(comp)
        result['mem-dec'] = float(dec)
    os.remove(packed)
    return result


def load_measure(binary, path, args, rows, cpus):
    rounds = {}
    info = {}
    for _ in range(args.repeat):
        command = [binary, f'--rows={rows}', f'--executor={args.executor}',
                   f'--samples={args.samples}', f'--seconds={args.seconds}',
                   f'--warmup={args.warmup}', path]
        output = subprocess.run(command, check=True, capture_output=True, text=True,
                                preexec_fn=pinned(cpus)).stdout
        for fields in map(str.split, output.splitlines()):
            if fields[0] == 'file':
                info.update({'bytes': int(fields[3]), 'entries': int(fields[5])})
            elif fields[0] == 'bqz':
                info.update({'bqz-bytes': int(fields[3]), 'bqz-file': fields[5]})
            elif fields[0] in ('load', 'save') and fields[3] != 'failed':
                rounds.setdefault(fields[2], []).append(float(fields[3]))
    info.update({op: statistics.median(values) for op, values in rounds.items()})
    return info


def cli_checks(binary, lz4, path, bqz_file):
    """lz4 -d of the bqz file gives the bqd file; bqz reads CLI frames (defaults, and -BD)."""
    failed = []
    with tempfile.TemporaryDirectory() as folder:
        decoded = os.path.join(folder, 'decoded.bqd')
        subprocess.run([lz4, '-d', '-f', '-q', bqz_file, decoded], check=True)
        if not filecmp.cmp(decoded, path, shallow=False):
            failed.append('lz4-d')
        for label, flags in (('default', []), ('BD', ['-BD'])):
            frame = os.path.join(folder, f'cli-{label}.bqz')
            subprocess.run([lz4, *flags, '-f', '-q', path, frame], check=True)
            if subprocess.run([binary, f'--check={frame}', path], stdout=subprocess.DEVNULL,
                              stderr=subprocess.DEVNULL).returncode != 0:
                failed.append(label)
    return 'ok' if not failed else 'FAIL:' + '+'.join(failed)


def microseconds(ns):
    return f'{ns / 1e3:10.1f}' if ns is not None else f'{"-":>10}'


def gbps(size, ns):
    return f'{size / ns:7.2f}' if ns else f'{"-":>7}'


def short(op):
    return op.removeprefix('bqz-').replace('buffer', 'buf')


def print_bqz(results, title):
    """Size and speed of bqz per file; load speeds in GB/s of raw (bqd) bytes."""
    print(f'# bqz ({title}): size against lz4 {" ".join(LZ4_FLAGS)}; loads in GB/s of bqd bytes; '
          'save target = bqz-save/1 / (bqd-save + lz4 level 1 in memory), at most about 2')
    print(f'{"file":24} {"bqz bytes":>11} {"vs lz4":>7} '
          + ' '.join(f'{short(op):>13}' for op in BQZ_LOADS)
          + f' {"bqd save":>10} {"save/1":>10} {"save/4":>10} {"target":>6} {"cli":>6}')
    print(f'{"":24} {"":>11} {"%":>7} ' + ' '.join(f'{"GB/s":>13}' for _ in BQZ_LOADS)
          + f' {"us":>10} {"us":>10} {"us":>10} {"":>6}')
    totals = {}
    for name, loads, packed, checked in results:
        lz4_ns = (loads['bytes'] / packed['mem-comp'] * 1e3
                  if packed and packed.get('mem-comp') else None)
        vs_lz4 = (f'{(loads.get("bqz-bytes", 0) / packed["lz4-bytes"] - 1) * 100:7.2f}' if packed
                  else f'{"-":>7}')
        target = (loads['bqz-save/1'] / (loads['bqd-save'] + lz4_ns)
                  if lz4_ns and loads.get('bqz-save/1') and loads.get('bqd-save') else None)
        print(f'{name:24} {loads.get("bqz-bytes", 0):11} {vs_lz4} '
              + ' '.join(f'{gbps(loads["bytes"], loads.get(op)):>13}' for op in BQZ_LOADS)
              + f' {microseconds(loads.get("bqd-save"))} {microseconds(loads.get("bqz-save/1"))}'
              f' {microseconds(loads.get("bqz-save/4"))}'
              f' {"-" if target is None else f"{target:.2f}":>6} {checked:>6}')
        group = 'samples total' if name.startswith('samples') else 'synthetic total'
        for key in (group, 'all total'):
            total = totals.setdefault(key, {'bytes': 0, 'bqz-bytes': 0, 'lz4-bytes': 0})
            total['bytes'] += loads['bytes']
            total['bqz-bytes'] += loads.get('bqz-bytes', 0)
            total['lz4-bytes'] += packed['lz4-bytes'] if packed else 0
            for op in BQZ_LOADS + BQZ_SAVES + SAVES + ['doc-buffer', 'view-buffer']:
                total[op] = total.get(op, 0) + (loads.get(op) or 0)
            total['lz4-comp'] = total.get('lz4-comp', 0) + (lz4_ns or 0)
    for key, total in totals.items():
        target = (f'{total["bqz-save/1"] / (total["bqd-save"] + total["lz4-comp"]):6.2f}'
                  if total['lz4-comp'] else f'{"-":>6}')
        vs_lz4 = (f'{(total["bqz-bytes"] / total["lz4-bytes"] - 1) * 100:7.2f}'
                  if total['lz4-bytes'] else f'{"-":>7}')
        print(f'{key:24} {total["bqz-bytes"]:11} {vs_lz4} '
              + ' '.join(f'{gbps(total["bytes"], total[op]):>13}' for op in BQZ_LOADS)
              + f' {microseconds(total["bqd-save"])} {microseconds(total["bqz-save/1"])}'
              f' {microseconds(total["bqz-save/4"])} {target}')
        print(f'{"":24} bqd doc-buffer {gbps(total["bytes"], total["doc-buffer"])} GB/s, '
              f'view-buffer {gbps(total["bytes"], total["view-buffer"])} GB/s')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary', help='path to compress_bench (or compress_bench.exe)')
    parser.add_argument('--corpus', default=os.path.join(tempfile.gettempdir(),
                                                         'barraquito-compress-corpus'),
                        help='corpus folder on a local file system (default: %(default)s)')
    parser.add_argument('--samples-dir', default=os.path.join(PROJECT, 'dep', 'bqd-samples'),
                        help='real sample Documents (*.bqd), copied into the corpus')
    parser.add_argument('--no-samples', action='store_true')
    parser.add_argument('--shape',
                        help='comma list of shape names, or all (default: the default shapes)')
    parser.add_argument('--lz4', help='lz4 CLI (default: the BQ_LZ4_CLI environment variable)')
    parser.add_argument('--lz4-seconds', type=int, default=1,
                        help='lz4 -i: seconds per in-memory bench')
    parser.add_argument('--samples', type=int, default=3)
    parser.add_argument('--seconds', type=float, default=0.1)
    parser.add_argument('--warmup', type=float, default=0.5)
    parser.add_argument('--repeat', type=int, default=3, help='rounds of each process (median)')
    parser.add_argument('--cpu', type=int, help='pin each bqd process to this CPU (Linux)')
    parser.add_argument('--bqz-cpus', type=cpu_list,
                        help='pin each bqz process to these CPUs, comma list (Linux)')
    parser.add_argument('--executor', choices=['pool', 'none'], default='pool',
                        help='bqz helper threads: a bq::thread_pool or none (own threads per call)')
    parser.add_argument('--no-bqz', action='store_true', help='skip the bqz rows and checks')
    args = parser.parse_args()

    lz4 = lz4_cli(args.lz4, os.environ)
    if lz4 and not os.path.exists(lz4):
        sys.exit(f'lz4 CLI not found at {lz4}')
    started = time.monotonic()
    if lz4:
        print(f'# lz4 {lz4_version(lz4)} {" ".join(LZ4_FLAGS)}; corpus {args.corpus}')
    else:
        print(f'# no lz4 CLI (--lz4=PATH or BQ_LZ4_CLI): lz4 columns and CLI checks skipped; '
              f'corpus {args.corpus}')
    print(f'{"file":24} {"bqd bytes":>11} {"entries":>8} {"lz4 bytes":>11} {"ratio":>7} '
          f'{"comp MB/s":>9} {"dec MB/s":>9} {"cli comp":>10} {"cli dec":>10} '
          + ' '.join(f'{op:>11}' for op in LOADS + SAVES))
    print(f'{"":24} {"":>11} {"":>8} {"":>11} {"":>7} {"(mem)":>9} {"(mem)":>9} '
          f'{"us":>10} {"us":>10} ' + ' '.join(f'{"us":>11}' for _ in LOADS + SAVES))
    results = []
    for path in corpus_files(args, args.binary):
        loads = load_measure(args.binary, path, args, 'bqd', args.cpu)
        packed = lz4_measure(lz4, path, args) if lz4 else None
        name = os.path.relpath(path, args.corpus).removesuffix('.bqd')
        if packed:
            lz4_columns = (f'{packed["lz4-bytes"]:11} {loads["bytes"] / packed["lz4-bytes"]:7.3f} '
                           f'{packed.get("mem-comp", 0):9.1f} {packed.get("mem-dec", 0):9.1f} '
                           f'{microseconds(packed["cli-comp"] * 1e9)} '
                           f'{microseconds(packed["cli-dec"] * 1e9)}')
        else:
            lz4_columns = (f'{"-":>11} {"-":>7} {"-":>9} {"-":>9} {microseconds(None)} '
                           f'{microseconds(None)}')
        print(f'{name:24} {loads["bytes"]:11} {loads["entries"]:8} {lz4_columns} '
              + ' '.join(f' {microseconds(loads.get(op))}' for op in LOADS + SAVES), flush=True)
        if not args.no_bqz:
            loads.update(load_measure(args.binary, path, args, 'bqz', args.bqz_cpus))
            checked = cli_checks(args.binary, lz4, path, loads['bqz-file']) if lz4 else '-'
            results.append((name, loads, packed, checked))
    if results:
        print_bqz(results, f'--executor={args.executor}')
    print(f'# {time.monotonic() - started:.0f} s')


if __name__ == '__main__':
    main()
