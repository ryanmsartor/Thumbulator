#!/usr/bin/env python3
# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare production CPU time across Thumbulator and Tetracheilostoma."""
import argparse
import csv
import math
import os
import signal
import statistics
import subprocess
import sys
from pathlib import Path


BACKENDS = ('Interpreter', 'JIT', 'Tetracheilostoma')
# See docs/GAME_COMPATIBILITY.md for out-of-scope entries.
EXCLUDED_GAME_DIRECTORIES = frozenset({'a_reboot', 'osmods', 'thumbweb', 'tinysh'})
TETRACHEILOSTOMA_EXCLUDED_GAME_DIRECTORIES = frozenset({'thumbcommander'})


def run(executable, system, game, backend, warmup_frames, frames, timeout):
    try:
        process = subprocess.Popen([str(executable), str(system), str(game), backend,
                                    str(warmup_frames), str(frames)],
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                   text=True, start_new_session=True)
        try:
            stdout, stderr = process.communicate(timeout=timeout)
        except BaseException:
            # Give the harness a chance to stop its worker and remove staged files.
            if process.poll() is None:
                try:
                    process.terminate()
                except ProcessLookupError:
                    pass
            try:
                process.communicate(timeout=3)
            except subprocess.TimeoutExpired:
                try:
                    os.killpg(process.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                process.communicate()
            raise
        if process.returncode:
            return None, (stderr.strip() or f'exit {process.returncode}')[-300:]
        elapsed = int(stdout.strip())
        if elapsed <= 0:
            raise ValueError('nonpositive CPU time')
        return elapsed / 1e9, ''
    except subprocess.TimeoutExpired:
        return None, f'timed out after {timeout:g}s'
    except (OSError, ValueError) as error:
        return None, str(error)


def reduction(reference, candidate):
    if reference is None or candidate is None:
        return None
    return (reference - candidate) / reference * 100


def number(value, digits):
    return '' if value is None else f'{value:.{digits}f}'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('benchmark', type=Path, help='built thumbulator_cpu_benchmark executable')
    parser.add_argument('system', type=Path, help='thumby-code-editor system directory')
    parser.add_argument('corpus', type=Path, help='TinyCircuits-Thumby-Games root')
    parser.add_argument('--tetra-benchmark', type=Path, required=True,
                        help='built tetracheilostoma_frame_benchmark executable')
    parser.add_argument('--warmup-frames', type=int, default=300)
    parser.add_argument('--frames', type=int, default=1200)
    parser.add_argument('--timeout', type=float, default=120)
    args = parser.parse_args()
    if (args.warmup_frames < 0 or args.warmup_frames > 10000000 or args.frames <= 0 or
        args.frames > 10000000 or not math.isfinite(args.timeout) or args.timeout <= 0 or
        not args.corpus.is_dir() or not args.system.is_dir()):
        parser.error('warmup must be 0..10000000, frames 1..10000000, timeout positive, and both directories must exist')
    executable, tetra, system = args.benchmark.resolve(), args.tetra_benchmark.resolve(), args.system.resolve()
    if not all(path.is_file() and os.access(path, os.X_OK) for path in (executable, tetra)):
        parser.error('both benchmark executables must exist and be executable')
    writer = csv.writer(sys.stdout)
    writer.writerow(['game', 'interpreter_cpu_seconds', 'jit_cpu_seconds', 'tetra_cpu_seconds',
                     'jit_cpu_reduction_percent', 'tetra_cpu_reduction_percent', 'tetra_vs_jit_cpu_reduction_percent',
                     'interpreter_status', 'jit_status', 'tetra_status'])
    jit_reductions, tetra_reductions, tetra_jit_reductions = [], [], []
    directories = sorted((p for p in args.corpus.iterdir()
                          if p.is_dir() and p.name.casefold() not in EXCLUDED_GAME_DIRECTORIES),
                         key=lambda p: p.name.casefold())
    for index, directory in enumerate(directories):
        python_files = [p for p in directory.iterdir() if p.is_file() and p.suffix.lower() == '.py']
        candidates = [p for p in python_files if p.stem.casefold() == directory.name.casefold()]
        if not candidates and len(python_files) == 1:
            candidates = python_files
        if len(candidates) != 1:
            writer.writerow([directory.name, '', '', '', '', '', '', 'no unique matching entry point', '', ''])
            sys.stdout.flush()
            continue
        results = {}
        if directory.name.casefold() in TETRACHEILOSTOMA_EXCLUDED_GAME_DIRECTORIES:
            results['Tetracheilostoma'] = (None, 'out of scope')
        shift = index % len(BACKENDS)
        order = BACKENDS[shift:] + BACKENDS[:shift]
        for backend in order:
            if backend in results:
                continue
            results[backend] = run(tetra if backend == 'Tetracheilostoma' else executable,
                                   system, candidates[0].resolve(), backend,
                                   args.warmup_frames, args.frames, args.timeout)
        interpreter, ie = results['Interpreter']
        jit, je = results['JIT']
        native, ne = results['Tetracheilostoma']
        jit_percent, tetra_percent = reduction(interpreter, jit), reduction(interpreter, native)
        tetra_jit_percent = reduction(jit, native)
        if jit_percent is not None: jit_reductions.append(jit_percent)
        if tetra_percent is not None: tetra_reductions.append(tetra_percent)
        if tetra_jit_percent is not None: tetra_jit_reductions.append(tetra_jit_percent)
        writer.writerow([directory.name, number(interpreter, 6), number(jit, 6), number(native, 6),
                         number(jit_percent, 3), number(tetra_percent, 3),
                         number(tetra_jit_percent, 3),
                         ie or 'ok', je or 'ok', ne or 'ok'])
        sys.stdout.flush()
    writer.writerow(['ARITHMETIC MEAN', '', '', '',
                     number(statistics.mean(jit_reductions), 3) if jit_reductions else '',
                     number(statistics.mean(tetra_reductions), 3) if tetra_reductions else '',
                     number(statistics.mean(tetra_jit_reductions), 3) if tetra_jit_reductions else '',
                     f'{len(directories)} directories', f'{len(jit_reductions)} interpreter/jit pairs',
                     f'{len(tetra_reductions)} interpreter/tetra, {len(tetra_jit_reductions)} jit/tetra pairs'])
    return 0 if jit_reductions or tetra_reductions or tetra_jit_reductions else 1


if __name__ == '__main__':
    raise SystemExit(main())
