# Thumbulator performance

## Current execution backends

The JIT is the default backend. The interpreter remains selectable through the
libretro `CPU Backend` option as a reference and compatibility fallback. Its
computed-goto dispatch is enabled by `THUMBULATOR_DIRECT_THREADED` (default
`ON`); portable switch dispatch remains available. Backend changes take effect
when the frontend reports an option update. Native emitters are available on
AArch64, x86-64, and little-endian ARMv7-A hosts with A32 support. Unsupported
guest instructions continue in the interpreter.

The JIT cache is sized from the host page size and capped at 64 MiB of code
mappings. On 16 KiB page systems this gives 4,096 slots. SRAM blocks are
validated against guest opcodes before execution, including chained entry, so
self-modifying code does not depend on games being read-only.

## Benchmarking

Keep game files and generated results outside the repository. The benchmark
runners select a Python file matching each game directory, or its sole Python
file. For the interpreter/JIT wall-time comparison:

```sh
cmake -S . -B build-perf -DCMAKE_BUILD_TYPE=Release \
  -DTHUMBULATOR_BUILD_LIBRETRO=ON
cmake --build build-perf --target thumbulator_frame_benchmark
python3 tools/thumbulator/benchmark_corpus.py build-perf/thumbulator_frame_benchmark \
  deps/thumby-code-editor /home/ry/Github/TinyCircuits-Thumby-Games \
  --warmup-frames 300 --frames 1200 > /tmp/corpus-wall-results.csv
```

For CPU time across Thumbulator and Tetracheilostoma on Linux:

```sh
cmake -S . -B build-perf -DCMAKE_BUILD_TYPE=Release \
  -DTHUMBULATOR_BUILD_LIBRETRO=ON \
  -DTETRACHEILOSTOMA_BUILD_RUNTIME=ON -DTETRACHEILOSTOMA_BUILD_LIBRETRO=ON \
  -DTETRACHEILOSTOMA_STATIC_WORKER=ON
cmake --build build-perf --target thumbulator_cpu_benchmark tetracheilostoma_frame_benchmark
python3 tools/thumbulator/benchmark_corpus_cpu.py build-perf/thumbulator_cpu_benchmark \
  deps/thumby-code-editor /home/ry/Github/TinyCircuits-Thumby-Games \
  --tetra-benchmark build-perf/tetracheilostoma_frame_benchmark \
  --warmup-frames 300 --frames 1200 > /tmp/corpus-cpu-results.csv
```

Both runners warm up for 300 frames, then measure 1,200 frames with zero
input. Thumbulator runs uncapped; Tetracheilostoma is driven at 60 Hz. Its CPU
time includes the frontend and worker threads. CPU time is not achieved frame
rate, and these runs do not establish behavior equivalence or compatibility.
The two CSV formats measure different things and should not be compared.

For uncapped Tetracheilostoma wall-time comparisons, build
`tetracheilostoma_wall_benchmark`. It runs the production worker without the
60 Hz frontend pacing used by the CPU-time runner and reports monotonic wall
time for the measured frames only. On this host, five interleaved pairs per
game with no warmup and 3,600 measured frames reduced the sum of per-game
medians from 2.692152 to 2.537239 seconds (5.754%) across the 184 in-scope
matching games that completed. The arithmetic mean reduction was 5.245%,
the median was 5.498%, and 170 games improved. DemoRT was attempted in both
builds but stopped before 3,600 frames on its existing `incompatible .mpy arch`
path, so it is not included in these totals. Use repeated medians because the
uncapped samples remain sensitive to scheduling noise.

Tetracheilostoma production IPO is controlled by `TETRACHEILOSTOMA_ENABLE_IPO`.
It enables CMake IPO on the frontend, runtime, worker, and libretro targets,
plus non-interposition and no-PLT flags for Tetracheilostoma and its separately
built MicroPython objects. MicroPython's archive is deliberately not compiled
with LTO: an attempted cross-archive LTO build produced GCC
`-Wlto-type-mismatch` warnings for `mp_state_ctx` across the MicroPython and
Tetracheilostoma translation-unit boundary.

The `thumbulator_jit_benchmark` synthetic target reports both regular batch
execution and the production cycle-budget sequence (`cycle JIT` followed by
the budget interpreter fallback). Keep both rows when evaluating scheduler or
JIT changes; regular-block speedups alone do not prove a budgeted-path gain.

For an interpreter profile, build a separate diagnostic worker and set an
output path for its snapshots:

```sh
cmake -S . -B build-perf-vmprofile -DCMAKE_BUILD_TYPE=Release \
  -DTHUMBULATOR_BUILD_HARDWARE=OFF \
  -DTETRACHEILOSTOMA_BUILD_RUNTIME=ON -DTETRACHEILOSTOMA_BUILD_LIBRETRO=ON \
  -DTETRACHEILOSTOMA_STATIC_WORKER=ON -DTETRACHEILOSTOMA_VM_PROFILE=ON
cmake --build build-perf-vmprofile --target tetracheilostoma_frame_benchmark
TETRACHEILOSTOMA_VM_PROFILE_PATH=/tmp/game-vm-profile.tsv \
  build-perf-vmprofile/tetracheilostoma_frame_benchmark \
  deps/thumby-code-editor /path/to/game.py Tetracheilostoma 30 240
```

The TSV contains bytecode totals and selected runtime-call counts. Snapshots
refresh every 4,194,304 bytecodes and once when the worker finishes, so a
frontend shutdown cannot discard the last profile. Counts include startup and
warmup; profiling adds overhead and is for locating hot operations, not timing.
`TETRACHEILOSTOMA_MAP_LOOKUP_CACHE_SIZE` can override the upstream default for
cache-size comparisons; use a separate build directory for each value.

Thumbulator Release, RelWithDebInfo, and MinSizeRel builds enable supported
compiler interprocedural optimization by default. Set
`THUMBULATOR_ENABLE_IPO=OFF` to retain the non-IPO production build for
toolchain comparisons or debugging.

For small performance changes, use production builds and repeated interleaved
samples. Keep content, inputs, reset checkpoints, and stop conditions identical.
Report host, compiler and flags, sample count, order, and whether startup is
included. Profiling and diagnostic counters can explain results but add
overhead. Do not change guest-work or timing semantics to improve host
throughput.

## Measured changes

The following results were measured on an AArch64 Linux host with GCC 14.2,
Release `-O3`, LLE audio, and production builds. Each change was tested
separately; percentages are host and workload specific and are not additive.

| Change | Workload and result |
| --- | --- |
| Inline budget opcode eligibility | Two interleaved JIT pairs per game, 30 warmup and 120 measured frames: mean CPU reduction 12.43% across 1nvader, Fifteen, TinyBlocks, and Thumbdoku. Timed-firmware machine checkpoints and audio hashes matched. |
| Cache clock-frequency conversion in the one-clock fallback | Two interleaved JIT pairs per game, same frame counts: mean CPU reduction 3.40%. Four scripted timed-firmware traces matched byte-for-byte. |
| Direct BNE execution path | Two interleaved production JIT pairs per game: mean reduction 1.15%. Interpreter-mode pairs averaged a 1.98% reduction. Scripted timed-firmware checkpoints and audio hashes matched. |
| Reuse memory eligibility for instruction timing | Two interleaved JIT pairs per game, same frame counts: reductions of 4.92%, 4.38%, 7.12%, and 6.03%, respectively (5.61% mean). An exhaustive opcode/timing check and four timed-firmware traces matched. |
| Combine budget eligibility and cycle decode | Two interleaved production JIT pairs per game with 30 warmup and 120 measured frames: mean CPU reductions of 1.10% for 1nvader, 3.27% for Fifteen, 2.87% for TinyBlocks, and 3.03% for Thumbdoku (2.57% overall). Exhaustive opcode/cycle, JIT, and machine-time checks passed. |
| Dispatch SIO before general peripherals | Two interleaved production JIT pairs per game with 30 warmup and 120 measured frames: mean CPU reductions of 0.54% for 1nvader, 0.95% for Fifteen, 0.89% for TinyBlocks, and 1.10% for Thumbdoku (0.87% overall). JIT and multicore SIO/divider checks passed. |
| Enable production IPO | Two interleaved Release JIT pairs with 30 warmup and 120 measured frames: mean CPU reductions of 15.25% for 1nvader, 8.42% for Fifteen, 5.05% for TinyBlocks, and 5.97% for Thumbdoku (8.67% overall). IPO support is detected by CMake and can be disabled without changing emulation source. |
| Bind Thumbulator production calls directly | GNU and Clang Release-family builds use non-interposition and avoid PLT-indirect calls. Two interleaved pairs reduced mean CPU time by 1.16% for 1nvader, 1.34% for Fifteen, and 1.03% for Thumbdoku; five TinyBlocks pairs produced a 0.34% median reduction after one outlier. |
| Direct BEQ beside BNE | Two interleaved production JIT pairs with 30 warmup and 120 measured frames reduced mean CPU time by 0.45% for 1nvader, 0.29% for Fifteen, and 0.28% for Thumbdoku; TinyBlocks was effectively flat (0.24% overall). Exhaustive cycle, JIT, and machine-time checks passed. |
| Group simple peripheral flags in the one-clock check | Five interleaved JIT pairs per game, 30 warmup and 240 measured frames: reductions of 1.26% for 1nvader, 0.34% for TinyBlocks, and 1.35% for Thumbdoku; Fifteen was 0.08% slower (0.72% mean reduction). Machine-time tests and four timed-firmware traces matched. |
| Bounded register runs on H700 | Seven interleaved synthetic samples on an RG Cube XX: median milliseconds per million instructions fell from 90.83 to 28.52 for a branch loop, 98.48 to 25.20 for a mixed register loop, and 118.21 to 25.77 with a distant alarm. These synthetic results do not measure full game pacing. |

