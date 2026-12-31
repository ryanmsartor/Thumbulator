# Thumbulator performance

## SongOfMorus pacing investigation

On 2026-12-30, an AArch64 Linux host at `461f380` ran the authentic local
SongOfMorus and 1nvader sources with Tetracheilostoma. A temporary instrumented
frontend scheduled 60 ticks per second, measured `retro_run()` and worker CPU
time, and supplied A followed by up/down input to SongOfMorus. Temporary game
instrumentation confirmed the transition to gameplay and score changes. No
instrumented game files were added to the repository.

During three-second gameplay windows, the worker used 0.039–0.050 CPU seconds
and `retro_run()` averaged 0.085–0.100 ms. In the animated title it used about
0.5 CPU seconds per three seconds; idle 1nvader used about 0.03–0.04 seconds.
In a separate no-input run, SongOfMorus completed approximately 30 display
updates per 0.51 seconds. Tetra rounds the requested 60 FPS to a 17 ms update
interval, as does the pinned Thumby graphics implementation; this implies a
nominal maximum of roughly 58.8 game updates per second, distinct from the
frontend's reported rate.

A temporary RetroArch EGL swap probe on the same 60 Hz display, with VSync on
and audio disabled, measured approximately 59.5–60 swaps per second in
two-second windows after startup for SongOfMorus title and gameplay. The
gameplay run used a temporary source copy to trigger the start transition.
The user-observed approximately 52 FPS was not reproduced; these measurements
do not establish hardware accuracy or rule out frontend timing issues in other
conditions. The temporary probe and another existing RetroArch instance may
also have affected scheduling.

## Current execution backends

The JIT is the default backend. The interpreter remains selectable through the
libretro `CPU Backend` option as a reference and compatibility fallback. Its
computed-goto dispatch is enabled by `THUMBULATOR_DIRECT_THREADED` (default
`ON`); portable switch dispatch remains available for comparison and compiler
compatibility. Backend changes take effect when the frontend reports an option
update. Native emitters are available for AArch64, x86-64, and little-endian
ARMv7-A hosts with A32 support. The ARMv7 emitter is new; its performance on
real games has not yet been characterized. Unsupported guest instructions
continue in the interpreter.

The JIT cache is sized from the host page size and capped at 64 MiB of code
mappings. On 16 KiB page systems this gives 4,096 slots. SRAM blocks are
validated against guest opcodes before execution, including chained entry, so
self-modifying code does not depend on assumptions about games being
read-only.

## Corpus benchmarks

Journey3Dg grayscale exposure (host AArch64, compiler `-O2`): a single
300,000-sample mixed-pixel microbenchmark took 1.202 s before and 0.836 s
after iterating over lit bits. This measures the accumulator alone; it does not
establish an end-to-end speedup. Its firmware import reached the grayscale
driver around frontend frame 5,669, so the fixed guest-work budget remains a
separate startup and playback limitation.

A four-frame grayscale presentation average reduced the sum of
absolute pixel changes over 500 frames in a SnekePal run from 6,927,674 to
2,051,408. This includes game animation and depends on the input sequence; it
is not a hardware fidelity measurement. The filter can leave motion trails.
With six frames and sRGB encoding after averaging, the same run measured
1,607,950 pixel changes and brighter output; compare visually before treating
the brightness curve as calibrated.

TinyBlocks on the AArch64 host, production Release JIT with LLE audio: after
4,000 warmup frontend frames, 1,200 title frames took 2.929 s (about 410
frontend frames/s, uncapped). A separate scripted game-over and restart trace
took 25.66 s for 9,930 frontend frames. These runs do not measure interactive
input latency or establish real-time emulation speed. The current scheduler
advances one timer microsecond per step and allows up to 50,000 steps per
60 Hz frontend frame; guest time and work therefore need separate examination
before changing the budget to address responsiveness.

