# Thumbulator performance

## Current execution backends

The interpreter is the default backend. Its computed-goto dispatch is enabled by
`THUMBULATOR_DIRECT_THREADED` (default `ON`); portable switch dispatch remains
available for comparison and compiler compatibility. The experimental JIT can
be selected through the libretro `CPU Backend` option. Backend changes take
effect when the frontend reports an option update. Keep the interpreter as the
reference for behavioral equivalence.

The JIT cache is sized from the host page size and capped at 64 MiB of code
mappings. On 16 KiB page systems this gives 4,096 slots. SRAM blocks are
validated against guest opcodes before execution, including chained entry, so
self-modifying code does not depend on assumptions about games being
read-only.

## Corpus benchmark

Build the Release benchmark executable with the experimental libretro core:

```sh
cmake -S . -B build-perf -DCMAKE_BUILD_TYPE=Release \
  -DTHUMBULATOR_LIBRETRO_EXPERIMENTAL=ON
cmake --build build-perf --target thumbulator_frame_benchmark
python3 tools/thumbulator/benchmark_corpus.py \
  build-perf/thumbulator_frame_benchmark \
  deps/thumby-code-editor /home/ry/Github/TinyCircuits-Thumby-Games \
  --warmup-frames 300 --frames 1200 > corpus-results.csv
```

For each game directory, the runner selects a Python file matching the
folder name, or the sole Python file in that folder. It runs both backends,
alternating which runs first, and reports elapsed seconds and JIT's percentage
change relative to the interpreter. The final percentage is the arithmetic
mean of successful per-game percentages.

Each run loads content, executes 300 untimed `retro_run()` warmup frames, then
times 1,200 frames. Input is always zero. The warmup reduces firmware startup
and cold-cache effects; the measured workload still represents the game's
startup or idle path when it needs input to advance. These timings do not
represent interactive gameplay or establish behavioral equivalence.

Latest corpus run (AArch64 Linux Release build, 2026-12-27):

- 189 successful game pairs out of 193 directories; four directories had no
  unique Python entry point.
- JIT was an arithmetic-mean **19.0% faster** than the interpreter.
- No successful pair measured JIT slower.

The per-game CSV from that run was written to `/tmp/thumbulator-corpus-warm-results.csv`
and is not part of the repository. Repeat the command to regenerate results
for a different build or host. Compare results from the same host and build
configuration; do not use this no-input corpus result as an H700 gameplay
claim.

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
