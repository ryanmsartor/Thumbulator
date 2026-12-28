# Thumbulator performance plan

For a fixed-frame corpus comparison, configure a Release build with
`THUMBULATOR_LIBRETRO_EXPERIMENTAL=ON` and build the
`thumbulator_frame_benchmark` target. Run:

```sh
python3 tools/thumbulator/benchmark_corpus.py BUILD/thumbulator_frame_benchmark \
  deps/thumby-code-editor /home/ry/Github/TinyCircuits-Thumby-Games \
  --warmup-frames 300 --frames 1200 > corpus-results.csv
```

The runner chooses a Python file matching its game directory, or the only
Python file in that directory. Ambiguous and missing entry points are reported
in the CSV, as are failures and timeouts. Each backend gets the same number of
`retro_run()` calls with no input, then times 1,200 calls after 300 untimed
warmup calls; timing excludes content loading and warmup. A positive
percentage means JIT took less time. The final row is the arithmetic mean of
per-game percentages for successful pairs. This measures startup and idle
behavior where games require input; it does not prove gameplay equivalence.

The Thumbulator H700 target is below its desired frame and timing performance.
The first priority is to remove avoidable work from the current scheduling
path without changing firmware-visible behavior or advertising a cycle-accurate
model. JIT and decoded-opcode caching are deferred until the hot loop is
measured and the lower-cost improvements are stable.

## Baseline measurements

Before optimization, add bounded internal counters or a benchmark mode that
records:

- wall time per `retro_run()` frame;
- CPU steps and completed steps per frame;
- core-0 and core-1 waiting steps;
- `retro_run()` frames and active/idle scheduling periods;
- SSI, divider, timer, PWM and DMA advancement calls;
- display-poll calls and calls that find no queued SPI data;
- fetched and executed instruction counts.

Use the existing synthetic and authentic-game test paths for before-and-after
comparisons. The first benchmark should cover idle loops, menu execution,
1nvader, Fifteen, TinyBlocks and one busy peripheral game. Results must include
host build, target build and compiler flags; no result should be presented as
improvement without the same workload on both sides.

The current frontend loop attempts up to 50,000 scheduling steps per frame and
advances peripheral clocks after each successful step. That is roughly
3,000,000 scheduling steps per second before waiting and workload differences:
see [core.c](../src/thumbulator/libretro/core.c) and
[machine.c](../src/thumbulator/board/machine.c).

## Planned improvements

### 1. Cache clock-derived ratios

Cache the SYS clock cycles-per-scheduling-step and its derived SSI, divider,
timer, PWM and DMA amounts. Recalculate or invalidate the cache on clock
control, divider, reset and selected-source changes.

Preserve the public clock functions and save-state format. Add tests for
cache invalidation after reset and clock reconfiguration.

### 2. Gate idle peripheral work

Do not call `rp2040_advance_ssi()`, divider, PWM, timer, DMA or RTC/ROSC
advancement functions unless their state is active. Keep timer and alarm state
correct for real elapsed ticks.

Fast-path display polling when the SPI0 TX FIFO is empty. Do not skip reset,
SIO or SPI checks until that check is established and covered by tests.

### 3. Batch clock work

Batch clock and peripheral advancement across a bounded scheduling segment
instead of invoking it after every CPU step. Keep SSI and DMA handling
synchronous while a transfer is active. While both CPUs wait, advance the
pending clocks once before retrying execution.

The batch boundary must remain deterministic for interrupts, timers, alarms,
PWM thresholds and SSI/DMA completion. Add a maximum batch size and stop
batching before a peripheral active state or pending interrupt could change
execution ordering.

### 4. Improve ARM build tuning

Configure the ARM64 release build for Allwinner H700-class Cortex-A53 targets
after first confirming the exact toolchain behavior. A baseline target is
`-mcpu=cortex-a53 -mtune=cortex-a53 -O3 -flto` with LTO enabled only if it
preserves the required shared-core ABI and packaging behavior.

Keep the ARMHF Cortex-A7/NEON build separate. Confirm `file`, glibc floors,
architecture, exported libretro symbols and a small runtime smoke test before
and after tuning.

### 5. Profile and consider CPU caching

After the first four reductions are complete, profile instruction dispatch,
fetch/decode, memory dispatch and peripheral calls on the H700. Add an
decoded-opcode cache or JIT only if profiling shows fetch/decode is a dominant
cost and it can preserve save-state, fault and interrupt semantics.

Do not reduce `CORE_STEPS` as a compatibility shortcut. Lowering it changes
emulated CPU/timing work and can hide slow execution behind gameplay-specific
timing changes.

## Commit sequence

1. [x] `test(thumbulator): add performance baseline counters`
2. [x] `perf(thumbulator): cache clock scheduling ratios`
3. [x] `perf(thumbulator): gate idle peripheral and display work`
4. [x] `perf(thumbulator): batch idle clock advancement`
5. [x] `ci(release): tune Thumbulator ARM release builds`

## Checklist status

- [x] Machine counters cover CPU/core-1 steps, waiting steps, clock/peripheral
  advancement calls and display-poll idle calls.
- [x] A synthetic 20×50,000-step benchmark is available as
  `thumbulator_performance`.
- [x] Idle instruction steps skip timer, DMA, GPIO, inter-core and interrupt
  maintenance that has no active state.
- [x] Diagnostic counters and wall-clock logging compile behind
  `THUMBULATOR_PERFORMANCE_DIAGNOSTICS` only.
- [x] The normal core remains ungated from diagnostics; optional
  `THUMBULATOR_DIAGNOSTIC_LIBRETRO` builds produce a separate
  `thumbulator_diagnostic_libretro.so` for profiling.
- [ ] A host and H700 before/after benchmark is recorded for idle, menu,
  1nvader, Fifteen, TinyBlocks and one busy-peripheral workload.
- [ ] H700 wall-time and frame-pacing results confirm no remaining hot spot.
- [ ] A decoded-opcode cache or JIT is justified only after H700 profiling.

A host build measured the synthetic branch loop at approximately 134.2 ms for
20 iterations totaling 1,000,000 executed instructions. This is a local
baseline only, not an H700 result or a gameplay performance claim.

## Core-1 dormant fast path

Thumbulator profiles now hold core1 in PSM reset while leaving the
`experimental_multicore` model enabled. The machine scheduler skips core1
when PSM force-off is set, and core1 divider, interrupt, event and GPIO
maintenance are similarly gated. Clearing the PSM core1 force-off bit
through the RP2040 atomic clear alias reactivates core1.

One host run with the diagnostic counters enabled measured:

| Workload | Before | After |
| --- | ---: | ---: |
| Synthetic single-core | 65.671599 ms | 67.125291 ms |
| Synthetic dormant core1 | 81.330645 ms | 68.219127 ms |
| Synthetic active core1 | 155.989519 ms | 196.189679 ms |

The dormant-core1 result improved by approximately 16.1%. The active-core1
and single-core measurements did not improve consistently and are not
performance claims without a larger repeated-host sample.

The RG Cube XX H700 functional benchmark pair used Fifteen as a single-core
workload and LyteBykes as a core1 grayscale workload. Before the fast path,
Fifteen and LyteBykes stopped immediately at core fault PC `0x24da`/address
`d0000008`. After the fast path, both games remained running for 7 seconds
before the 30-second benchmark timeout boundary; RetroArch reported 7 seconds
of content runtime for both. These runs confirm the fast path preserves
core1 launch and eliminate the immediate fault difference, but their runtime
is too short for reliable wall-clock throughput claims.

The `d0000008` fault is the boot ROM reading RP2040 SIO QSPI input levels.
Machine initialization now supplies the Thumby flash input pattern `0x3e`
(SCLK low, select/data high) universally, before any pinned-editor
compatibility is applied. This prevents boot ROM QSPI reads from returning
`RP2040_INPUT_UNAVAILABLE`. H700 Fifteen subsequently remained running for
7 seconds instead of stopping at that address.

## H700 instruction throughput

A diagnostic Fifteen run measured roughly 21 million executed core0
instructions over 420 reported frames, with 26.3 seconds of cumulative
`retro_run()` time. SSI was initially advanced on roughly every instruction
while quad-XIP was continuous. A later run cached valid XIP reads and removed
idle SSI advancement, leaving actual SSI work at fewer than 8,000 calls over
420 frames.

The cached XIP build improved H700 Fifteen from roughly 7 seconds to roughly
8 seconds of reported content runtime. It did not reach real time. Timer
alarm batching and idle SSI batching did not produce a further measured
runtime gain, so they should remain gated behind either repeatable benchmark
data or a correctness test that proves the clock result differs.

The next high-leverage accuracy-preserving directions are:

- a direct-threaded or decoded-opcode interpreter for fewer dispatch checks;
- native AArch64 block compilation for straight-line Thumb sequences, with
  correctness fallbacks for memory, exceptions and peripherals;
- larger cycle-accurate clock batches only where an alarm or peripheral cannot
  expire before the batch boundary;
- only then evaluate host threading, because core1 is currently enabled only
  when software launches it and core0 remains the dominant workload.

After direct fetch, memory, arithmetic, branch and interrupt optimizations,
the host synthetic benchmark measured approximately 97.81 ms for the same
20×50,000-step workload.

An RG Cube XX H700 direct loop benchmark ran the same five times for each core:

- pre-performance baseline: 1011965125, 567979208, 461231542, 421892334,
  419899875 ns; median 461231542 ns;
- current optimized core: 549946917, 381762459, 371966292, 255011958,
  228847958 ns; median 371966292 ns.