TinyBlocks input trace (Release, LLE, 60 Hz frontend): a saved gameplay state
was replayed with no input and with left or right held for 12 or 120 frames.
The two no-input replays matched. At offsets 0, 7, 31 and 63 frontend frames,
the first pixels differing from the no-input replay appeared after 69, 62, 38
and 42 frames respectively for long holds, identically on interpreter and
JIT. A 12-frame press produced no visible difference in the 180-frame window
at offsets 0 and 7, and differences at 38 and 42 frames at offsets 31 and 63.
Both directions matched in this trace. This measures a causal frame difference,
not the CPU's first GPIO read, physical controller latency, or a verified
piece movement; test results do not establish a hardware comparison.

An opt-in `THUMBULATOR_INPUT_TRACE` build traced the same JIT scenarios. For
the first two 12-frame presses, the guest never read the pressed GPIO before
release; long presses were first read 31 and 24 frontend frames after the
press. At the remaining offsets the read occurred in the first frame and five
frames after the press. The corresponding first visual differences occurred
roughly 36–38 frames after the GPIO read. In the first long-press case the
guest timer advanced about 1.59 seconds before the read. This trace is
instrumented and does not measure production execution speed.

A temporary production JIT experiment doubled `CORE_STEPS` from 50,000 to
100,000: the same four long-press trials differed visually after 19–32 frames,
and three of four short-press trials differed within the observation window.
This also doubled timer advancement per frontend frame and is not a valid
timing fix. A 200,000-step experiment failed during boot at XIP SSI address
`0x18000060`, demonstrating a further scheduling-granularity dependency.
Neither experiment changed the production worktree's budget.

The next scheduling model needs to advance emulated time and derive runnable
work from `clk_sys`, rather than scaling a fixed frontend work budget. The
former frequency helper reported 125 MHz for either PLL auxiliary source
without using the programmed PLL dividers; the helper now derives the output
from the modeled PLL registers, and PLL changes invalidate the clock cache.
The current `rp2040_clock_cycles_per_step` still truncates rates below 125 MHz
to zero and must be replaced before scheduling variable-speed games. The two RP2040 cores
share elapsed time; running both must not double peripheral time. Instruction
costs and stalls remain approximations and need explicit accounting, as do
fractional clock and timer ticks across frontend frames and save states.
In the instrumented TinyBlocks trace, the PLL registers held `refdiv=1`,
`fbdiv=120`, and post-dividers 6 and 5, yielding 48 MHz from 12 MHz, while the
previous clock helper reported 125 MHz. This confirmed that the game's frequency
request reached the modeled registers but not the old frequency calculation.

The early unbatched cycle-by-cycle scheduler was a useful comparison model,
but it was too slow to keep as a second scheduler. Its public run-for-time
entry point and differential harness have been removed. The low-level
single-cycle timing primitive remains private to the budgeted scheduler for
cases where batching is unsafe. Earlier measurements below that compare these
models are historical and are not current equivalence tests.

A cycle-budgeted scheduler batches safe CPU work across register operations,
direct branches, calls, and validated memory and
stack transfers. It advances the RTC and eligible free-running PWM in bulk,
and falls back to single-cycle timing for other peripheral, interrupt, and
multicore conditions. Its frequency conversion is cached until the guest
changes the clock. The native JIT handles eligible straight-line one-cycle
blocks that fit the remaining budget; other work uses the timing interpreter.
Libretro advances the scheduler once per 48 kHz audio sample, with input polled
once per video frame. The JIT path needs real-game performance measurement.

On the AArch64 host, a Release build ran each local game for a two-second
scripted warmup, then measured one emulated second with 48 kHz LLE audio
sampling and scripted button inputs. These single paired runs include four
checkpoint writes; they omit libretro presentation and frontend overhead.

| Game | Clock | Unbatched (retired) | Budgeted |
| --- | ---: | ---: | ---: |
| TinyBlocks | 48 MHz | 2.504 s | 0.990 s |
| 1nvader | 133 MHz | 3.045 s | 2.676 s |
| Fifteen | 133 MHz | 7.543 s | 2.795 s |
| Thumbdoku | 133 MHz | 3.434 s | 2.241 s |

All four machine/timing checkpoint sequences and audio hashes matched between
the two paths at the time. These are archived results from the retired
unbatched implementation, not current equivalence coverage or hardware timing
proof. TinyBlocks and Fifteen produced nonzero audio in the measured interval.
The local TinyBlocks timed test now exercises the budgeted scheduler directly.
Broader migration validation needs independent frame, audio, input, and
save-state expectations.