Before the memory-timing optimization, two interleaved production runs per
backend found the JIT used 4.16% more CPU than the interpreter on average for
these four games. Recheck this comparison against the current build before
using it to make backend-default decisions.

A 300,000-sample Journey3Dg grayscale accumulator microbenchmark took 1.202 s
before and 0.836 s after iterating over lit bits. This measures the accumulator
alone, not an end-to-end speedup. A four-frame grayscale presentation average
also reduced pixel changes in a 500-frame SnekePal trace, but the result depends
on the input and can leave motion trails; it is not a hardware-fidelity
measurement.

The shared NEON RGB brightness and framebuffer kernels have useful microbench
results, but the normal presentation path can bypass brightness conversion.
Their kernel gains are not evidence of a whole-game speedup; measure the game
path that actually invokes each conversion before extending these optimizations.

## Findings to retain

- Increasing the old fixed per-frame work allowance also advanced guest time;
  it was not a timing fix. A larger trial failed during boot at XIP SSI address
  `0x18000060`. The current scheduler derives work from `clk_sys`; do not
  substitute a larger fixed guest-work allowance for a timing change.
- Broadening JIT continuation across decoded instructions crossed the
  interpreter's scheduler batch boundary and failed equivalence. Preserve
  shared batch boundaries when extending native blocks.
- Reusing a translated block directly after a native self-branch improved the
  synthetic loop benchmark, but two interleaved 30-warmup/120-frame pairs were
  within normal variation across 1nvader and Fifteen, mixed on TinyBlocks, and
  slower on Thumbdoku. Keep the normal cache lookup so its validation and
  remaining-budget checks remain on one path.
- Lowering the cycle-JIT compilation threshold from three instructions to two
  increased CPU time by 2.2%, 2.5%, 3.9%, and 4.2% across the four authentic
  game workloads. Keep the three-instruction minimum; native-call overhead
  dominates these shorter runs.
- Moving SPI FIFO and interrupt dispatch ahead of other peripherals did not
  produce a repeatable gain across the four-game workload; Fifteen and
  TinyBlocks regressed in the reversed pair. Keep the lower-overhead SIO-first
  branch without adding more exact-address checks to every mapped access.
- Removing cycle-JIT observer guards after `budget_idle` did not improve the
  four-game samples and regressed three titles in both pairs. Retain the local
  guards rather than relying on this caller invariant implicitly.
- Replacing branch-driven 8-bit register-list popcounts with nibble lookups was
  mixed and slowed 1nvader in both pairs. Retain the compact sparse-bit loops,
  which are effective for the small lists seen in these workloads.
- Caching derived audio flags and thresholds beyond the existing PWM clock
  cache added reset/pad invalidation comparisons without a repeatable game-wide
  reduction. Keep the smaller cache and recompute the inexpensive output flags
  per sample.
- Iterating only enabled PWM slices and caching the PWM budget-safety predicate
  were both within run variation or slower on the four-game samples. Keep the
  simple eight-slice predicate scan until a profile isolates PWM scheduling
  as the dominant cost.
- Iterating the active DMA bitmap with set-bit operations did not produce a
  repeatable reduction and regressed Fifteen in the reversed pair. Retain the
  deterministic ascending channel scan.
- Replacing the display snapshot `memcmp` with revision equality did not reduce
  measured CPU time for the selected workloads and regressed three titles in the
  reversed pair. Keep the existing cached-controller validation.