The median direct loop improved by approximately 19.35 percent
((461231542 - 371966292) / 461231542). The host CPU sample measured
approximately 101 percent of one core for the baseline and 100 percent for the
optimized core during a 10-second RetroArch/1nvader sample. RSS was about
99 MiB in both samples. These H700 values demonstrate one synthetic loop and
one 1nvader process sample; they do not establish complete game, frame-pacing
or energy-use improvement.

Opcode profiling identified memory and arithmetic as the largest groups in
the H700 1nvader sample, followed by shift and logic. Peripheral, display and
audio costs remain unclassified until counters and frame-pacing data cover
those paths. Current 60-frame instrumentation records CPU instruction families,
waiting, clock/peripheral advance calls and display-poll idle calls, but not
yet display snapshot count, exposure sample count or PWM/audio sample count.

A later H700 direct-loop run after boot-ROM, SRAM, and byte-transfer fast
paths produced 537864292, 369517333, 250762500, 220998875, 223225500 ns;
median 250762500 ns. That is approximately 32.57 percent below the earlier
current-core median 371966292 ns and approximately 45.63 percent below the
pre-performance median 461231542 ns. These runs remain synthetic and do not
replace game/frame-pacing measurements.

An H700 direct-loop run after the unconditional-branch fast path produced
358162251, 345797250, 237242709, 234598542, 234468625 ns; median 237242709 ns.
This is approximately 5.40 percent below the preceding fast-memory median
250762500 ns and approximately 48.56 percent below the pre-performance median.

The latest register/branch/stack fast-path batch produced 468703583,
309182792, 299379501, 212265541, 183196875 ns; median 299379501 ns.
This result did not improve on the prior 237242709 ns median and demonstrates
why further opcode-specialization commits must be benchmark-gated. It does not
invalidate reset/save/multicore tests, but it does not justify additional
instruction-by-instruction specialization until a hot workload measurement
shows a repeatable gain.

A 60-frame H700 1nvader sample recorded 3,000,000 executed instructions:
606,220 branch, 963,245 memory, 518,481 arithmetic, 361,304 shift,
386,034 logic, 97,499 special and 67,217 unknown. Memory and arithmetic
instructions are therefore the largest measured categories. The next
optimization candidates are fast, aligned 32/16/8-bit SRAM loads and stores,
literal pool loads, and the top arithmetic/logic/shift families. Peripheral
maintenance and display polling are not the dominant measured cost:
1,000,000 clock advances and 1,000,000 display polls were reported only
through the synthetic and H700 process counters; the opcode result identifies
CPU dispatch and memory work as the primary target.

An RG Cube XX H700 run matrix with MainUI stopped and a 30-second wall timeout
completed for 1nvader, Fifteen and TinyBlocks. The benchmark driver reported
30.241 seconds for 1nvader, 30.227 seconds for Fifteen and 30.242 seconds for
TinyBlocks. RetroArch reported content runtime only through startup/timeout
cleanup and did not provide a stable frame-pacing counter in these runs.
These values are bounded process samples, not frame-rate measurements.

## H700 HLE audio draft

The Thumbulator HLE audio option keeps PWM/clock inspection at one refresh per
64 audio samples instead of every slice. The optimized Cortex-A53 build used
120-second, MainUI-stopped H700 runs.

| Workload | LLE content runtime | HLE content runtime |
| --- | ---: | ---: |
| Fifteen silent title path | 105 seconds / 120 wall seconds | 105 seconds / 120 wall seconds |

Fifteen remained silent in this no-input run and showed no whole-second
throughput difference.

The existing automated TinyBlocks harness supplied A/drop input, verified
game-over and restart, and counted frames containing nonzero audio samples:

| Model | Harness time | Active-audio frames |
| --- | ---: | ---: |
| LLE | 169.934975206 seconds | 205 |
| HLE | 169.664892539 seconds | 197 |

After bulk-generating stereo blocks, fast-filling silent windows and caching
the HLE waveform transition threshold, HLE was 0.16% faster. This is within
normal run-to-run noise, while its 64-sample refresh window still removed
3.9% of observed active-audio frames. The safe cuts pass the full TinyBlocks
audio/start/game-over/restart path, but do not provide a repeatable speedup on
the H700 because emulator CPU work dominates. Save-state payloads omit the
selected model and restore the same audio phase in either mode; changing the
option requires content reload.

## Direct-threaded Thumb dispatch

The initial direct-threaded interpreter uses GNU/Clang computed gotos for the
most frequent opcode classes: immediate MOV/CMP/ADD/SUB, literal and immediate
word load/store, and unconditional branch. Every other opcode enters the
existing reference decoder. `THUMBULATOR_DIRECT_THREADED` is enabled by
default and can be disabled for A/B measurements or standards-only builds.

Normal and diagnostic release builds with the direct path enabled passed the
dispatch semantics, reset, save-state, multicore and synthetic performance
tests; equivalent builds with it disabled passed the same suite.

Host release synthetic branch loop, five runs:

| Dispatch | Median |
| --- | ---: |
| Reference fallback | 36.95 ms |
| Direct-threaded | 31.00 ms |

RG Cube XX H700 release synthetic branch loop, five runs:

| Dispatch | Samples (ms) | Median |
| --- | --- | ---: |
| Reference fallback | 459.02, 166.32, 145.46, 145.39, 145.43 | 145.43 ms |
| Direct-threaded | 131.59, 130.83, 131.61, 130.80, 130.83 | 130.83 ms |

The H700 median improved by approximately 10.0%. Each run executed the same
1,000,000 instructions.

### Full opcode-class dispatch

The interpreter now selects a handler for every five-bit Thumb prefix.
The computed-goto table and the portable switch use the same class map and
instruction handlers. Shared prefixes distinguish ALU operations from
high-register operations and branches, and conditional branches from SVC
and reserved encodings. The portable build now uses the class map too, so
the reference measurements above apply to the original decoder only.

The mixed loop in `thumbulator_performance_tests` executes eight instructions
per iteration, including register addition, a register shift, high-register
moves and a taken conditional branch. Each workload executed 1,000,000
instructions. Host release measurements used GCC 14.2 with `-O3 -DNDEBUG`
and diagnostic counters. The baseline used the CPU from `b5cae32` linked
against the same diagnostic core and benchmark. Times are medians and
ranges in milliseconds across seven interleaved runs.

| Dispatch | Branch loop | Mixed loop |
| --- | ---: | ---: |
| Initial direct dispatch | 24.71 (24.66–24.83) | 43.44 (42.89–54.12) |
| Full direct dispatch | 24.78 (24.75–27.13) | 33.58 (32.89–44.57) |
| Portable switch | 25.72 (25.64–29.41) | 35.22 (34.92–35.41) |

Full direct dispatch reduced the mixed-loop median by 22.7% compared with
the initial implementation. Both modes passed the local 1nvader, Fifteen,
TinyBlocks and Thumbdoku grayscale firmware tests.

### RG Cube XX H700 full dispatch

The RG Cube XX ran the same diagnostic benchmark from `430e18d` with
the initial CPU from `b5cae32`, the full direct dispatcher and the portable
switch. All three were statically linked AArch64 builds using GCC 14.2 with
`-O3 -DNDEBUG -mcpu=cortex-a53 -mtune=cortex-a53 -flto`. The governor was
`conservative`. MainUI was stopped for the batch and resumed afterward.

Each workload executed 1,000,000 instructions in each of seven interleaved
runs per version. Times are median and range in milliseconds. The first
sample started at the idle clock and is included in the range.

| Dispatch | Branch loop | Mixed loop |
| --- | ---: | ---: |
| Initial direct dispatch | 101.78 (100.79–318.13) | 157.33 (156.43–196.58) |
| Full direct dispatch | 101.44 (100.67–116.19) | 131.52 (130.84–131.92) |
| Portable switch | 111.29 (110.84–111.84) | 141.71 (141.46–142.82) |

Full direct dispatch reduced mixed-loop time by 16.4% compared with the
initial dispatcher and 7.2% compared with the portable switch. The branch
loop changed by 0.3% compared with the initial dispatcher.

The firmware checks used the same CPU builds with the normal libretro core
linked into `firmware_game_tests` and LLE audio. The harness runs until its
gameplay and reset checks pass. These single samples include startup and
depend on the number of frames needed to reach each checkpoint.

| Game | Initial direct dispatch | Full direct dispatch |
| --- | ---: | ---: |
| 1nvader | 70.05 s | 62.42 s |
| Fifteen | — | 60.54 s |
| TinyBlocks | — | 134.47 s |

The expanded dispatcher passed all three tests. Fifteen registered two
active-audio frames during the move check. TinyBlocks registered 205
active-audio frames and reached game over, restart and reset.

The local TinyCircuits-Thumby-Games checkout was
`5e1c52ff246d55da4c63d656c778447bbe7ba2f8`. Firmware inputs from the pinned
Code Editor checkout had these SHA-256 fingerprints.

- `bootrom.bin` — `410efe8897a7c901e5b666d87787714c9782cf26a0ebf388865e1b0a26075f88`
- `ThumbyFirmware.uf2` — `210e5075ec393754632c1b1acdcee337f20768e6ab231249c6c09794097cf6e6`

## H700 bounded interpreter runs

The reference is `790f417`. The optimized build combines the cached timer
deadline, reduced board scheduling work and bounded register instruction
runs. A run stops before memory access, an exception or a wait. The board
also limits the run to the remaining instruction budget and the next clock
batch. A distant alarm permits a run. When the RTC is active, the board
advances it over the entire run before the next guest instruction can
observe the calendar.