For the interpreter and JIT wall-time comparison, build the Thumbulator
benchmark and run:

```sh
cmake -S . -B build-perf -DCMAKE_BUILD_TYPE=Release \
  -DTHUMBULATOR_BUILD_LIBRETRO=ON
cmake --build build-perf --target thumbulator_frame_benchmark
python3 tools/thumbulator/benchmark_corpus.py build-perf/thumbulator_frame_benchmark \
  deps/thumby-code-editor /home/ry/Github/TinyCircuits-Thumby-Games \
  --warmup-frames 300 --frames 1200 > /tmp/corpus-wall-results.csv
```

For the three-backend CPU-time comparison, enable Tetra and build its
benchmark alongside the Thumbulator CPU benchmark on Linux:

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

Both runners select the Python file matching each game folder, or its sole
Python file. The wall-time runner reports elapsed seconds and the JIT's
percentage change relative to the interpreter. The CPU-time runner runs the
interpreter, JIT, and Tetracheilostoma, rotating their order between games. It
reports CPU seconds for each, JIT and Tetra reductions relative to the interpreter, and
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
equivalence or compatibility. Wall-time CSVs are not comparable to the
CPU-time matrix. Keep game files and generated results outside the repository.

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

On 2026-12-31, a temporary userspace sampling probe on the production AArch64
build attributed 989 of 1,552 sampled program counters to `execute_batch`,
311 to `thumby_machine_step_time_cached`, and 78 to its separate
`clocks_need_zero_time_advance` helper during a 1nvader run. The probe used a
1 ms process-CPU timer, included startup and warmup, and perturbed execution;
it was not included in the benchmark builds. Inlining that existing helper
removes a call in the one-clock fallback without changing its conditions.

Interleaved production JIT comparisons on the same host used GCC 14.2,
`-O3`, LLE audio, 30 warmup and 120 measured frontend frames, with no input.
The table gives mean process CPU seconds; two baseline/candidate pairs were
run for TinyBlocks and four for each other game, alternating their order.

| Game | Before | After | CPU reduction |
|---|---:|---:|---:|
| 1nvader | 5.5568 | 5.4760 | 1.46% |
| Fifteen | 5.8331 | 5.7569 | 1.31% |
| TinyBlocks | 2.6939 | 2.6949 | -0.04% |
| Thumbdoku | 3.6692 | 3.6603 | 0.24% |

Two additional interleaved interpreter pairs under the same conditions
measured 1nvader at 5.3465 s before and 5.3000 s after (0.87% less CPU), and
TinyBlocks at 2.5645 s before and 2.5607 s after (0.15% less CPU).

The four-game JIT arithmetic mean of 0.74% is small and host/workload
dependent; the latter two game results are within short-run variation. These no-input runs do
not establish gameplay or physical timing accuracy. The machine-time,
reset, save-state, clock-profile and timed-firmware tests passed. Scripted
three-second JIT runs of 1nvader and TinyBlocks also produced byte-identical
machine checkpoints and cumulative audio hashes against the preserved
pre-change build; these are model-equivalence checks, not hardware validation.

On 2026-12-30, before adding cycle-budget call and return continuation, two
interleaved Release runs per mode (30 warmup, 120 measured frames, no input)
compared JIT with the current interpreter. Mean CPU times in seconds were:

| Game | Interpreter | JIT | JIT CPU change |
|---|---:|---:|---:|
| 1nvader | 6.533 | 6.704 | +2.62% |
| Fifteen | 6.410 | 6.701 | +4.55% |
| TinyBlocks | 3.117 | 3.239 | +3.94% |
| Thumbdoku | 4.309 | 4.489 | +4.20% |

The arithmetic mean was 3.83% more CPU time for JIT. This short run establishes
neither input behavior nor game-state equivalence and predates the call/return
change; compare production builds again after validating that change.

