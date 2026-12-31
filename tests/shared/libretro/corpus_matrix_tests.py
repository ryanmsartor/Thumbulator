#!/usr/bin/env python3
# Copyright (c) Ry
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check corpus selection, backend failures, and pairwise summaries."""
import contextlib
import csv
import importlib.util
import io
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock


SCRIPT = Path(__file__).resolve().parents[3] / 'tools/thumbulator/benchmark_corpus_cpu.py'
spec = importlib.util.spec_from_file_location('benchmark_corpus', SCRIPT)
corpus = importlib.util.module_from_spec(spec)
spec.loader.exec_module(corpus)
wall_spec = importlib.util.spec_from_file_location('benchmark_corpus_wall', SCRIPT.with_name('benchmark_corpus.py'))
wall_corpus = importlib.util.module_from_spec(wall_spec)
wall_spec.loader.exec_module(wall_corpus)


class MatrixTests(unittest.TestCase):
    def test_wall_comparison_remains_separate(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            (root / 'A').mkdir()
            (root / 'A' / 'A.py').write_text('pass\n')
            (root / 'ThumbCommander').mkdir()
            (root / 'ThumbCommander' / 'ThumbCommander.py').write_text('pass\n')
            for name in ('A_Reboot', 'OSMods', 'ThumbWeb', 'TinySh'):
                (root / name).mkdir()
                (root / name / (name + '.py')).write_text('pass\n')

            def measure(executable, system, game, backend, warmup, frames, timeout):
                return (1.0 if backend == 'Interpreter' else 0.8), ''

            args = ['benchmark_corpus.py', '/tmp/thumb', '/tmp/system', str(root),
                    '--warmup-frames', '3', '--frames', '5']
            output = io.StringIO()
            with mock.patch.object(sys, 'argv', args), mock.patch.object(wall_corpus, 'run', side_effect=measure):
                with contextlib.redirect_stdout(output):
                    self.assertEqual(wall_corpus.main(), 0)
            rows = list(csv.DictReader(io.StringIO(output.getvalue())))
            self.assertEqual([row['game'] for row in rows], ['A', 'ThumbCommander', 'ARITHMETIC MEAN'])
            self.assertEqual(rows[0]['interpreter_seconds'], '1.000000')
            self.assertEqual(rows[0]['jit_seconds'], '0.800000')
            self.assertEqual(rows[0]['jit_faster_percent'], '20.000')
            self.assertEqual(rows[-1]['jit_faster_percent'], '20.000')

    def test_independent_pairs_and_entry_selection(self):
        with tempfile.TemporaryDirectory() as temp:
            root = Path(temp)
            for name in ('A', 'B', 'C', 'Empty', 'A_Reboot', 'OSMods', 'ThumbWeb', 'TinySh', 'ThumbCommander'):
                (root / name).mkdir()
            for name in ('A', 'B', 'C', 'A_Reboot', 'OSMods', 'ThumbWeb', 'TinySh', 'ThumbCommander'):
                (root / name / (name + '.py')).write_text('pass\n')
            thumb = root / 'thumb'
            tetra = root / 'tetra'
            for executable in (thumb, tetra):
                executable.touch(mode=0o755)
            calls = []

            def measure(executable, system, game, backend, warmup, frames, timeout):
                calls.append((game.parent.name, backend, warmup, frames))
                name = game.parent.name
                if name == 'B' and backend == 'JIT':
                    return None, 'unsupported jit'
                if name == 'C' and backend == 'Interpreter':
                    return None, 'unsupported interpreter'
                if backend == 'Interpreter': return (1.0 if name == 'A' else 2.0), ''
                if backend == 'JIT': return 0.8, ''
                return (0.5 if name == 'A' else 1.0), ''

            args = ['benchmark_corpus.py', str(thumb), str(root), str(root),
                    '--tetra-benchmark', str(tetra), '--warmup-frames', '3', '--frames', '5']
            output = io.StringIO()
            with mock.patch.object(sys, 'argv', args), mock.patch.object(corpus, 'run', side_effect=measure):
                with contextlib.redirect_stdout(output):
                    self.assertEqual(corpus.main(), 0)
            rows = list(csv.DictReader(io.StringIO(output.getvalue())))
            by_name = {row['game']: row for row in rows}
            self.assertNotIn('A_Reboot', by_name)
            self.assertNotIn('OSMods', by_name)
            self.assertNotIn('ThumbWeb', by_name)
            self.assertNotIn('TinySh', by_name)
            self.assertEqual(by_name['ThumbCommander']['tetra_status'], 'out of scope')
            self.assertEqual(by_name['ThumbCommander']['tetra_cpu_seconds'], '')
            self.assertEqual({backend for game, backend, _, _ in calls if game == 'ThumbCommander'},
                             {'Interpreter', 'JIT'})
            self.assertEqual(by_name['A']['jit_cpu_reduction_percent'], '20.000')
            self.assertEqual(by_name['A']['tetra_cpu_reduction_percent'], '50.000')
            self.assertEqual(by_name['A']['tetra_vs_jit_cpu_reduction_percent'], '37.500')
            self.assertEqual(by_name['B']['jit_status'], 'unsupported jit')
            self.assertEqual(by_name['B']['tetra_cpu_reduction_percent'], '50.000')
            self.assertEqual(by_name['C']['interpreter_status'], 'unsupported interpreter')
            self.assertEqual(by_name['C']['tetra_cpu_reduction_percent'], '')
            self.assertEqual(by_name['C']['tetra_vs_jit_cpu_reduction_percent'], '-25.000')
            self.assertEqual(by_name['Empty']['interpreter_status'], 'no unique matching entry point')
            self.assertEqual(by_name['ARITHMETIC MEAN']['jit_cpu_reduction_percent'], '40.000')
            self.assertEqual(by_name['ARITHMETIC MEAN']['tetra_cpu_reduction_percent'], '50.000')
            self.assertEqual(by_name['ARITHMETIC MEAN']['tetra_vs_jit_cpu_reduction_percent'], '6.250')
            self.assertEqual(by_name['ARITHMETIC MEAN']['jit_status'], '2 interpreter/jit pairs')
            self.assertEqual(by_name['ARITHMETIC MEAN']['tetra_status'], '2 interpreter/tetra, 2 jit/tetra pairs')
            self.assertEqual(len(calls), 11)
            self.assertTrue(all(warmup == 3 and frames == 5 for _, _, warmup, frames in calls))
            self.assertEqual([b for g, b, _, _ in calls if g == 'A'], list(corpus.BACKENDS))
            self.assertEqual([b for g, b, _, _ in calls if g == 'B'], list(corpus.BACKENDS[1:] + corpus.BACKENDS[:1]))

    def test_nonpositive_result_is_not_a_success(self):
        response = mock.Mock(returncode=0)
        response.communicate.return_value = ('0\n', '')
        with mock.patch.object(corpus.subprocess, 'Popen', return_value=response):
            seconds, error = corpus.run(Path('/tmp/a'), Path('/tmp/b'), Path('/tmp/c'), 'Interpreter', 0, 1, 2)
        self.assertIsNone(seconds)
        self.assertIn('nonpositive CPU time', error)

    def test_timeout_requests_graceful_cleanup(self):
        process = mock.Mock(returncode=None)
        process.poll.return_value = None
        process.communicate.side_effect = [corpus.subprocess.TimeoutExpired('bench', 1), ('', '')]
        with mock.patch.object(corpus.subprocess, 'Popen', return_value=process):
            seconds, error = corpus.run(Path('/tmp/a'), Path('/tmp/b'), Path('/tmp/c'), 'Tetracheilostoma', 0, 1, 1)
        self.assertIsNone(seconds)
        self.assertIn('timed out', error)
        process.terminate.assert_called_once()
        self.assertEqual(process.communicate.call_count, 2)


if __name__ == '__main__':
    unittest.main()
