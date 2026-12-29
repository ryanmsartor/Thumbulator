# Thumbulator performance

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

An experimental four-frame grayscale presentation average reduced the sum of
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

A reference time scheduler now exists outside the libretro execution path.
Its focused tests cover frequency changes during guest execution, shared
single/dual-core elapsed time, waiting processors and caller-restored fractional
state. It prioritizes timing correctness while avoiding some idle clock work.
Initially, a one-cycle-per-instruction
approximation caused a divider read to arrive too early. Modeling base costs
for common branches, memory accesses and stack operations lets the pinned
firmware reach a visible display after one second. Instruction side effects,
bus contention and exception timing remain approximate. This is not yet a
libretro implementation.

On the AArch64 host, an authentic TinyBlocks trace with the reference scheduler
reached the title after 1.28 seconds of emulated time. From one saved gameplay
state, replayed no-input frames matched and both a 12-frame and a 60-frame left
press first changed the image after five 60 Hz frontend intervals. Interpreter
and JIT produced the same observations. The complete initial test took 28.19 s
and 29.00 s of host time respectively. Caching the per-cycle time conversion
by clock revision reduced one subsequent JIT run to 20.88 s with the same
reported observations. These single runs include startup and several replayed
gameplay intervals; they are not a real-time throughput benchmark. The first
pixel difference is not a verified piece movement or a hardware comparison.

An instrumented one-second firmware profile showed time advancement on every
system cycle, including cycles with no elapsed whole microsecond. In two
interleaved Release JIT TinyBlocks pairs, skipping the no-op timer work reduced
the complete trace from 20.892/20.852 s to 18.556/18.587 s. Skipping the
otherwise empty clock call reduced a further pair from 18.574/18.543 s to
17.324/17.330 s. The same title and input observations matched in each run;
saved machine and reference scheduler states also matched byte-for-byte at the
end of the trace before and after both optimizations in interpreter and JIT
modes. These measurements include startup and replay and cover one game; they
do not establish real-time performance or general equivalence.
In a repeat of the instrumented one-second firmware profile, timer-advance
calls fell from about 167.6 million to 1.0 million. Most remaining sampled
time was in the per-cycle scheduler and CPU step path; instrumentation adds
overhead, so those shares guide investigation rather than production timing.
An additional experiment scanned and batched consecutive one-cycle register
instructions before each timer boundary. A Release JIT TinyBlocks run slowed
from 17.324 s to 19.768 s, so the experiment was removed. The scan and
per-cycle eligibility checks need a different design before revisiting it.

A subsequent experiment compiled and cached only straight-line register blocks,
executing them before the next whole-microsecond boundary when the other core,
cycle-driven peripherals and interrupts were inactive. Two interleaved Release
JIT TinyBlocks pairs took 17.328/17.324 s before and 23.617/23.667 s after.
Trying at most once per microsecond reduced the experimental time to 18.942 s
versus 17.347 s before (one pair). The focused timing test passed, but the
change was removed because it slowed this workload; complete state equivalence
was not established. Revisit cycle-aware JIT execution with a design that
amortizes eligibility and cache lookup across a longer interval, accounts for
peripheral and interrupt deadlines, and supports memory and branches safely.

Batching consecutive stalled cycles before the next timer tick was also
removed: one Release JIT TinyBlocks pair took 17.350 s before and 17.640 s
after. Separately, checking the one-cycle low-register instruction range first
in the timing decoder reduced two interleaved JIT trace runs from
17.337/17.314 s to 17.041/17.058 s (about 1.6% faster). One interpreter
pair improved from 16.527 s to 16.110 s (about 2.5%); more pairs would be
needed to establish the interpreter result. These are a single host and game
trace, not general throughput results. The final serialized machine and timing
states matched the prior scheduler in both modes.

A follow-up split the per-clock core dispatch while retaining the core 1
running check after core 0 executes, so a core 0 power-state write takes effect
on that clock. Two interleaved Release JIT trace pairs took 17.226/17.380 s
before and 16.874/16.961 s after (about 2.2% faster). A focused test covers
core 1 starting and stopping during the clock, and final TinyBlocks machine
and timing states matched the prior scheduler in interpreter and JIT modes.
The trace now uses 60 intervals totaling exactly one emulated second; in the
two post-change JIT runs, the no-input gameplay interval took 2.408/2.422 s
wall time (about 41% real time); one interpreter run took 2.328 s (43% real
time). This interval includes per-frame input and display snapshots but not libretro audio generation or frontend overhead; it
is not an end-to-end frame rate. Short and long input holds both first changed
pixels after five frames. The time scheduler is still not used by libretro.

The reference core-0 step now calculates its instruction cost from the opcode
already fetched for execution, rather than fetching it separately. The timed
and ordinary CPU variants share the same decoder; the ordinary production
libretro library was byte-for-byte identical to a build from the current
pre-change CPU source. In two interleaved Release JIT TinyBlocks runs, the
complete trace fell from 17.387/17.375 s to 15.641/15.743 s (about 9.7%).
The gameplay-only interval took 2.280/2.296 s after the change; the two
before measurements were 2.404/2.825 s, the latter an outlier. Input responses
and the final serialized machine and timing states matched in interpreter and
JIT modes. The reference path remains slower than real time and still needs
libretro integration and broader timing validation.