On 2026-12-30, after call/return continuation, the timed firmware harness
ran the same four games in interpreter and JIT modes with scripted input.
All four machine-state checkpoint files matched byte for byte, including four
checkpoints during the final emulated second and cumulative audio hashes.
This checks the exercised traces, not every game state. The diagnostic JIT
profile counted `BX LR` (`4770`) 21,605–35,104 times per game and register
offset loads (`591b`) 14,396–22,156 times per game across the complete
three-second run; calls, stores and stack returns were also exercised. The
diagnostic counters include warmup and alter runtime, so their timings are not
production performance measurements.

On 2026-12-30, avoiding a second opcode fetch in the cycle-budget transfer
handler was tested with two interleaved production JIT pairs per game (30
warmup, 120 measured frames). CPU time changed by +0.01% for 1nvader, +0.09%
for Fifteen, +0.60% for TinyBlocks, and +0.32% for Thumbdoku; the mean was
+0.26%. The experiment was removed because this short comparison showed no
gain.

On 2026-12-30, a production `perf` sample of 1nvader showed substantial time
in single-clock scheduling and clock-frequency calculation. Reusing the
frequency cache in that fallback, while checking clock revision before each
guest clock, reduced JIT CPU time in two interleaved production pairs (30
warmup, 120 measured frames): 1nvader 6.714 to 6.056 s (9.81%), Fifteen
6.652 to 6.514 s (2.07%), TinyBlocks 3.251 to 3.206 s (1.38%), and Thumbdoku
4.454 to 4.439 s (0.35%). The arithmetic mean reduction was 3.40%. Full
machine checkpoints and cumulative audio hashes matched before and after for
the four scripted timed-firmware traces. These short timings are host-specific;
the optimization applies to both interpreter and JIT scheduling.

On 2026-12-30, production CPU profiles showed the budgeted interpreter's
out-of-line opcode eligibility check at approximately 15–27% of samples
across the four games. Forcing this existing check to inline reduced CPU time
in two interleaved production JIT pairs (30 warmup, 120 measured frames):
1nvader 6.105 to 5.551 s (9.07%), Fifteen 6.472 to 5.844 s (9.70%),
TinyBlocks 3.216 to 2.740 s (14.79%), and Thumbdoku 4.434 to 3.717 s
(16.17%). The mean reduction was 12.43%. Scripted timed-firmware machine
checkpoints and cumulative audio hashes matched the earlier baseline for all
four games. Results are host-specific; the compiler directive is supported by
GCC and Clang and affects the budgeted interpreter used by both backends.

After that change, two interleaved production runs per backend with the same
30-frame warmup and 120 measured frames produced these mean CPU times:

| Game | Interpreter | JIT | JIT CPU change |
|---|---:|---:|---:|
| 1nvader | 5.418 s | 5.547 s | +2.40% |
| Fifteen | 5.599 s | 5.864 s | +4.73% |
| TinyBlocks | 2.623 s | 2.748 s | +4.76% |
| Thumbdoku | 3.573 s | 3.743 s | +4.77% |

JIT used 4.16% more CPU on average. A separate production `perf` sample of
TinyBlocks attributed approximately 77% of samples to the budgeted
interpreter's `execute_batch` and 6% to its timed counterpart. This is a
sampling profile of whole-process CPU, including warmup; inline eligibility
work is included in `execute_batch`. JIT execution and lookup individually
accounted for much smaller shares. Investigate the budgeted interpreter's
hot instruction and eligibility paths before assuming JIT lookup dominates.

### Budgeted interpreter opcode profile (2026-12-30)

An instrumented build with `THUMBULATOR_BUDGET_PROFILE` counted executed
opcodes in the budgeted interpreter for 1nvader, Fifteen, TinyBlocks, and
Thumbdoku with JIT selected, 30 warmup and 120 measured frames. Counts include
initialization and warmup, exclude JIT and single-clock interpreter execution,
and are not production timing measurements. Across the four runs, the most
frequent 64-opcode groups were register CMP (`4280`, 48.55 million), BNE
(`d100`, 42.68 million), and LSL #0 (`0000`, 41.81 million), out of 784.41
million budgeted instructions. The broader stack-relative LDR family (`9800`
through `9fff`) accounted for 80.21 million instructions. The counters also
report modeled cycles per top-level opcode family.

