#!/usr/bin/env python3
# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later
"""Benchmark each game directory's matching entry point with both CPU backends."""
import argparse
import csv
import statistics
import subprocess
import sys
from pathlib import Path


# A_Reboot intentionally attempts to reboot the physical Thumby.
EXCLUDED_GAME_DIRECTORIES = frozenset({'a_reboot'})


def run(executable, system, game, backend, warmup_frames, frames, timeout):
    try:
        result = subprocess.run([str(executable), str(system), str(game), backend,
                                 str(warmup_frames), str(frames)],
                                capture_output=True, text=True, timeout=timeout)
        if result.returncode:
            return None, (result.stderr.strip() or f'exit {result.returncode}')[-300:]
        elapsed = int(result.stdout.strip())
        if elapsed <= 0:
            raise ValueError('nonpositive time')
        return elapsed / 1e9, ''
    except (subprocess.TimeoutExpired, OSError, ValueError) as error:
        return None, str(error)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('benchmark', type=Path, help='built thumbulator_frame_benchmark executable')
    parser.add_argument('system', type=Path, help='thumby-code-editor system directory')
    parser.add_argument('corpus', type=Path, help='TinyCircuits-Thumby-Games root')
    parser.add_argument('--warmup-frames', type=int, default=300)
    parser.add_argument('--frames', type=int, default=1200)
    parser.add_argument('--timeout', type=float, default=120)
    args = parser.parse_args()
    if args.warmup_frames < 0 or args.frames <= 0 or args.timeout <= 0 or not args.corpus.is_dir():
        parser.error('warmup frames must be nonnegative, frames and timeout positive, and corpus a directory')
    executable, system = args.benchmark.resolve(), args.system.resolve()
    writer = csv.writer(sys.stdout)
    writer.writerow(['game', 'interpreter_seconds', 'jit_seconds', 'jit_faster_percent', 'status'])
    percentages = []
    directories = sorted((p for p in args.corpus.iterdir()
                          if p.is_dir() and p.name.casefold() not in EXCLUDED_GAME_DIRECTORIES),
                         key=lambda p: p.name.casefold())
    for index, directory in enumerate(directories):
        python_files = [p for p in directory.iterdir() if p.is_file() and p.suffix.lower() == '.py']
        candidates = [p for p in python_files if p.stem.casefold() == directory.name.casefold()]
        if not candidates and len(python_files) == 1:
            candidates = python_files
        if len(candidates) != 1:
            writer.writerow([directory.name, '', '', '', 'no unique matching entry point'])
            continue
        results = {}
        order = ['Interpreter', 'JIT (experimental)']
        if index % 2: order.reverse()
        for backend in order:
            results[backend] = run(executable, system, candidates[0].resolve(), backend,
                                   args.warmup_frames, args.frames, args.timeout)
        interpreter, ie = results['Interpreter']; jit, je = results['JIT (experimental)']
        if interpreter is None or jit is None:
            writer.writerow([directory.name, interpreter if interpreter is not None else '', jit if jit is not None else '', '', f'interpreter: {ie}; jit: {je}'])
        else:
            percent = (interpreter - jit) / interpreter * 100
            percentages.append(percent)
            writer.writerow([directory.name, f'{interpreter:.6f}', f'{jit:.6f}', f'{percent:.3f}', 'ok'])
        sys.stdout.flush()
    writer.writerow(['ARITHMETIC MEAN', '', '', f'{statistics.mean(percentages):.3f}' if percentages else '', f'{len(percentages)} successful pairs / {len(directories)} directories'])
    return 0 if percentages else 1

if __name__ == '__main__':
    raise SystemExit(main())