Use `thumbulator_interpreter_benchmark` with
`THUMBULATOR_DIAGNOSTIC_LIBRETRO=ON` to time the production interpreter.
The separate `thumbulator_performance_tests` executable counts each opcode
and uses single stepping. Both execute 20 runs of 50,000 instructions.

The RG Cube XX used the conservative governor with MainUI stopped.
The static AArch64 executables used GCC 14.2 and
`-O3 -DNDEBUG -mcpu=cortex-a53 -mtune=cortex-a53 -flto`. The synthetic
results are medians of seven interleaved samples in milliseconds per million
instructions, including the first sample at the idle clock.

| Production workload | Reference | Bounded runs with RTC and alarm support |
| --- | ---: | ---: |
| Branch loop | 90.83 | 28.52 |
| Mixed register loop | 98.48 | 25.20 |
| Mixed loop with distant alarm | 118.21 | 25.77 |

The timer cache alone made little difference. In a separate six-run
diagnostic comparison the armed loop took 152.89 ms before the cache and
152.53 ms after it. The cache allows the scheduler to check a whole run
against one deadline.

An instrumented host run of the first 300 1nvader frames found the RTC
active on 14,780,061 of 14,913,791 scheduler calls. Initially only 143,911
of 15 million instructions ran in groups of two or more. Allowing RTC
advancement across register runs raised that count to 8,413,460 (56.1%).
The timing tests check the first RTC read after a second boundary and the
instruction count at an alarm interrupt.

The firmware harness used the same local games and firmware listed above
with LLE audio. Each cell is one elapsed time in seconds through the game's
checks and reset, including startup. These traces measure time to complete
the workload. They do not measure frame rate or establish run-to-run variance.

| Game | Reference | Register runs without RTC batching | Final | Time saved |
| --- | ---: | ---: | ---: | ---: |
| 1nvader | 52.88 | 57.74 | 40.91 | 22.6% |
| Fifteen | 51.48 | 54.96 | 40.22 | 21.9% |
| TinyBlocks | 116.51 | 123.74 | 106.62 | 8.5% |

All three traces passed. Fifteen and TinyBlocks retained their respective
2 and 205 active-audio frames. The intermediate slowdown shows the cost of
checking eligibility when almost every instruction takes the single-step
path. The next useful comparison is a JIT against this interpreter, using
the same game checkpoints and a separate count of time spent in memory and
peripheral handlers.

The host suite passed 32 of 36 checks outside the three game runs. The four
failures also occurred at the same assertions on the reference build:
`rp2040_unit` (framebuffer color), `rp2040_bootrom` (missing input),
`firmware_libretro` (option list) and `firmware_files` (invalid ROM).
The dispatch, clock timing and multicore checks passed with both direct
dispatch and the portable switch.

## Initial opt-in JIT blocks

The first native translator handled straight runs of `MOVS Rd, #imm` and
high-register `MOV`/`ADD` that do not touch PC. It now also translates
immediate `LSL`/`LSR`/`ASR`, immediate `CMP`/`ADDS`/`SUBS`, and low-register
three-operand `ADDS`/`SUBS`.
`rp2040_jit_tests` compares register state, flags, PC, fault instruction and
batch counts with the interpreter, including arithmetic edge flags and the
boundary where high-register ADD ends an interpreter batch. The focused test
passes on the native AArch64 host and under QEMU x86-64. The synthetic timing
table below predates the added arithmetic and shift operations and the larger
generated-code capacity.

`thumbulator_jit_benchmark` runs three synthetic 32-instruction streams for
6.4 million guest instructions per sample and reports the median of three
samples after warming the JIT cache. This isolates dispatch and register
execution; it excludes the board scheduler, peripherals and game code. The
Release build used GCC 14.2 with `-O3 -DNDEBUG -mcpu=cortex-a53
-mtune=cortex-a53 -flto`. It ran natively on an AArch64 Linux host, not on the
RG Cube XX.

| Synthetic stream | Interpreter | JIT | Speedup |
| --- | ---: | ---: | ---: |
| 32 MOVS | 29.477 ms | 7.152 ms | 4.12x |
| 32 high-register MOV | 42.324 ms | 4.019 ms | 10.53x |
| Mixed MOVS/high-register MOV | 37.699 ms | 5.744 ms | 6.56x |

The JIT equivalence and libretro option tests pass. Twenty-eight other host
suite tests passed. The remaining full-suite coverage is incomplete: three
known fixture/framebuffer failures remain, and the firmware libretro test did
not finish during this run. These synthetic results do not predict game-level
speedup. The latest Cube XX comparison used the same full firmware harness
path (startup, title, gameplay input, reset) with each backend. Both
real-game traces passed:

| RG Cube XX game trace | Interpreter | JIT | JIT / Interpreter |
| --- | ---: | ---: | ---: |
| 1nvader | 45.81 s | 65.53 s | 1.43x |
| Fifteen | 45.09 s | 65.55 s | 1.45x |

These are single elapsed-time samples, not medians, and the harness measures
completion time rather than frame pacing. Earlier paired samples were also
slower with JIT, though the exact times varied. The corrected expanded
translator remains about 43–45% slower on these traces. Profile translation
hit rate and time in translated versus fallback paths on a sustained game
trace before deciding whether to add more operations or change dispatch.

## JIT cache and fallback profile

A diagnostic RG Cube XX run counted JIT activity for the LLE firmware game
traces. MainUI was stopped. Each trace has a gameplay segment and a separate
reset-to-title segment; the table totals both. The counters add overhead, so
the elapsed times are not a clean performance comparison.

| Game | Translated instructions | Interpreted instructions | Cache hits | Compilations | Evictions |
| --- | ---: | ---: | ---: | ---: | ---: |
| 1nvader | 9,336,074 | 249,263,926 | 2,590,926 | 241,067 | 241,035 |
| Fifteen | 8,971,393 | 238,628,607 | 2,487,892 | 234,217 | 234,185 |

Only 3.6% of instructions were translated in either trace. For 1nvader,
54.2 million fallback calls started outside supported code sources, 93.5
million found fewer than three translatable instructions, and 97,444 had a
cached block longer than the current budget. Fifteen had 49.9 million,
97.7 million, and 103,730 respectively. There were no compilation failures.
Fallback calls count batches, not instructions. The current counters do not
measure time in each path; they identify where to focus further profiling.
The 16-entry replacement cache churns heavily, and its lookup and repeated
short-block scans affect many calls that ultimately execute in the interpreter.

Build the game harness with `-DTHUMBULATOR_JIT_PROFILE=1` in the C compiler
flags to print the counters when the JIT is destroyed. The counters are
process-wide and reset at destruction, so use one emulated instance at a time.

The cache now uses 256 directly indexed entries, and unsupported first
instructions bypass the cache lookup. A subsequent Cube XX run with the
same LLE game harness and MainUI stopped produced the following single
elapsed-time samples:

| Game | Interpreter | JIT, 16-entry cache | JIT, indexed cache |
| --- | ---: | ---: | ---: |
| 1nvader | 42.49 s | 65.53 s | 50.73 s |
| Fifteen | 42.17 s | 65.55 s | 50.78 s |

The old JIT results are from an earlier run, so differences include device
and run-to-run variation. The new JIT samples remain about 19–20% slower
than their paired interpreter samples. These timings do not separate the
effects of cache size, indexing, and early rejection.

To separate cache capacity and early rejection, a later Cube XX run used four
directly indexed cache variants on the same 1nvader LLE trace. Each result is
one elapsed-time sample, in the order shown:

| Cache entries | Early rejection | Time |
| ---: | --- | ---: |
| 16 | Off | 60.46 s |
| 16 | On | 61.15 s |
| 256 | Off | 51.49 s |
| 256 | On | 50.68 s |

The larger cache helped this trace. The small and inconsistent difference
with early rejection does not establish its effect. Run order and clock or
thermal variation may also affect the results. These variants all use indexed
lookup; the test does not isolate indexed versus linear lookup.

With the 256-entry cache and early rejection, diagnostic runs compiled 40,528
blocks for 1nvader and 38,319 for Fifteen, down from 241,067 and 234,217 with
the previous 16-entry linear cache. Total measured compilation time was
0.594 s and 0.552 s respectively. Sampling every 1,024th JIT attempt gave an
average of about 149 ns for 1nvader and 152 ns for Fifteen; this includes all
JIT checks, lookup, and translated execution when applicable. The corresponding
interpreter fallback samples averaged about 231 ns and 222 ns per fallback
batch. These timings include clock and instrumentation overhead, can suffer
from periodic sampling bias, and do not isolate lookup or establish the
individual contribution of each change.

For these experiments, compiler definitions `THUMBULATOR_JIT_CACHE_SIZE` and
`THUMBULATOR_JIT_EARLY_REJECT` override the defaults of 256 and 1. The timing
diagnostics sample attempts deterministically and use process-wide counters;
they are intended for single-instance experiments, not production telemetry.

A subsequent alternating 1nvader run with 256 entries measured 51.49, 51.56,
51.57, and 50.68 seconds, in the order rejection on, off, off, on. These
two samples per variant are insufficient to establish a small performance
effect. Revisit early rejection later; it is not a current optimization focus.

A separate diagnostic run sampled the indexed slot and tag/budget checks
every 1,024 JIT attempts, when an attempt reached the lookup. Across its two
trace segments, 19,767 lookup samples accumulated 1,746,122 ns, or about
88 ns per sampled interval. Each interval includes two clock reads and
instrumentation, so this is not the net cost of the lookup. The lookup
sample is also conditional on reaching the cache, and periodic sampling may
be biased. The diagnostic run passed its game trace.