The following candidates were compared one at a time using two interleaved
production JIT pairs per game with the same frame counts. CPU changes are
arithmetic means across games; negative values indicate less CPU time:

| Candidate | Mean CPU change | Result |
|---|---:|---|
| Direct register CMP handling | +0.05% | Removed; mixed results |
| Direct BNE handling | -1.15% | Retained |
| Direct LSL #0 handling, on top of BNE | -0.10% | Removed; within noise |
| Direct SRAM stack load, on top of BNE | +0.75% | Removed |
| Direct BNE cycle-cost handling, on top of BNE | +0.78% | Removed |

For the retained BNE path, interpreter-mode production pairs also reduced
CPU time by 1.16%, 1.38%, 2.71%, and 2.66% respectively for the four games
(1.98% mean). The JIT-mode reductions were 1.17%, 2.19%, 1.05%, and 0.18%.
All four scripted timed-firmware machine checkpoint files and cumulative
audio hashes matched the earlier baseline. Measurements are host-specific
and short; profiling and benchmarking each use separate builds.

On 2026-12-30, moving high-register eligibility checks before the BL and
multiple-transfer checks made the four-game JIT comparison slower: 1nvader
+1.39%, Fifteen +1.61%, TinyBlocks +2.65%, and Thumbdoku +1.65% CPU time
(1.83% mean), in two interleaved Release pairs with 30 warmup and 120 measured
frames. The ordering change was removed. Future dispatch changes should account
for the cost paid by other instruction classes, not just the targeted opcode.
Grouping those high-register cases behind one early opcode-class check was
also removed: two interleaved pairs gave +1.61%, -0.59%, +0.93%, and +1.94%
respectively (0.97% mean increase). Later samples varied substantially, so
this short run does not establish a precise effect.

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

Another diagnostic profile found direct conditional and unconditional
branches near the top of interpreter counts. A branch-dispatch path that
continued into cached code reduced interpreter fallback work in the short
diagnostic run, but two production repetitions per game were slower for all
four games: 1nvader +1.34%, Fifteen +2.31%, TinyBlocks +0.64%, and Thumbdoku
+1.30% (mean +1.40% slower; 30 warmup and 120 measured frames). The branch
path was removed. Keep the diagnostic-only interpreted-opcode histogram for
future profiling; branch frequency alone does not justify dispatch changes.

## JIT block cap comparison (2026-12-29)

Compared compile-time block caps of 16, 24, 32, 40, and 48 on 1nvader, using
two Release runs per cap with 300 warmup frames and 1,200 measured frames.
Order was reversed for the second pass. Peak RSS sampled across the benchmark
process and its worker stayed between 26.8 MB and 26.9 MB for every run.

| Cap | CPU time, two runs (s) | Mean vs 32 |
|---:|---:|---:|
| 16 | 69.467, 69.056 | -0.04% |
| 24 | 69.274, 69.704 | +0.29% |
| 32 | 69.069, 69.507 | baseline |
| 40 | 68.649, 69.109 | -0.59% |
| 48 | 69.143, 69.162 | -0.20% |

The measured runtime differences are smaller
than the run-to-run spread for most caps, so 32 remains the default. This is a
single-game result; it does not establish a corpus-wide optimum. Before
revisiting the cap, profile compiled block lengths and branch-chain lengths,
then work on extending the average chain if short chains are common.

Corrected cap-16 and cap-32 profiles included cycle-budget blocks and each
recorded 1,452 compiles and 129 evictions. Compiled blocks ranged from 1 to
15 instructions; all 2,764,414 continuation calls executed one cached block.
The earlier counts omitted cycle-budget blocks. Chain length counts cached
blocks per call and excludes interpreted instructions at block exits.

On 2026-12-29, a cycle-budget continuation experiment followed a direct
branch after a translated block and chained a cached target when its cycles
fit. A 1nvader Release run (300 warmup, 1,200 measured frames) took 69.142 s
CPU, versus 69.085 s before the change. This single comparison shows no gain;
the experiment was removed. Revisit with a different approach to branch and
cache overhead, and measure chain coverage as well as game runtime.

