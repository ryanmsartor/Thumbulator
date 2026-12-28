# Thumbulator performance

## Current execution backends

The JIT is the default backend. The interpreter remains selectable through the
libretro `CPU Backend` option as a reference and compatibility fallback. Its
computed-goto dispatch is enabled by `THUMBULATOR_DIRECT_THREADED` (default
`ON`); portable switch dispatch remains available for comparison and compiler
compatibility. Backend changes take effect when the frontend reports an option
update.

The JIT cache is sized from the host page size and capped at 64 MiB of code
mappings. On 16 KiB page systems this gives 4,096 slots. SRAM blocks are
validated against guest opcodes before execution, including chained entry, so
self-modifying code does not depend on assumptions about games being
read-only.

## Corpus benchmark

Build both production cores and their Release benchmark executables on Linux:

```sh
cmake -S . -B build-perf -DCMAKE_BUILD_TYPE=Release \
  -DTHUMBULATOR_LIBRETRO_EXPERIMENTAL=ON \
  -DTETRACHEILOSTOMA_BUILD_RUNTIME=ON -DTETRACHEILOSTOMA_BUILD_LIBRETRO=ON \
  -DTETRACHEILOSTOMA_STATIC_WORKER=ON
cmake --build build-perf --target thumbulator_frame_benchmark tetracheilostoma_frame_benchmark
python3 tools/thumbulator/benchmark_corpus.py \
  build-perf/thumbulator_frame_benchmark \
  deps/thumby-code-editor /home/ry/Github/TinyCircuits-Thumby-Games \
  --tetra-benchmark build-perf/tetracheilostoma_frame_benchmark \
  --warmup-frames 300 --frames 1200 > /tmp/corpus-results.csv
```

For each game directory, the runner selects a Python file matching the
folder name, or the sole Python file in that folder. It runs the interpreter,
JIT, and Tetracheilostoma, rotating their order between games. It reports CPU
seconds for each, JIT and Tetra reductions relative to the interpreter, and
Tetra's reduction relative to JIT. The final row is the arithmetic mean for
each independently successful pair; failed runs and directories without a
unique entry are reported separately. A negative reduction means the candidate
used more CPU.

Each run loads content, executes 300 untimed `retro_run()` warmup frames, then
measures 1,200 frames with zero input. Thumbulator runs uncapped; Tetra is
driven at 60 Hz to allow its worker to advance. Tetra CPU time includes both
the frontend and all worker threads, measured while the worker is alive via
Linux process CPU clocks. At the default duration, Tetra alone takes about 25
seconds of wall time per game.

CPU time describes host CPU consumed, not elapsed time or achieved frame rate.
Games can take different paths, run at different speeds, or remain on a title
screen in the two cores; completing the measurement does not establish behavior
equivalence or compatibility. Previous corpus CSVs measured wall time and are
not comparable to this CPU-time matrix. Keep game files and generated results
outside the repository.

## Measurement guidance

- Keep guest work identical across backends. For game tests, use the same
  content, input sequence, reset checkpoints, and stop condition.
- Compare production builds for end-to-end performance. Diagnostic counters
  and sampled timing add overhead and are useful for explaining a result, not
  for the final timing comparison.
- Report host/device, compiler and optimization flags, backend order, sample
  count, and whether startup is included. Use repeated interleaved samples for
  small differences.
- Do not lower `CORE_STEPS` to improve host throughput; it changes guest work
  and emulated timing.
- Keep interpreter/JIT differential coverage for registers, flags, PC, faults,
  memory side effects, interrupts, and save-state behavior as JIT coverage
  grows.

The H700 register-run optimization was measured separately from the corpus
benchmark. On an RG Cube XX, seven interleaved synthetic production samples
reported the following median milliseconds per million instructions:

| Workload | Reference interpreter | Bounded register runs |
| --- | ---: | ---: |
| Branch loop | 90.83 | 28.52 |
| Mixed register loop | 98.48 | 25.20 |
| Mixed loop with distant alarm | 118.21 | 25.77 |

These synthetic results demonstrate the benefit of executing safe register
runs between observable memory, exception, wait, and clock boundaries. They do
not measure complete game frame pacing.

## Recent four-game JIT profiling

Diagnostic profiles of the 1nvader, Fifteen, TinyBlocks, and Thumbdoku input
harnesses found repeated `0xf3bf` barriers and `0xf3ef` MRS instructions at
branch targets. Adding exact continuation handlers removed those misses. Two
interleaved production pairs per backend showed a mixed, effectively flat
result: JIT runtime changed by an average of 0.26% faster across the four
games. Keep this as coverage, not as a measured speedup.

The next profile ranked divider operand stores (`0x6610`) and SIO spinlock
releases (`0x6011`) first, followed by CPSID (`0xb672`). A direct SIO
continuation experiment, with divider writes yielding to the scheduler, made
the four-game JIT runtime 1.86% slower on average across two interleaved
pairs. That experiment was removed. Divider writes must preserve the board's
clock boundary; retry them only with a different batching approach and a
repeatable production gain.

The following profile showed high-register `MOV PC, Rm` (`0x469f`) ending
52,004 candidate blocks across the four games. JIT continuation now follows
its indirect Thumb target, and the count fell to zero. A single production
harness timing pass against the saved pre-change build measured 1nvader at
1.45% slower, Fifteen at 2.34% slower, and TinyBlocks at 1.14% faster (0.88%
slower mean); Thumbdoku was profiled for coverage but not included in this
timing pass. This is no demonstrated runtime gain, so retain the change for
coverage and confirm with repeated interleaved timings before claiming a
performance improvement.