The JIT now also translates SRAM code. Before executing a cached SRAM block,
it compares the current guest opcodes with the cached instruction sequence and
recompiles on a mismatch. This handles writes without requiring write-path
invalidation; it also adds work to SRAM cache hits. On the Cube, single JIT
samples after this change passed 1nvader in 56.78 s and Fifteen in 55.71 s,
versus earlier 256-entry samples around 51 s. The runs were not interleaved,
so they establish neither the exact regression nor its cause. Future work
should profile SRAM coverage and compare write-tracking approaches with this
correctness baseline. The interpreter remains the default.

An experimental cache of untranslatable short sequences measured 51.40 s for
1nvader and 50.99 s for Fifteen, within the earlier range, and was removed.
Increasing the native block cache from 256 to 1,024 entries measured 51.33,
49.92, 49.79, and 51.03 s in 256/1024/1024/256 order for 1nvader; one paired
Fifteen run measured 50.63 s (1024) and 50.87 s (256). The default remains
256 entries given the limited sample and increased memory footprint.

The SRAM-enabled JIT profile counted the opcode families that stopped a block
scan after at least one supported instruction. In the first 1nvader segment,
conditional branches (`d000` mask) stopped 3.34 million scans, register CMP
1.68 million, stack-relative stores 1.63 million, immediate word loads 1.43
million, register AND 1.10 million and register EOR 0.98 million. Fifteen's
first segment showed the same prominent families. Counts represent scans, not
dynamic executions or cache hits; memory and branch families remain limited by
the scheduler boundary. Based on these profiles, the JIT now supports register
CMP, AND and EOR in straight-line blocks.

Both Cube game traces passed with this coverage. Single non-interleaved JIT
samples were 60.91 s for 1nvader and 59.98 s for Fifteen, versus earlier
SRAM-enabled samples of 56.78 s and 55.71 s. This does not establish a
speedup, and timing variations and increased compilation work may contribute.
Next profile translated block execution, compilation churn and SRAM validation
with the new coverage before claiming a performance improvement.

## Register ALU coverage checkpoint

The next 1nvader candidate-ending profile found ORR (`4300`) at 65,998 scans
and BIC (`4380`) at 44,613. A later profile after adding those operations found
register ASR (`4100`) at 40,779 and MUL (`4340`) at 33,374. TST and CMN were
outside the reported top 20. The JIT now translates TST, CMN, ORR, BIC and MUL
alongside CMP, AND and EOR. These counters describe candidate scans stopped by
an opcode, not dynamic instruction counts or cache misses.

The expanded register operations pass differential tests on AArch64 and x86-64
emitters. On the RG Cube XX, the complete JIT firmware traces passed: 1nvader
took 62.55 s and Fifteen took 61.03 s. Interpreter controls from the same
harness took 40.76 s for each game. These single runs put the JIT at about
1.53x and 1.50x the interpreter time respectively; expanded opcode coverage
has not yielded a measured speedup yet. MainUI was stopped during each device
trace and resumed afterward.

The remaining frequent candidate endings are mostly branches and memory
operations. The next register-only candidates need flag-sensitive tests (for
example register shifts); memory operations need a helper path that preserves
bus and peripheral behavior. Repeat the target timing series before deciding
whether additional interpreter/JIT work has changed throughput.

## JIT cache capacity and live memory

The RG Cube XX ran one profiled JIT firmware trace each for 1nvader and
Fifteen at each direct-mapped cache capacity. MainUI was stopped for the runs.
The profiling build used the same H700 compiler flags at every capacity. A
shell sampler read the harness process's `VmRSS` and `Pss` every 500 ms; these
are sampled peaks, so short memory spikes may be missed.

| Slots | 1nvader | Fifteen | Peak RSS | Peak PSS | Compiles (1nvader / Fifteen) |
| ---: | ---: | ---: | ---: | ---: | ---: |
| 256 | 79.47 s | 82.19 s | 6.8 MiB | 5.7 MiB | 291,821 / 469,702 |
| 1,024 | 66.85 s | 68.37 s | 9.7 MiB | 8.6 MiB | 57,781 / 130,289 |
| 2,048 | 65.20 s | 65.67 s | 12.5 MiB | 11.4 MiB | 28,949 / 58,005 |
| 4,096 | 64.87 s | 64.84 s | 15.9 MiB | 14.8 MiB | 18,067 / 33,005 |

Increasing the cache from 256 to 1,024 slots cut block compilations and
evictions sharply and improved both traces by about 15 seconds, at a sampled
PSS increase of about 2.9 MiB. Moving from 2,048 to 4,096 slots gained less
than one second while using about 3.4 MiB more PSS. The default is now 4,096
slots to favor lower compile churn and the best measured runtime. Timings are
single samples from a profiling build and should be repeated before treating
the difference as stable.

## Benchmark reproducibility checklist

- Record the exact commit, core build flags, Boot ROM and UF2 fingerprints.
- Stop MainUI with `SIGSTOP` and resume it with `SIGCONT` after each run.
- Use one 30-second duration, one core file, and the same H700 CPU governor.
- Run idle/menu, 1nvader, Fifteen, TinyBlocks and one busy-peripheral workload.
- Capture wall time, CPU ticks, RSS, opcode-family counters and frame-pacing.
- Repeat at least five times and report median plus range, not a single value.

## Correctness fixes found by production game traces

Release AArch64 differential runs of the local 1nvader and Fifteen firmware
traces initially stalled before the title screen with JIT enabled. A temporary
per-block interpreter comparison exposed three state mismatches: the AArch64
SBC emitter extracted carry from bit 3 instead of bit 0, the x86-64 SBC emitter
used the no-borrow input as a borrow bit without inverting it, and the SP-based
address decoder left its subtract field uninitialized. The decoder now clears
instruction fields before decoding, and both SBC emitters follow the
interpreter's carry convention. Regression tests cover SBC with carry clear
and SP-relative ADD.

The focused JIT equivalence test passes on AArch64 and x86-64. The production
Release AArch64 game harness passes both games in both backends. One local
native AArch64 sample per backend measured the complete harness trace
(startup, gameplay input, reset and return to title):

| Game | Interpreter | JIT | JIT / Interpreter |
| --- | ---: | ---: | ---: |
| 1nvader | 9.92 s | 16.15 s | 1.63x |
| Fifteen | 10.01 s | 16.52 s | 1.65x |

These are single host samples, not Cube XX timings or medians. Behavior now
matches for these traces, but the interpreter remains faster. The Cube was
unavailable because the local ADB server could not open its socket; repeat the
paired production run on H700 before using these numbers to judge device
performance.

## Shared CPU dispatch and short flash blocks

The CPU checks interrupts and fetches the first opcode once per batch. The JIT
uses that opcode for cache lookup and translation. A fallback continues with
the same fetch. The cache also records short flash sequences that ended before
the instruction budget ran out. Flash invalidation clears these entries.

Two paired runs of the same native AArch64 Release game harness with LLE audio
and profiling disabled produced these elapsed times in seconds. The second
build moved decoding behind cache lookup and added a quick rejection for
memory transfers and indirect branches.

| Game | Interpreter, run 1 | JIT, run 1 | Interpreter, run 2 | JIT, run 2 |
| --- | ---: | ---: | ---: | ---: |
| 1nvader | 9.36 | 12.89 | 9.32 | 12.54 |
| Fifteen | 9.31 | 13.06 | 9.39 | 12.31 |

All traces passed. Compared with the preceding host samples, the final JIT
times fell by 22% and 25%. The interpreter also ran faster in these samples.
The final JIT took 34% and 31% longer than the paired interpreter runs.

## Early dispatch decisions

The next profile covered gameplay and reset combined. Compilation took 0.60 s
for 1nvader and 0.74 s for Fifteen. Each trace had about 24 million cache hits
and 137–139 million fallback batches. Sampling every 1,024 attempts gave the
following mean times in nanoseconds.

| Game | JIT attempt | Lookup | Fallback after attempt |
| --- | ---: | ---: | ---: |
| 1nvader | 92 | 50 | 58 |
| Fifteen | 97 | 49 | 57 |

Lookup is part of the attempt and only sampled when reached. Attempt time
includes the shared CPU checks and fetch. Fallback timing starts after the
attempt. The samples include clock overhead and may favor periodic paths.

The CPU now checks the first opcode and budget before calling the translator.
Standalone branches can run through their targets in the interpreter's batch.
One native AArch64 Release run per backend with profiling disabled passed both
traces. JIT elapsed time dropped by 14% and 11% from the preceding run.

| Game | Interpreter | JIT | JIT / Interpreter |
| --- | ---: | ---: | ---: |
| 1nvader | 9.39 s | 10.79 s | 1.15x |
| Fifteen | 9.45 s | 10.98 s | 1.16x |

## Branch chaining and cache collisions

The JIT now includes branches at the end of register blocks and follows
cached targets within the remaining scheduler budget. Profiles include
startup, gameplay and reset. The two-way cache keeps 4,096 slots and adds
2 KiB of replacement metadata.

| Game | Translated before | Translated after | Compiles with chaining, direct | Compiles with chaining, two-way |
| --- | ---: | ---: | ---: | ---: |
| 1nvader | 19.0% | 49.4% | 145,293 | 40,733 |
| Fifteen | 17.4% | 47.2% | 138,800 | 38,798 |

Native AArch64 Release runs without profiling took 11.87 and 11.99 s for
1nvader and 11.88 and 11.93 s for Fifteen. Both traces passed. The wider
coverage still costs about a second per trace compared with the preceding
JIT samples. Selecting the branch target directly from AArch64 flags took
12.17 and 11.95 s in the paired comparison. The dispatcher retains the C
condition check.