On 2026-12-29, caching the cycle-safety classification in each compiled block
instead of rechecking its opcodes on every hit yielded mixed results. Two
interleaved Release pairs with 30 warmup and 120 measured frames changed CPU
time by -0.28% for 1nvader, -0.51% for Fifteen, +0.84% for TinyBlocks, and
+0.66% for Thumbdoku (mean +0.18% slower). The experiment was removed; the
short measurement does not establish a small gain or loss.

On 2026-12-29, a 30-warmup, 120-frame profile of all four games found
conditional branches `d102` and `d017` most often after cycle-budget blocks;
returns and memory accesses also appeared frequently. A continuation that
executed a following conditional branch when its full cycle cost fit passed
the focused JIT and scheduler tests. Two interleaved Release pairs showed
CPU time changes of +0.15%, +0.06%, +0.03%, and +0.04% respectively for
1nvader, Fifteen, TinyBlocks, and Thumbdoku (mean +0.07% slower). The change
was removed; this short comparison shows no measurable gain.

## Scheduler correctness plan

Before expanding the cycle-aware JIT, establish the scheduler contract:

- Audit instruction, exception, memory and multicore timing against RP2040
  documentation and available hardware observations.
- Check ordering at timer, DMA, PWM, SPI, GPIO, clock-change and core-1
  boundaries, including when interrupts become visible.
- Validate audio and grayscale presentation at sample boundaries and retain
  fractional time and per-core stalls through save and restore.
- Compare batching with a test-only per-cycle driver, and add independent
  expected results and authentic-game traces. A shared timing primitive alone
  cannot establish physical timing accuracy.
- Once those boundaries are established, extend JIT coverage and benchmark
  JIT against the interpreter on representative games.

The initial audit found several model limitations. At clock rates below 1 MHz,
a single system clock can advance the machine beyond the requested audio or
frontend deadline; `ahead_microseconds` carries that time forward, but the
caller can observe device effects early. Defer this case: a search of the local
game corpus found 48 MHz as the lowest explicit CPU frequency request, and no
sub-1 MHz game workload is known. Direct register manipulation and games
outside that corpus remain possible; revisit if a real workload requires it.
Instruction effects occur on issue and exception entry does not have a modeled cycle cost.
Neither batching equivalence nor the current replay tests validate those
behaviors against hardware. Timer time is advanced in whole microseconds;
display and audio observations occur at sample boundaries. The RP2040
datasheet and Cortex-M0+ instruction summary are listed in
[SOURCES.md](SOURCES.md); further source review and hardware checks are needed
before treating individual costs or ordering as verified.

The scheduler unit test now compares the batched path with a test-only driver
that advances one clock at a time, including a JIT-eligible instruction run.
It checks machine state, time state and cycle counts around its existing timer,
RTC, PWM, multicore, SRAM and clock-change scenarios. Both paths share the
single-clock implementation, so this checks batching rather than hardware
accuracy.

The interrupt audit also corrected exception entry's return-mode value: it is
selected from the mode interrupted, before the active exception changes.
Focused tests cover thread and nested-handler entry and the modeled timer alarm
becoming pending at a clock boundary. Exception entry latency itself remains
unmodeled; these tests establish the current ordering, not hardware latency.

A focused DMA/SPI test now checks the current model's ordering with both cores
running: each core executes before DMA advances, DMA completion pends its IRQ
on both cores, and both can subsequently enter the handler. The budgeted path
matches the test-only single-clock driver through that transfer and checkpoint.
DMA currently approximates one byte per active channel per system clock; this
test does not validate transfer arbitration or timing against the RP2040.
The case also holds core 0 in a three-cycle PUSH when DMA completion pends its
IRQ: core 1 enters first, while core 0 waits for the PUSH stall to end. This
checks the modeled device ordering and per-core interrupt boundary.

At a modeled 48 MHz, a timer alarm test now checks that a pending IRQ waits
for a three-cycle PUSH to finish, with the interrupted PC saved for return.
Restoring a checkpoint taken during that stall reproduces the same machine and
timing state after interrupt entry. This verifies the model's ordering, not
physical exception-entry latency or bus timing.

