#!/usr/bin/env python3
# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later
"""Compare scripted, audio-sliced game traces using both time schedulers."""

import argparse
import filecmp
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('executable', type=Path)
    parser.add_argument('bootrom', type=Path)
    parser.add_argument('firmware', type=Path)
    parser.add_argument('font', type=Path)
    parser.add_argument('games', type=Path, nargs='+')
    parser.add_argument('--jit', action='store_true', help='enable the JIT backend for both traces')
    parser.add_argument('--timeout', type=float, default=180)
    args = parser.parse_args()
    modes = ('GENERIC_JIT', 'GENERIC_BUDGET_JIT') if args.jit else ('GENERIC_REF', 'GENERIC_BUDGET')
    failures = 0
    with tempfile.TemporaryDirectory(prefix='thumbulator-timed-') as directory:
        for game in args.games:
            checkpoints = []
            for mode in modes:
                path = Path(directory) / (mode + '.bin')
                environment = os.environ.copy()
                environment['THUMBULATOR_TIMED_CHECKPOINTS'] = str(path)
                try:
                    result = subprocess.run([str(args.executable), str(args.bootrom), str(args.firmware),
                                             str(game), str(args.font), mode], env=environment,
                                            capture_output=True, text=True, timeout=args.timeout)
                except (OSError, subprocess.TimeoutExpired) as error:
                    print(f'{game.name} {mode}: {error}', file=sys.stderr, flush=True)
                    failures += 1
                    break
                print(f'{game.name} {mode}: {result.stderr.strip()}', flush=True)
                if result.returncode == 77 and args.jit:
                    print(f'{game.name}: JIT backend unavailable', file=sys.stderr, flush=True)
                    return 77
                if result.returncode != 0:
                    print(f'{game.name} {mode}: exit {result.returncode}', file=sys.stderr, flush=True)
                    failures += 1
                    break
                if not path.is_file() or path.stat().st_size == 0:
                    print(f'{game.name} {mode}: no checkpoints produced', file=sys.stderr, flush=True)
                    failures += 1
                    break
                checkpoints.append(path)
            else:
                if not filecmp.cmp(checkpoints[0], checkpoints[1], shallow=False):
                    print(f'{game.name}: machine state or audio differs', file=sys.stderr, flush=True)
                    failures += 1
                else:
                    print(f'{game.name}: machine state and audio match', flush=True)
    return 1 if failures else 0


if __name__ == '__main__':
    raise SystemExit(main())