## Cache capacity with branch chaining

Two native AArch64 Release runs per game and capacity used the two-way cache
with profiling disabled. The second pass reversed the order. The host uses
16 KiB pages. Peak RSS and PSS are the largest process samples across both
games, read from `smaps_rollup` every 250 ms.

| Slots | 1nvader (s) | Fifteen (s) | Peak RSS (MiB) | Peak PSS (MiB) |
| ---: | ---: | ---: | ---: | ---: |
| 4,096 | 11.92–11.98 | 11.97–12.04 | 61.1 | 59.9 |
| 8,192 | 11.55–11.70 | 11.51–11.71 | 81.4 | 80.2 |
| 16,384 | 11.43–11.43 | 11.26–11.34 | 92.6 | 91.4 |

The larger caches helped both traces. Each compiled block occupies a page,
so a full 8,192-slot cache would use 128 MiB of code on this host and 32 MiB
with 4 KiB pages. The default now uses up to 8,192 slots with a 64 MiB cap
on executable mappings. The cap excludes metadata, emulator state and the
frontend. The sweep used explicit slot counts before the cache layout change.

## Stack transfers at JIT exits

An exit profile counted the next instruction when a translated batch ended
with budget remaining. Across gameplay and reset, SP-relative word loads
accounted for 10.20 million exits in 1nvader and 8.79 million in Fifteen.
All addressed SRAM. About 88% and 87% respectively followed a branch.

Native AArch64 Release traces with profiling disabled took 14.01 s and
14.66 s when standalone stack transfers were compiled. Restricting stack
transfers to the end of blocks with at least three register instructions
reduced those times to 12.21 s and 11.99 s. The preceding samples were
11.97 s and 11.95 s. Each timing is a single run.

The restricted path added 751,101 translated instructions in 1nvader and
650,164 in Fifteen, about 0.3 percentage points of coverage in each game.
The next opportunity is to handle stack loads at branch targets without
compiling one-instruction blocks. The block-end emitter was removed.

The JIT dispatcher now finishes an aligned SRAM stack transfer at an
uncached branch target when the budget permits. The transfer ends the batch.
The profile counted 5.95 million additional instructions handled by the JIT
path in 1nvader and 5.94 million in Fifteen. These transfers run in the
dispatcher, so the counters include them alongside generated instructions.

Two paired native AArch64 Release runs with profiling disabled used opposite
backend order. Both games passed.

| Game | Restored JIT (s) | With branch target transfers (s) | JIT path share |
| --- | ---: | ---: | ---: |
| 1nvader | 12.00, 12.00 | 11.85, 11.81 | 51.5% |
| Fifteen | 12.15, 12.07 | 11.73, 11.93 | 49.6% |

## Register-relative loads at branch targets

The dispatcher now handles word loads with immediate and register offsets
at uncached branch targets. Immediate loads permit unaligned SRAM reads.
Register offsets and XIP reads require word alignment. XIP must already be
ready. The transfer ends the batch.

Two native AArch64 Release pairs per game ran in opposite orders with
profiling disabled. Both games passed. A separate profile counted 4.54
million additional instructions on the JIT path for 1nvader and 4.52
million for Fifteen, including the dispatcher loads.

| Game | Stack transfers only (s) | With register-relative loads (s) | JIT path share |
| --- | ---: | ---: | ---: |
| 1nvader | 11.89, 11.84 | 11.41, 11.43 | 53.2% |
| Fifteen | 11.72, 11.84 | 11.35, 11.48 | 51.5% |

## Byte loads and word stores at branch targets

Three native AArch64 Release comparisons used the register-relative load
build as the control. Each pair used the same game trace with profiling
disabled. Times are control followed by experiment in seconds.

| Experiment | 1nvader | Fifteen |
| --- | ---: | ---: |
| Immediate and indexed byte loads and SRAM word stores | 11.45 → 11.60 | 11.45 → 11.55 |
| Immediate byte loads and SRAM word stores | 11.89 → 11.62 | 11.75 → 11.92 |
| Immediate byte loads only | 11.60 → 11.70 | 11.42 → 11.69 |

All traces passed. The experiments produced no consistent improvement across
the two games, so the dispatcher retains the previous transfer coverage.

## Calls, returns and register lists

The dispatcher handles BL, BX, PUSH, POP, LDM and STM at batch entry or
at an uncached branch target. Standalone transfers bypass block lookup.
All native AArch64 Release traces passed with profiling disabled. The two
final pairs used opposite run orders.

| Game | Before (s) | With all six (s) |
| --- | ---: | ---: |
| 1nvader | 11.47, 11.43 | 11.77, 11.75 |
| Fifteen | 11.35, 11.48 | 11.71, 11.85 |

The first implementation routed standalone transfers through the block
cache and took 12.15 s and 12.02 s respectively. Bypassing that call
recovered some time. The final dispatcher still costs about 3% on both
games. The next comparison should isolate the cost of returning to the
scheduler after calls and register-list transfers.

## Continuing after BL and BX

The dispatcher now follows calls and returns to cached blocks or safe
transfers within the remaining budget. Two native AArch64 Release pairs
with profiling disabled ran in opposite orders. All game traces passed.

| Game | Previous JIT (s) | Continued dispatch (s) | CPU batches avoided |
| --- | ---: | ---: | ---: |
| 1nvader | 11.78, 11.79 | 11.83, 11.61 | 5,156,570 |
| Fifteen | 11.64, 11.63 | 11.57, 11.51 | 5,038,726 |

Separate profiles counted CPU batch attempts across gameplay and reset.
Only 2,941 and 2,592 additional cache hits occurred respectively. Most
of the reduction came from combining dispatch work around transfers.
The timing changes are small relative to run-to-run variation.

## Continuing through stack frames

The exit profile found 2,186,764 PUSH targets after BL in 1nvader and
2,100,448 in Fifteen. After BX the most frequent target was an SP-relative
word load. The dispatcher now continues after validated PUSH and POP
instructions within a chain. Separate profiles counted fewer CPU batches
across startup, gameplay and reset.

| Game | Previous JIT (s) | Stack continuation (s) | CPU batches avoided |
| --- | ---: | ---: | ---: |
| 1nvader | 11.63, 11.62 | 11.50, 11.47 | 1,353,980 |
| Fifteen | 11.48, 11.75 | 11.42, 11.41 | 1,291,568 |

Both native AArch64 Release pairs passed with profiling disabled and
opposite run orders. The gains were small and varied between runs.

## Literal loads after branches and stack transfers

The dispatcher handles PC-relative word loads from boot ROM and ready XIP
at uncached targets. The load ends the batch. Two paired native AArch64
Release runs per game used opposite orders with profiling disabled.

| Game | Previous JIT (s) | With literal loads (s) | CPU batches avoided |
| --- | ---: | ---: | ---: |
| 1nvader | 11.64, 11.54 | 11.52, 11.41 | 1,163,327 |
| Fifteen | 11.46, 11.44 | 11.35, 11.30 | 1,111,434 |

Profiles counted about 250,000 literal loads immediately after PUSH per
game. Another 546,000 in 1nvader and 530,000 in Fifteen followed one
register instruction after PUSH. The corresponding counts for immediate
word loads were 592,000 and 576,000. These short sequences are candidates
for a shared dispatch path.

## Register moves between PUSH and a word load

Two sequences dominated the profile. In 1nvader, MOVS r5, #15 preceded
a literal load 545,892 times and LSLS r6, r2, #0 preceded an immediate
word load 576,858 times. Fifteen recorded 530,254 and 560,758 respectively.

The experiment checked the next opcode after PUSH and completed the move
and load in one batch. The first version fetched the load twice. The revised
version reused the fetched opcode. Native AArch64 Release timings in seconds
with profiling disabled were as follows.

| Version | 1nvader control → experiment | Fifteen control → experiment |
| --- | ---: | ---: |
| Initial | 11.57 → 12.07 | 12.02 → 11.98 |
| Single fetch, first pair | 11.49 → 11.39 | 11.70 → 11.36 |
| Single fetch, reversed order | 11.46 → 11.62 | 11.76 → 11.79 |

The results varied by run order. The experiment was removed.

Caching the two opcodes at XIP targets after PUSH avoided 2,238,930 CPU
batches in 1nvader and 2,175,420 in Fifteen. The dispatcher still read the
load value on every visit. Three paired native AArch64 Release runs with
profiling disabled gave these results in seconds.

| Game | Control | Cached sequences |
| --- | ---: | ---: |
| 1nvader | 11.45, 11.43, 11.63 | 11.31, 11.34, 11.71 |
| Fifteen | 11.44, 11.52, 11.31 | 11.87, 11.56, 11.57 |

All traces passed. The cached path slowed Fifteen in every pair and was
removed. The batch count alone did not predict elapsed time.

## Native block and lookup samples

Every 1,024th generated-block call was timed separately from sampled cache
lookups. Each row combines gameplay and reset in one native AArch64 diagnostic
run. Timing includes clock overhead, and the samples cover different paths.

| Game | Native calls sampled | Guest instructions per call | Native ns per call | Lookup ns per sample |
| --- | ---: | ---: | ---: | ---: |
| 1nvader | 48,531 | 2.64 | 55.5 | 47.6 |
| Fifteen | 45,276 | 2.58 | 55.2 | 47.1 |

The samples identify short generated blocks and lookup overhead as areas to
investigate. They do not isolate either cost from timer overhead.