The same stall case now places the RTC one source tick before its configured
rollover. RTC calendar advancement occurs on the instruction's first clock
while the timer IRQ is pending and the remaining PUSH stall is active. The
budgeted path matches the single-clock checkpoint, and save/restore reproduces
the subsequent interrupt entry. The accelerated RTC divider is for exercising
the boundary; it does not imply an RP2040 RTC register can be freely changed
while active.

A second alarm case runs a guest write that switches `clk_sys` to 48 MHz while
the timer remains active. Its alarm expires after the write; the batched and
single-clock drivers match in cycle count, saved machine state, interrupt
frame, and fractional timing after four microseconds. This checks continuity
across the scheduler's frequency-cache invalidation point, within the current
timer and clock model.

A separate two-cycle clock-divider store starts at 1 MHz and changes `clk_sys`
to 48 MHz. The first microsecond issues the store and leaves one instruction
stall clock; both scheduler drivers then consume that clock at the new rate and
match machine and fractional-time state. This confirms the current model's
frequency sampling at instruction issue and stall advancement boundaries.

The current timing table's covered branch, PC-write, register-list, and memory
access costs match the zero-wait-state Cortex-M0+ instruction summary. That
confirms the selected core costs against the architectural reference only;
RP2040 bus contention, peripheral wait states, and exception entry timing
remain outside the model.

Exception entry needs a fuller model before assigning it a fixed scheduler
cost. Arm gives 15 cycles as the zero-wait-state Cortex-M0+ worst case, while
the RP2040 datasheet says fixed latency depends on handler placement and other
bus masters. A handler-only delay would still expose the stacked frame too
early; accurate ordering needs stack-transfer progress and the relevant
late-arrival and tail-chaining behavior. Keep the current ordering tests, but
defer an entry-cost change until that model is specified.
Today, `rp2040_enter_exception` writes the full eight-word frame, changes the
active exception and PC, and returns before the next scheduler clock. A future
timing model therefore needs serialized per-core entry state, staged stack
writes and vectoring, plus explicit interaction with another core observing
SRAM. This is a scheduler architecture change, not a constant to add to the
current stall counter.

The implementation contract should keep interrupt acceptance distinct from
entry completion, track entry independently for each core, and advance stack
and vector bus activity while the other core and peripherals continue. It must
define when a higher-priority late arrival replaces the selected exception,
when tail chaining skips unstack/restack work, and what save states capture
mid-entry. JIT blocks must return at acceptance so the scheduler owns this
sequence. A zero-wait SRAM case can establish the first supported timing
profile; XIP and bus contention need separately stated timing assumptions.

The production audio cadence also runs through three 60 Hz frames in a focused
equivalence case. Across 2,400 intervals of 20 or 21 microseconds, both paths
match CPU cycles, machine state and fractional time; the intervals total
50,000 microseconds and the audio-sample phase returns to zero.

Deferred: revisit grayscale exposure accumulation after scheduler timing work
settles. It currently weights each display snapshot by the 20/21-microsecond
audio interval and renders once per frontend frame; compare its effective time
window and motion trails against the new frame cadence before changing it.

## Experiment log

- 2026-12-28 — Skipped N/Z flag stores for all but the final instruction in
  consecutive `MOVS` runs. The JIT equivalence suites and four selected game
  checks passed. Five interleaved JIT-only timing pairs per game (300 warmup,
  1,200 measured frames) compared the pre-change and post-change builds.
  Median change was +0.26% faster on average: 1nvader -0.92%, Fifteen +2.66%,
  Thumbdoku -0.64%, TinyBlocks -0.04%. The result was within run noise; the
  change was removed. Do not retry without a broader flag-store reduction or
  a measurement that resolves sub-percent differences.
- 2026-12-28 — Broadened JIT block continuation to every decoded non-branch
  opcode. JIT equivalence failed because translated blocks crossed the
  interpreter's scheduler batch boundary and reported extra steps. Restored
  the previous boundary logic. Do not broaden only the JIT continuation rule.
- 2026-12-28 — Continued chaining after safe `finish_target` operations,
  including memory operations. Existing JIT equivalence then failed at a
  branch-continuation case. Restored the prior transfer filter. Revisit only
  with an explicit shared batch-boundary model and focused tests for chaining.