- Moving high-register eligibility checks ahead of common dispatch cases made
  production JIT runs 1.83% slower on average; a grouped early check was also
  slower. The conditional-branch bit-mask rewrite was 1.88% slower. Measure the
  cost imposed on other opcode families before reordering eligibility checks.
- Several direct handlers for frequent opcodes did not help: direct CMP was
  flat, direct LSL #0 was within noise, and direct SRAM stack loads and direct
  BNE cycle-cost handling were slower. Keep only the separately measured BNE
  execution fast path; opcode frequency alone is not evidence of a speedup.
- A JIT block-cap sweep from 16 to 48 instructions on 1nvader found all runtime
  differences within run variation; retain the default cap of 32 unless a new
  profile shows a different block or chain distribution.
- A packed-page framebuffer blit and a direct `drawSprite` adapter path were
  tried against the Tetra 30-warmup/240-frame workload. Pixel-reference tests
  passed, but pokeclicker and the nearby-title CPU samples showed no repeatable
  end-to-end reduction beyond run variation. The changes were dropped; profile
  a blit-heavy workload with a more precise timer before revisiting this path.
- Raising the MicroPython map lookup cache from 128 to 512 entries improved
  TinyBlocks' diagnostic cache hit rate from 75% to over 99.99%, but three
  interleaved uninstrumented 30-warmup/240-frame samples each for TinyBlocks,
  ThumbyCommand and GuiguitteTribute showed no repeatable CPU reduction. Keep
  the upstream 128-entry default unless a more targeted workload proves a gain.
- The gated interpreter profile found long guest-side polling loops: TinyBlocks
  spent 102.9 million bytecodes in `getcharinputNew`, Suits spent 115.5 million
  in `get_user_input`, and tinymem spent 167.8 million in `wait_press` during
  their 30-warmup/240-frame samples. Those titles call button `justPressed()`
  repeatedly while waiting for input. The diagnostic counters identify where
  execution stays; they do not imply that changing input behavior is safe.
- The same profiles recorded 45–68 million `mp_map_lookup` calls per sample
  across the non-pokeclicker titles. Raising the map cache removed most misses
  but did not reduce measured CPU time, so method and map dispatch still need
  more targeted evidence before changing MicroPython's generic lookup path.
- Input sampling used to take the worker-clock mutex for each generation read.
  The generation is now an atomic read; the wait and clock state remain under
  the mutex. Runtime, worker-clock and libretro tests pass. Five-run CPU samples
  still overlap normal run variation, so this change has no claimed whole-game
  speedup yet.
- For the Tetra 30-warmup/240-frame CPU outliers, `perf` sampling is blocked by
  this host's `perf_event_paranoid=2`, and GCC `gprof` does not flush because
  the worker is terminated with `SIGKILL`. Attaching GDB directly to the worker
  and taking periodic stack snapshots worked; treat sample counts as location
  evidence, not CPU percentages. The snapshots repeatedly found button and
  sprite qstr conversion and no-timer clock polling. Caching the qstrs and
  skipping polling when no timer is registered removed those stacks. Stacker
  still sampled entirely in `machine_idle`/`sched_yield`; its no-input title
  loop calls `idle()` while waiting for an action. Tetra now blocks that call
  until frontend control arrives or an active machine timer reaches its
  deadline. On Stacker, the 30-warmup/240-frame CPU sample fell from
  4.008 seconds to a median of 15.50 ms across three runs (13.48, 19.86, and
  15.50 ms), while wall time stayed near 4.5 seconds. This is a large worker
  CPU reduction for idle-heavy games, not a change to their frame pacing. The
  other nine nearby titles remained around four seconds of worker CPU in a
  single post-change run each. In pokeclicker, post-change
  snapshots still landed in `display_draw_sprite` and the framebuffer blit.
  That adapter loads eight sprite attributes for each draw, and the shared blit
  walks visible pixels and updates each destination pixel. Three post-change
  CPU samples per title remained near the four-second pacing window, so they do
  not establish a general whole-game speedup.

The scheduler is not cycle-accurate hardware emulation. Instruction effects
occur at issue, memory wait states and bus contention are not modeled, exception
entry has no cycle cost, and timer time advances in whole microseconds. The
machine-time tests compare batching against a test-only single-clock driver;
this checks consistency within the model, not physical timing accuracy. A
cycle-accurate exception-entry model would need staged per-core stack writes
and vectoring, interaction with the other core, and save-state support for a
mid-entry state. See [IMPLEMENTATION.md](IMPLEMENTATION.md) for model
boundaries and current scheduler behavior.