An experiment cached one successor pointer per block, validating its PC and
updating the replacement state on each hit. Two paired native AArch64 Release
runs with profiling disabled produced the following elapsed times in seconds.

| Game | Control | Cached successor |
| --- | ---: | ---: |
| 1nvader | 11.43, 11.43 | 11.56, 11.45 |
| Fifteen | 11.34, 11.42 | 11.48, 11.46 |

Both game traces passed. The cached successor path was removed after it was
slower in both run orders.

An AArch64 emitter experiment omitted N and Z stores for an immediate MOVS
when the next instruction was another immediate MOVS. Two paired Release
runs, in opposite orders, produced these elapsed times in seconds.

| Game | Control | Reduced flag stores |
| --- | ---: | ---: |
| 1nvader | 11.71, 11.36 | 11.40, 11.38 |
| Fifteen | 11.32, 11.37 | 11.35, 11.27 |

Both game traces and the focused JIT equivalence suite passed. The timing
differences were inconsistent, so the experiment was removed.

## Frequently sampled native blocks

Sampling every 1,024th generated-block call during the two game traces
found that the most frequent blocks were two instructions long. The profile
grouped addresses by their low 17 bits, so address collisions are possible.
The listed opcodes are the last sequence observed in each group, and counts
should be treated as estimates rather than exact per-block totals.

| Low PC bits | Last observed instructions | 1nvader samples | Fifteen samples |
| --- | --- | ---: | ---: |
| 0x160da | CMP r3, r2; BNE | 2,684 | 2,732 |
| 0x16100 | ADDS r5, #1; B | 2,693 | 2,768 |
| 0x160cc | CMP r5, r3; BNE | 2,593 | 2,716 |
| 0x1f500 | CMP r3, #0; BNE | 1,132 | 1,080 |

The profile supports investigating flag handling for compare-and-branch
blocks. A prior experiment selected the branch target using AArch64 flags
and did not improve the game traces. The current profile adds evidence on
where that cost occurs, but does not isolate flag stores from branch and
cache dispatch overhead.

## AArch64 arithmetic flag materialization

The AArch64 emitter now uses CSET for each guest flag after arithmetic or
logical operations. This removes the NZCV register read and bit extraction
from that path while preserving the guest flag bytes.

Two paired native AArch64 Release runs per game used opposite orders with
profiling disabled. All traces passed.

| Game | Previous (s) | CSET flags (s) |
| --- | ---: | ---: |
| 1nvader | 11.73, 11.91 | 11.44, 11.40 |
| Fifteen | 11.84, 11.63 | 11.43, 11.26 |

The focused equivalence suite includes taken and untaken compare branches,
carry and signed overflow cases. These timings measure the complete game
traces and do not isolate flag-store cost from other runtime variation.

## AArch64 block PC updates

The AArch64 emitter writes the next guest PC from the block's cached entry
address and instruction count. This removes a PC load and addition from
each generated block. Conditional branches still resolve after the block.

Two paired native AArch64 Release runs with profiling disabled used opposite
orders. Both game traces and the focused equivalence test passed.

| Game | Previous (s) | Constant PC (s) |
| --- | ---: | ---: |
| 1nvader | 11.85, 11.58 | 11.60, 11.46 |
| Fifteen | 11.53, 11.86 | 11.37, 11.30 |

## Reusing arithmetic results

An AArch64 emitter experiment kept the previous arithmetic result in a host
register when the next arithmetic operation read the same guest register.
Two paired native AArch64 Release runs with profiling disabled used opposite
orders. Times are in seconds.

| Game | Control | Reuse |
| --- | ---: | ---: |
| 1nvader | 11.362, 11.399 | 11.351, 11.381 |
| Fifteen | 11.271, 11.221 | 11.279, 11.230 |

Both game traces and a targeted equivalence test passed. The timing changes
were small and inconsistent across games, so the experiment was removed.

## Interpreter fallback samples

The current JIT was profiled on native AArch64 using the 1nvader and Fifteen
LLE traces. Every 1,024th CPU batch was selected. The table combines samples
from startup, gameplay and reset and counts each interpreter instruction
executed in a selected batch. SRAM and XIP counts describe effective
addresses, not memory timing.

| Instruction group | 1nvader samples | Fifteen samples | Sampled SRAM / XIP |
| --- | ---: | ---: | --- |
| SP-relative word load | 17,842 | 16,688 | All SRAM |
| Immediate word load | 13,469 | 13,337 | 12,868 / 250; 12,374 / 467 |
| SP-relative word store | 9,953 | 9,815 | All SRAM |
| Register-offset memory, 0x5800 group | 9,090 | 8,514 | 2,911 / 6,124; 2,507 / 6,001 |
| Immediate word store | 3,294 | 3,210 | 3,034 / 0; 2,892 / 0 |

The 0x5800 group includes several load forms. Some non-SRAM addresses in the
immediate word groups require the mapped bus path. These are periodic samples
of batches, so they can be biased by repeated execution patterns. They show
frequency, not time spent in each instruction. Temporary counters were removed
after the runs.

## Word transfers after straight-line blocks

An experiment attempted one guarded word transfer after a translated
straight-line block when the instruction budget permitted. The dispatcher
checked the next opcode, completed a supported transfer, then returned to the
board. Two paired native AArch64 Release runs used opposite orders.

| Game | Control (s) | Transfer after block (s) |
| --- | ---: | ---: |
| 1nvader | 11.369, 11.352 | 11.407, 11.467 |
| Fifteen | 11.241, 11.309 | 11.424, 11.353 |

Both games and the focused JIT suite passed. The experiment was slower in
all four pairs and was removed. These runs do not isolate fetch and guard
costs from normal timing variation.

## Generated guarded word transfers

An AArch64 prototype appended a guarded SRAM word transfer to register blocks
of at least three instructions. A failed guard returned with the PC at the
transfer and the prefix already committed. The transfer ended the batch.

| Game | Control (s) | Generated transfer (s) |
| --- | ---: | ---: |
| 1nvader | 11.510, 11.266 | 11.588, 11.328 |
| Fifteen | 11.278, 11.275 | 11.440, 11.204 |

Both games passed in two native AArch64 Release pairs with profiling disabled.
The focused JIT suite and a guard-failure check passed. The results varied
and showed no consistent gain, so the prototype was removed.

## Scheduler and RTC samples

A temporary `THUMBULATOR_SCHEDULER_PROFILE` build timed every 256th board
run and timed each CPU batch within those runs. The normal batching rules
remained enabled. Clock calls and counters add overhead, especially to the
CPU portion. Samples include startup, gameplay and reset.

| Game and backend | Sampled CPU batches | Sampled CPU time | Sampled board-run time | RTC-active batches |
| --- | ---: | ---: | ---: | ---: |
| 1nvader interpreter | 602,510 | 46.23 ms | 83.48 ms | Not recorded |
| 1nvader JIT | 564,574 | 56.43 ms | 92.09 ms | 563,796 |
| Fifteen interpreter | 602,486 | 45.77 ms | 83.66 ms | Not recorded |
| Fifteen JIT | 561,477 | 54.91 ms | 90.62 ms | 560,722 |

A second JIT run counted 4,087 busy-peripheral batches in 1nvader and 46,478
in Fifteen. RTC activity accounted for nearly all batches requiring clock
work. The RTC, busy-peripheral and timer counts can overlap. CPU time includes
the clock call at each sample boundary; the remainder includes scheduling,
clock advancement and instrumentation. These are sampled wall-clock timings,
not production benchmarks. Temporary profiling code was removed.

## RTC divider fast path

The RTC now skips division when the accumulated source ticks are below the
configured divider. Fractional source-tick accumulation still occurs for
every advancement. Two paired native AArch64 Release JIT runs used opposite
orders and passed both game traces.

| Game | Control (s) | Fast path (s) |
| --- | ---: | ---: |
| 1nvader | 11.48, 11.92 | 11.35, 11.40 |
| Fifteen | 11.49, 11.43 | 11.25, 11.28 |

One paired interpreter run took 9.44 → 9.38 s for 1nvader and 9.45 → 9.34 s
for Fifteen. The RTC test checks that repeated fractional advances match one
combined advance. These host measurements do not establish H700 performance.

## RTC fractional tick fast path

For advances under one second with a normalized saved remainder, the RTC
combines fractional ticks and the existing remainder before division. Larger
advances and non-normalized remainders retain the previous calculation. The
state format and units are unchanged.

Three paired native AArch64 Release JIT runs per game used alternating
orders. All game traces passed. The first experimental samples were 15.78 s
and 16.34 s while their controls were 11.89 s and 12.00 s. The next two
pairs produced the following times in seconds.

| Game | Control | Fractional fast path |
| --- | ---: | ---: |
| 1nvader | 11.40, 11.31 | 10.87, 10.76 |
| Fifteen | 11.81, 11.27 | 11.30, 10.75 |

The initial outliers make the magnitude uncertain. RTC tests cover fractional
remainders and the one-second boundary. These are host timings, not H700
results.

An additional small-advance path replaced division with a threshold check
for advances up to 21 microseconds. Three stable paired JIT runs were slower:
1nvader took 11.03 → 11.12 s and Fifteen took 10.71 → 10.97 s and
11.02 → 11.25 s. An earlier 1nvader control took 15.77 s versus 10.92 s
for the experiment and was an outlier. Both game traces and RTC boundary
tests passed. The small-advance path was removed.

## RTC second boundaries

A temporary `THUMBULATOR_RTC_PROFILE` build counted RTC advances across each
complete game trace. The five delta columns group advances of 1, 2–21,
22–64, 65–999,999, and at least 1,000,000 microseconds, respectively.