- 2026-12-28 — Added a guarded NEON path for four-pixel RGB brightness
  scaling after shared palette lookup. Exhaustive palette/intensity/brightness
  checks passed on AArch64, and both libretro cores build there; the Thumbulator
  core also cross-compiles for ARMv7 NEON. A focused AArch64 kernel run of
  200,000 conversions of 2,880 pixels measured 4.07 s scalar versus 2.87 s
  NEON with matching output checksums. This does not establish a whole-game
  gain: default presentation often bypasses conversion, and no game-level
  benchmark with non-default brightness has been run yet.
- 2026-12-28 — Vectorized shared 2-plane framebuffer expansion in groups of
  eight horizontal pixels. On the AArch64 host, 200,000 complete 72x40 frame
  conversions measured 0.92 s scalar versus 0.29 s NEON with matching output
  checksums. The framebuffer unit test now checks every output pixel and row
  padding; it passes on AArch64, and the implementation cross-compiles for
  ARMv7 NEON. This kernel result still needs confirmation in full core/game
  workloads.
- 2026-12-29 — Added an exact integer-microsecond cadence helper for 48 kHz
  audio samples and used it in the timed firmware scheduler comparison. It
  distributes samples as 20/21 us intervals, carries phase in scheduler state,
  and a full 48,000-sample check sums to exactly one second.
- 2026-12-29 — Added a session-level audio-sample adapter that owns scheduler
  time and advances one sample interval through the budgeted scheduler. The
  timed firmware harness uses the same path.
- 2026-12-29 — Extended libretro save states to version 2 and included the
  session scheduler clock. Version 1 states remain loadable with a zeroed
  scheduler clock.
- 2026-12-29 — Routed libretro audio-sample advancement through the budgeted
  scheduler and removed fixed 50,000-step frame slices. Inputs remain sampled
  once per frontend frame; audio cadence is distributed across 48 kHz sample
  intervals. The synthetic libretro save/load test now checks deterministic
  continuation after restore. Targeted TinyBlocks and libretro save/load
  checks passed; this is not a full-corpus or hardware validation.
- 2026-12-31 — After budget eligibility accepts a load/store, reuse that
  decision to charge the ordinary two-cycle memory cost instead of calculating
  the effective address again in the timing helper. An exhaustive comparison
  over all 16-bit opcodes and 32 register/address/flag setups matched generic
  timing for 1,059,431 accepted cases, including 139,384 eligible memory cases;
  34,752 SIO-targeting cases were rejected. Two interleaved production JIT
  pairs (30 warmup, 120 measured frames) reduced CPU time by 4.92% for
  1nvader, 4.38% for Fifteen, 7.12% for TinyBlocks, and 6.03% for Thumbdoku
  (5.61% mean). Four authentic-game timed-firmware traces had byte-identical
  machine checkpoints and cumulative audio hashes against the prior build.
  Dispatch, JIT, timing, reset, save-state, and profile checks passed. The
  broader `rp2040_unit` test fails at its framebuffer byte assertion on both
  candidate and baseline builds.
- 2026-12-31 — Rewrote the conditional-branch eligibility range as bit-mask
  checks. The exhaustive opcode/cycle comparison passed, but two interleaved
  production JIT pairs (30 warmup, 120 measured frames) increased CPU time by
  0.70% for 1nvader, 2.27% for Fifteen, 1.78% for TinyBlocks, and 2.77% for
  Thumbdoku (1.88% mean). Restored the range checks; avoid this mask rewrite.
- 2026-12-31 — Grouped the simple cycle-driven peripheral flags in the
  one-clock scheduler check, avoiding a chain of short-circuit branches when
  those devices are idle. Five interleaved production JIT pairs (30 warmup,
  240 measured frames) reduced CPU time by 1.26% for 1nvader, 0.34% for
  TinyBlocks, and 1.35% for Thumbdoku; Fifteen was 0.08% slower (0.72% mean
  reduction). Machine-time and budget-cycle tests passed, and four authentic
  game timed-firmware traces had byte-identical machine checkpoints and audio
  hashes against the ungrouped build.
