# Thumbulator performance plan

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

1. `test(thumbulator): add performance baseline counters`
2. `perf(thumbulator): cache clock scheduling ratios`
3. `perf(thumbulator): gate idle peripheral and display work`
4. `perf(thumbulator): batch idle clock advancement`
5. `ci(release): tune Thumbulator ARM release builds`
