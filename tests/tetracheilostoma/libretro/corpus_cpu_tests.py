#!/usr/bin/env python3
# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later
"""Ensure the corpus benchmark measures the live worker's CPU time."""
import subprocess
import sys
import tempfile
import time
from pathlib import Path


def main():
    benchmark, system = map(Path, sys.argv[1:3])
    with tempfile.TemporaryDirectory() as temp:
        root = Path(temp)
        idle = root / 'idle.py'
        busy = root / 'busy.py'
        idle.write_text("import thumby\nprint('game output')\nwhile True: thumby.display.update()\n")
        busy.write_text('import thumby, time\nwhile True:\n'
                        '    start = time.ticks_us()\n'
                        '    while time.ticks_diff(time.ticks_us(), start) < 8000: pass\n'
                        '    thumby.display.update()\n')

        def measure(path):
            output = subprocess.run([str(benchmark), str(system), str(path), 'Tetracheilostoma', '10', '60'],
                                    check=True, capture_output=True, text=True, timeout=15)
            return int(output.stdout.strip())

        idle_cpu = measure(idle)
        busy_cpu = measure(busy)
        if idle_cpu <= 0 or busy_cpu <= max(idle_cpu * 3, 30000000):
            raise AssertionError(f'worker CPU not reflected in timing: idle={idle_cpu}, busy={busy_cpu}')
        existing = set(Path('/tmp').glob('thumbulator-game-*'))
        process = subprocess.Popen([str(benchmark), str(system), str(idle), 'Tetracheilostoma', '0', '1200'],
                                   stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
        staged = set()
        deadline = time.monotonic() + 5
        while not staged and process.poll() is None and time.monotonic() < deadline:
            staged = set(Path('/tmp').glob(f'thumbulator-game-{process.pid}-*')) - existing
            time.sleep(0.01)
        try:
            if not staged:
                raise AssertionError('worker staging directory was not created')
            process.terminate()
            process.communicate(timeout=5)
            if process.returncode == 0 or any(path.exists() for path in staged):
                raise AssertionError('interrupted benchmark did not clean up its worker files')
        finally:
            if process.poll() is None:
                process.kill()
                process.communicate()
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