| Game and backend | Advances | Second crossings | Delta groups |
| --- | ---: | ---: | --- |
| 1nvader interpreter | 153,084,928 | 263 | 114,624,368 / 38,449,120 / 11,440 / 0 / 0 |
| 1nvader JIT | 143,375,832 | 263 | 93,929,683 / 49,433,631 / 12,518 / 0 / 0 |
| Fifteen interpreter | 152,862,702 | 252 | 117,388,842 / 35,462,562 / 11,298 / 0 / 0 |
| Fifteen JIT | 142,425,894 | 252 | 97,016,208 / 45,397,812 / 11,874 / 0 / 0 |

Each trace included 22,854 inactive RTC calls. Calendar updates are rare,
while one-microsecond advances account for most calls. A production AArch64
experiment specialized that case with a threshold and subtraction. It passed
the RTC tests and both game traces. Two paired JIT runs per game produced
these elapsed times in seconds.

| Game | Control | One-microsecond path |
| --- | ---: | ---: |
| 1nvader | 11.02, 11.37 | 11.45, 12.04 |
| Fifteen | 11.71, 11.36 | 12.14, 10.81 |

The results were inconsistent and both 1nvader pairs regressed. The
specialization and temporary diagnostic counters were removed.

## Timer advancement without active alarms

An experiment updated the timer counter directly when no alarm was armed
and no timer interrupt was active. The full timer path handled all other
cases. Both game traces, the RTC test, the JIT equivalence test and the
focused clock timing test passed.

| Game | Control (s) | Timer shortcut (s) |
| --- | ---: | ---: |
| 1nvader | 11.13, 11.74 | 10.80, 12.20 |
| Fifteen | 10.99, 11.07 | 10.73, 11.08 |

These paired native AArch64 Release runs used opposite orders. The results
were mixed, so the shortcut was removed. The broad `rp2040_tests` binary
stopped at the previously reported framebuffer assertion at line 92.

## Deferred RTC advancement

The board run loop accumulates elapsed RTC time and flushes it before RTC
register accesses, reset-register writes, public RTC changes and every run
exit. Timer advancement remains immediate. Deferral is disabled when an
external reserved-register handler can observe the chip. The transient
accumulator is not serialized; the saved RTC fields are current on run exit.

Two alternating pairs of production native AArch64 Release JIT game traces
produced these elapsed times in seconds:

| Game | Control | Deferred RTC |
| --- | ---: | ---: |
| 1nvader | 12.45, 11.40 | 11.07, 11.15 |
| Fifteen | 11.54, 11.93 | 11.08, 11.02 |

All traces passed. These are host measurements, not H700 results. RTC tests
compare immediate and deferred state through register reads, writes and a
CPU-error exit, with both execution backends.

One additional interpreter pair per game, run without concurrent builds, gave
1nvader 8.86 → 8.63 s and Fifteen 9.02 → 8.49 s. Single pairs are not
enough to establish a stable interpreter speedup.

## Profile after deferred RTC advancement

A native AArch64 production JIT trace of 1nvader was sampled with
`perf record -e task-clock:u -F 99` after the deferred RTC change. The trace
passed in 10.70 seconds; 992 samples were captured without reported loss.

| Symbol | Samples |
| --- | ---: |
| `rp2040_step_batch` | 32.46% |
| `retro_run` | 18.15% |
| `thumby_machine_advance` | 12.60% |
| `rp2040_jit_try_block` | 12.00% |
| `execute_blocks` | 10.99% |
| `rp2040_rtc_advance` | 0.60% |

These are sampled self costs with compiler inlining, not a precise breakdown
of source-level operations. Native generated blocks appear as individual
anonymous JIT addresses, so their total and call relationships require
separate attribution. This host profile does not establish H700 costs. CPU
batch dispatch and JIT entry are candidates for further investigation.

A follow-up annotation of `rp2040_jit_try_block` attributed 119 samples to
that symbol. Its entry saves several registers and reserves 224 stack bytes;
the cache-hit and rejection paths both pay that cost. The short-block tag
load and the first cache-way validity load also appear among the most sampled
instructions. Individual instruction samples are sparse and subject to skid,
so this identifies candidates rather than establishing their cost. Splitting
cold compilation and allocation out of the cache-hit path is a possible
experiment; it must preserve SRAM validation and the existing rejection
policy and should be judged on production game timings.

A production experiment moved block compilation into a separate non-inlined
function so its temporary opcode buffer was absent from the cache-hit path.
The compiler also inlined JIT lookup into its caller. JIT equivalence and all
1nvader and Fifteen traces passed. Alternating native AArch64 Release runs
produced these elapsed times:

| Game | Control (s) | Compilation split (s) |
| --- | ---: | ---: |
| 1nvader | 10.80, 10.48 | 11.19, 10.87 |
| Fifteen | 10.34, 10.34 | 10.58, 11.05 |

Every experimental sample was slower than its adjacent control, so the split
was removed. Inlining and code layout changed along with the stack frame;
these timings do not isolate which change caused the regression. H700 was
not measured.

## JIT chain exit profile

Additional counters under `THUMBULATOR_JIT_PROFILE` classified exits from
`execute_blocks`. A diagnostic AArch64 run of each game included gameplay
and reset-to-title segments; counts below sum the two segments. Diagnostic
builds add overhead and do not measure production speed.

| Exit reason | 1nvader | Fifteen |
| --- | ---: | ---: |
| Translated block ended without a branch | 11,394,610 | 10,967,937 |
| Scheduler budget exhausted | 364,603 | 335,852 |
| Destination outside chainable code sources | 15,406,940 | 12,878,860 |
| Destination not cached or not handled | 6,594,296 | 6,281,934 |
| Single destination instruction completed | 14,199,443 | 14,014,850 |
| Cached block exceeds remaining budget | 277,751 | 269,152 |

Every source exit in these traces targeted SRAM. An experiment allowed
chaining to an already cached SRAM block after checking all its opcodes; an
uncached or changed target returned to normal dispatch. JIT equivalence and
both game traces passed. Production AArch64 timings were:

| Game | Control (s) | SRAM chaining (s) |
| --- | ---: | ---: |
| 1nvader | 11.03, 10.95 | 10.84, 11.01 |
| Fifteen | 10.90, 10.82 | 10.68, 10.83 |

These pairs do not demonstrate a reliable gain, so the experiment was removed.
The counters remain available for diagnosis; H700 was not measured.

## Continue after validated word loads

The most frequent completed destination instructions in the preceding
profile were word loads. For example, `LDR r3, [r4, #16]` and
`LDR r3, [sp, #8]` accounted for approximately 2.72 million and 2.70
million exits in the 1nvader trace. Exact-opcode counters are available
only in `THUMBULATOR_JIT_PROFILE` builds.

The JIT now continues within the existing scheduler budget after a word load
that was resolved against SRAM, boot ROM or ready flash. Peripheral accesses
and unsupported addresses still return to normal dispatch. A focused test
compares consecutive loads with the interpreter and checks the peripheral
boundary; the JIT equivalence test and all game traces passed.

| Game | Control (s) | Load continuation (s) |
| --- | ---: | ---: |
| 1nvader | 10.55, 10.68 | 10.13, 10.43 |
| Fifteen | 10.35, 10.41 | 9.97, 10.05 |

These alternating production AArch64 Release pairs improved by roughly 2–4%.
They do not establish performance on H700.

## SRAM page-generation experiment

A temporary build tracked a 64-bit generation for each 256-byte SRAM page.
Cached SRAM blocks recorded the generations covering their instructions;
CPU, JIT and DMA write paths updated the affected pages, including
unaligned and multiple-register writes. Counter wrap invalidated the JIT
cache. This prototype continued to use the existing dispatch policy and did
not add SRAM block chaining. Its JIT equivalence test passed, including the
existing CPU-write self-modifying-code cases, and both game traces passed.
DMA-modified code and save-state restoration were not separately tested.

| Game | Current validation (s) | Page tracking (s) |
| --- | ---: | ---: |
| 1nvader | 10.50, 10.13 | 11.62, 11.33 |
| Fifteen | 10.25, 10.47 | 11.04, 11.07 |

These alternating native AArch64 Release pairs were approximately 6–12%
slower with tracking. The prototype was removed. The public chip structure
also exposes the SRAM array, so direct external writes could bypass page
tracking; safe adoption would need an enforceable mutation interface or
additional validation. These results do not establish H700 performance.

## Whole-SRAM write generation

A temporary build used one 64-bit generation for all SRAM writes. Cached SRAM
blocks skipped opcode comparison when their recorded generation matched. A
write made blocks candidates for rechecking; if their opcodes still matched,
they were retained and their generation was refreshed. CPU, JIT and DMA
write paths advanced the generation. The existing JIT equivalence test and
both game traces passed. Direct writes to the public SRAM array remained an
unresolved correctness limitation of the prototype.

| Game | Current validation (s) | Global generation (s) |
| --- | ---: | ---: |
| 1nvader | 10.86, 10.84 | 11.77, 11.82 |
| Fifteen | 10.07, 10.39 | 12.16, 11.07 |

These alternating native AArch64 Release pairs were slower with the global
generation. A separate diagnostic run counted cached SRAM entries that
skipped validation versus entries rechecked after a write. The two game
segments are summed below. Diagnostic counters add overhead.

| Game | Validation skipped | Rechecked | Code changed |
| --- | ---: | ---: | ---: |
| 1nvader | 6,467,811 | 10,537,365 | 0 |
| Fifteen | 4,772,728 | 9,524,335 | 0 |