A cycle-budget experiment batched one-cycle register instructions across whole
microsecond boundaries when the timer, other core and peripherals could not
observe the intervening cycles. On one Release interpreter TinyBlocks pair,
the complete trace slowed from 16.598 s to 17.845 s. Checking eligibility only
after seeing a register instruction still took 17.599 s versus 16.332 s, and
including a final direct branch took 18.039 s versus 16.462 s. These prototypes
were removed; they did not establish full state equivalence. Revisit with
longer useful blocks and less frequent eligibility checks, not the same short
register-only batching strategy.

A diagnostic interpreter profile of the full TinyBlocks trace counted 427.6
million system clocks: 170.5 million stalled clocks, 257.1 million issued
instructions, and only 1,298 waiting clocks. Approximately 40.8% of issued
instructions were low-register operations, 33.7% memory operations, and
20.4% branches. Of the observed low-register runs, 65% contained one
instruction and 20% contained two. The second core was inactive; cycle-driven
peripherals were busy on about 31% of clocks. These are diagnostic counts for
one trace, not production timings or corpus-wide estimates. A separate
experiment coalescing instruction stalls across timer ticks when no device,
interrupt or second core could observe the intermediate clocks slowed one
Release JIT trace from 15.616 s to 17.052 s and was removed. A useful budgeted
engine will need to amortize event checks across memory, branches and stalls,
while preserving their timing and effects.

A separate experimental cycle-budgeted scheduler now batches safe CPU work
across register operations, direct branches, calls, and validated memory and
stack transfers. It advances the RTC and eligible free-running PWM in bulk,
and falls back to the reference for other peripheral, interrupt, and multicore
conditions. Its frequency conversion is cached until the guest changes the
clock. The budgeted CPU currently interprets its safe batches even when the
JIT backend is selected; the JIT is used by the reference fallback. This path
is not wired into libretro.

On the AArch64 host, a Release build ran each local game for a two-second
scripted warmup, then measured one emulated second with 48 kHz LLE audio
sampling and scripted button inputs. These single paired runs include four
checkpoint writes; they omit libretro presentation and frontend overhead.

| Game | Clock | Reference | Budgeted |
| --- | ---: | ---: | ---: |
| TinyBlocks | 48 MHz | 2.504 s | 0.990 s |
| 1nvader | 133 MHz | 3.045 s | 2.676 s |
| Fifteen | 133 MHz | 7.543 s | 2.795 s |
| Thumbdoku | 133 MHz | 3.434 s | 2.241 s |

All four machine/timing checkpoint sequences and audio hashes matched between
the two paths; TinyBlocks and Fifteen produced nonzero audio in the measured
interval. Separate JIT-enabled TinyBlocks and Fifteen traces also matched
in an earlier build. These results show promise, not hardware timing equivalence or an end-to-end
frame rate. The original TinyBlocks gameplay replay still first changed pixels
five frames after either a 12-frame or a 60-frame press.

To repeat the audio-sliced differential comparison for local games:

```sh
python3 tools/thumbulator/compare_timed_schedulers.py \
  build/firmware-release/firmware_timed_tests \
  deps/thumby-code-editor/bootrom.bin deps/thumby-code-editor/ThumbyFirmware.uf2 \
  deps/thumby-code-editor/CoreThumbyFiles/lib/font5x7.bin \
  /home/ry/Github/TinyCircuits-Thumby-Games/TinyBlocks/TinyBlocks.py
```

Pass `--jit` to enable JIT on both traces. The tests use local game files and
store comparison checkpoints only in a temporary directory.

For the interpreter and JIT wall-time comparison, build the Thumbulator
benchmark and run:

```sh
cmake -S . -B build-perf -DCMAKE_BUILD_TYPE=Release \
  -DTHUMBULATOR_LIBRETRO_EXPERIMENTAL=ON
cmake --build build-perf --target thumbulator_frame_benchmark
python3 tools/thumbulator/benchmark_corpus.py build-perf/thumbulator_frame_benchmark \
  deps/thumby-code-editor /home/ry/Github/TinyCircuits-Thumby-Games \
  --warmup-frames 300 --frames 1200 > /tmp/corpus-wall-results.csv
```

For the three-backend CPU-time comparison, enable Tetra and build its
benchmark alongside the Thumbulator CPU benchmark on Linux:

```sh
cmake -S . -B build-perf -DCMAKE_BUILD_TYPE=Release \
  -DTHUMBULATOR_LIBRETRO_EXPERIMENTAL=ON \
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
  and a full 48,000-sample check sums to exactly one second. The production
  libretro loop still uses fixed CPU-step slices; wiring this clock into that
  loop and its save states is the next migration step.
- 2026-12-29 — Added a session-level audio-sample adapter that owns scheduler
  time and dispatches each sample interval to either the cycle reference or
  budgeted scheduler. The timed comparison now uses this adapter. Libretro
  routes its sample slices through it in legacy-step mode, preserving existing
  behavior while centralizing the wait/advance loop. Build-only validation
  passed; differential execution is deferred to the next checkpoint.
- 2026-12-29 — Extended libretro save states to version 2 and included the
  session scheduler clock. Version 1 states remain loadable with a zeroed
  scheduler clock. The runtime still uses legacy-step mode. Build-only
  validation passed; save/load tests are deferred until the next checkpoint.