Ordinary writes therefore triggered many rechecks despite unchanged code.
The slower prototype was removed. H700 was not measured.

## SRAM code and write layout

A temporary `THUMBULATOR_SRAM_LAYOUT_PROFILE` build recorded SRAM writes from
CPU, DMA and JIT memory paths and marked bytes covered by compiled SRAM
blocks. The diagnostic game traces passed. Each game produced a gameplay
segment and a reset-to-title segment; counts below refer to the first segment.
Code pages are 256 bytes. A page counts as written after translation if any
byte in it was written after the first instruction on that page was compiled.

| Game | Translated pages | Pages written after translation | Recorded cache hits on those pages after their first write |
| --- | ---: | ---: | ---: |
| 1nvader | 94 | 5 | 95 |
| Fifteen | 79 | 5 | 221 |

For comparison, the runs recorded 8,527,365 and 7,098,534 SRAM block entries
respectively, including first compilation. The last column counts cache hits
only and classifies a block by its first page; it is not a count of invalidated
blocks or a complete cross-page safety check. In both runs, five pages had
writes after translation, including 66,246 byte-write operations to addresses
previously marked as translated instructions. A byte-write count includes
repeated writes and does not establish that values changed or that modified
instructions were later executed.

The first two 4 KiB regions, `0x20000000` and `0x20001000`, accounted for
7,783,662 recorded SRAM block entries in 1nvader and 6,608,481 in Fifteen;
none of their translated 256-byte pages was written after its first
translation in these traces. At 4 KiB granularity, however, all 16 regions
containing translated pages had writes somewhere in the region during each
segment, mostly before translation. The same two-game observation held in
the reset-to-title segments: five 256-byte pages were written after
translation, and their subsequent recorded cache hits numbered 7 and 5.

These results suggest small code pages are often stable after loading and
could motivate a selective tracking experiment. They do not establish the
provenance of SRAM instructions, cover all games, track external direct SRAM
writes or save-state copies, or prove immutability. The counters are
process-wide diagnostics, not production timings; they were removed after the
experiment. Actual guest writes to code must still invalidate or revalidate
cached instructions.

## Track only translated SRAM pages

A temporary build tracked 256-byte pages only after a block containing code
on that page was compiled. Writes to unwatched pages checked the page marker
but did not update a generation. Cached blocks recorded both endpoint page
generations and rechecked instructions if either changed. CPU, DMA and JIT
write paths handled writes spanning page boundaries. A generation overflow
invalidated the cache. Public direct SRAM writes remained an unresolved
correctness limitation.

The JIT equivalence test passed, including a temporary test in which a DMA
write changed an instruction on the second page of a cached block. Both
game traces passed. Two alternating production AArch64 Release JIT pairs
produced these elapsed times:

| Game | Current validation (s) | Tracked pages (s) |
| --- | ---: | ---: |
| 1nvader | 10.59, 10.05 | 11.95, 11.35 |
| Fifteen | 9.90, 9.92 | 11.06, 11.70 |

One interpreter pair per game took 8.55 → 10.39 s for 1nvader and
8.52 → 9.70 s for Fifteen. The prototype's write checks remained active with
JIT disabled; a JIT-disabled guard was not separately tested. All measured
pairs regressed, so the prototype and its temporary test were removed.
The measurements do not isolate page-check overhead from compiler and data
layout effects, and do not establish H700 performance.

## Continue after validated SRAM stores

The current exit profile's leading one-instruction exits were `STR` forms:
`0x9313` (`STR r3, [sp, #0x4c]`) and `0x900e` (`STR r0, [sp, #0x38]`),
followed by `STM`. The dispatcher already validates aligned SRAM destinations
before completing these operations. The JIT now continues within the remaining
budget after validated SP-relative stores and multiple-register transfers;
other mapped destinations still return to normal dispatch. Cached SRAM
blocks continue to undergo opcode validation after writes.

The JIT equivalence test and both game traces passed. Two alternating
production native AArch64 Release pairs gave:

| Game | Before (s) | Store continuation (s) |
| --- | ---: | ---: |
| 1nvader | 10.25, 10.24 | 10.10, 10.69 |
| Fifteen | 10.36, 10.67 | 9.95, 10.20 |

Fifteen improved in both pairs; 1nvader was mixed. The samples support
keeping this small continuation path provisionally, but do not establish a
reliable overall gain or H700 performance.

## Continue after safe byte and halfword loads

A profile of the current code found failed branch-target handling dominated by
XIP instructions. The leading exact opcodes were `0x5d5b` (register-offset
LDRB) and `0x780b` (immediate LDRB). The dispatcher now resolves byte and
halfword loads from SRAM and ready flash, including signed register-offset
forms. It keeps mapped peripheral addresses on normal dispatch and preserves
alignment rules.

JIT equivalence and both game traces passed. Two alternating native AArch64
Release pairs produced:

| Game | Before (s) | Byte and halfword loads (s) |
| --- | ---: | ---: |
| 1nvader | 10.09, 10.22 | 9.69, 9.69 |
| Fifteen | 9.94, 9.93 | 9.55, 9.64 |

Both games improved in both pairs, by roughly 3–5%. H700 performance remains
unmeasured.

## Coverage profile after byte-store continuation

A fresh `THUMBULATOR_JIT_PROFILE` run after byte-store continuation covered
startup, gameplay and reset-to-title for both games. Each `jit_profile` line
is one game segment; the first is gameplay and the second is reset. Diagnostic
counters add overhead. The translated share below is translated instructions
divided by translated plus interpreted instructions.

| Game segment | Translated | Interpreted | Translated share | Failed targets |
| --- | ---: | ---: | ---: | ---: |
| 1nvader gameplay | 88,493,543 | 44,756,457 | 66.4% | 4,349,790 |
| 1nvader reset | 87,394,678 | 43,455,322 | 66.8% | 4,310,427 |
| Fifteen gameplay | 79,202,028 | 52,547,972 | 60.1% | 4,121,711 |
| Fifteen reset | 78,368,327 | 42,931,673 | 64.6% | 4,090,589 |

Failed target handling was entirely in XIP and boot ROM. The leading opcodes
were ALU operations rather than memory accesses: `0x0016` (LSLS), `0x197f`
(ADDS immediate), and `0xe7e0` (unconditional branch). They occurred about
291k, 286k and 285k times in each 1nvader segment, and 283k, 278k and 277k
times in each Fifteen segment. `0x4660` (high-register MOV) followed at about
275k exits. The `STRB` opcode `0x7003` no longer appears among the leading
misses. Terminator scans still most often encountered register-offset word
loads (`0x5800` family), SP-relative loads (`0x9800`) and immediate word loads
(`0x6800`).

These are diagnostic host traces from before the later immediate-ALU, branch,
high-register and SRAM-chaining work. The top ALU and branch misses listed
here have since been addressed; see the current four-game comparison below.

## Current four-game JIT comparison

The authentic-game regimen now includes 1nvader, Fifteen, TinyBlocks and
Thumbdoku. TinyBlocks adds drop, audio, game-over and restart coverage.
Thumbdoku adds grayscale frame and palette-switch coverage; its grayscale test
can select either backend. All six current CTest entries passed, including the
JIT equivalence test and the Thumbdoku JIT trace.

Two production Release pairs were run per game on native AArch64 with GCC
14.2.0. The second pair reversed backend order. Elapsed time covers the game
test harness from load through its gameplay/reset checks. These are host
measurements, not H700 results.

| Game | Interpreter average (s) | JIT average (s) | Difference |
| --- | ---: | ---: | ---: |
| 1nvader | 9.554 | 8.024 | 16.0% faster |
| Fifteen | 9.581 | 8.219 | 14.2% faster |
| TinyBlocks | 26.271 | 25.895 | 1.4% faster |
| Thumbdoku | 10.229 | 8.827 | 13.7% faster |

The change allowing branch chaining into SRAM accounts for the largest
coverage gain. In the diagnostic TinyBlocks trace, translated instructions
increased from 134.15M to 149.89M, while interpreted instructions fell from
224.10M to 208.37M. The total remained 358.25M. Cached SRAM blocks are checked
against current opcodes on both direct entry and branch entry; a write between
calls clears a stale block before it can run.

The next TinyBlocks diagnostic trace identified immediate word stores and
indexed halfword loads as frequent continuation misses. Supporting these forms
raised translated instructions from 149.89M to 152.39M in the gameplay segment,
with an equal reduction in interpreted instructions. One native AArch64 Release
pair completed in 26.223 s on Interpreter and 25.615 s on JIT. The preceding
two JIT samples were 25.906 and 25.885 s; a single new sample does not establish
a repeatable speedup for this change.

The next TinyBlocks profile showed 48,208 misses at `0x80e2` (immediate
halfword store) and 33,016 at `0x509d` (indexed word store). Adding validated
SRAM continuations for those forms raised gameplay translated instructions
from 152,394,240 to 152,744,314, with the same reduction in interpreted
instructions. The production JIT game trace passed in 25.812 s, compared with
the preceding single sample of 25.615 s. This sample does not establish a
speed gain; the added coverage needs further production measurement.

The following TinyBlocks profile identified SIO reads at `0xd0000078` and
`0xd0000000` as frequent word-load misses. Direct JIT reads now return divider
status and active-core ID, values that remain stable during a CPU batch. The
focused branch-chain equivalence test and production TinyBlocks trace passed.
One native AArch64 Release pair measured 25.698 s on JIT and 26.192 s on
Interpreter; this single pair is not enough to establish a repeatable gain.
