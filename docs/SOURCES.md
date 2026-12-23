# Implementation sources

These resources concern the original monochrome Thumby, not Thumby Color.
License descriptions below apply to the linked material, not automatically to
other files in the same project. Check individual notices and dependencies
before copying, adapting, or distributing code, firmware, or assets.

## What is required?

The target is an accuracy-first libretro core for the original Thumby, using
the MicroPython runtime and library used by Thumby. The exact runtime build
and firmware distribution policy have not been chosen yet. Hardware
emulation has been selected as the execution strategy. The categories below
distinguish a required capability from a required copy of someone else's code.

| Source | Status for this target | Reason |
| --- | --- | --- |
| Canonical libretro.h | **In use** | Libretro API/ABI compatibility is mandatory; this particular header is not the only possible way to implement it, but the project has already imported it. Retain its MIT notice when distributing it or substantial portions. |
| Developing libretro cores | Optional reference | Helpful for implementing the mandatory interface; no documentation code needs to be included. |
| Skeletor | Optional reference | An example, not a required core; copying requires resolving its license. |
| Thumby specifications and API documentation | Optional reference | Accurate device and game-visible behavior is required for compatibility, but this particular documentation is not a dependency. |
| Thumby hardware design | Optional reference | Useful to model wiring and hardware revisions; no design files need to be distributed. |
| W25Q16JV flash datasheet | Optional reference | Describes the serial flash command used by the initial boot path; verify the exact fitted device. |
| RP2040 datasheet | Optional reference, subject to terms | Hardware-level emulation requires accurate CPU and peripheral behavior, not necessarily this particular document. Its stated use restriction requires review for emulator work. |
| Pico SDK and boot ROM source | Optional references | Useful for registers, boot sequences, and test programs; neither is intrinsically required by the core. |
| rp2040js | Optional reference | An existing emulator, not a dependency; it could inform or supply code if its license is observed. |
| Thumby Code Editor and API | **Required** | The original Thumby API library is required for accuracy and is provided by the Code Editor submodule. The rest of the editor is not itself required; check individual component terms before distribution or adaptation. |
| MicroPython | **Required** | Use the TinyCircuits MicroPython fork rather than substituting a different Python implementation. The selected revision is associated with a Thumby firmware image, but its exact build configuration and dependencies still need verification. |
| Thumby grayscale library | **Planned inclusion and support** | Include the library eventually and support games that use its four-shade display output; integration and distribution details remain to be decided. |
| littlefs | Conditional | Filesystem compatibility is needed if supporting images that use littlefs; linking this implementation is not mandatory. A game-level approach could use a different storage implementation. |
| Thumby C/C++ library | Optional reference | Helpful for native software compatibility; not needed in the core unless incorporated. |
| Thumby games | Optional test content | Representative programs are needed to verify compatibility, but no particular game or repository is mandatory. Do not redistribute games without the applicable permission. |

The hardware-emulation approach will need compatible firmware and filesystem
images. A user-supplied image does not itself establish that its contents may
be redistributed.

The initial implementation in [`src/core`](../src/core) supports one processor,
boot ROM, SRAM, and partial XIP flash access, the vector table offset register
(VTOR), the SIO core ID, divider, spinlocks and QSPI inputs, clock wake/sleep enable, partial
reference/system clock controls and disabled resuscitation control, system NMI
mask, chip-reset status, reset control, GPIO/QSPI pad and
QSPI control registers, partial XOSC and PLL configuration, partial XIP cache controls
and SSI transfers, USB endpoint address registers, a timer
counter, watchdog scratch and tick configuration registers, the TBMAN platform identity, and a small
subset of Thumb instructions.
The clock, NMI, VTOR and NVIC interrupt-priority registers store values but do
not yet control clock gating, interrupts, or exception handling; reset causes
are not yet modeled.
NVIC enable and pending registers track software writes only; peripheral
interrupt signals and exception delivery are not modeled. A step with an
enabled, software-pending interrupt and PRIMASK clear returns
`RP2040_UNSUPPORTED_EXCEPTION` instead of silently skipping the exception.
USB endpoint address registers store their documented writable fields and
reset to zero on USB or chip reset; they do not implement USB transfers,
endpoint processing, or USB interrupts. USB main control stores mode and
simulation-timing bits only while the controller is disabled; attempts to
enable it return an error. The write-only host start-of-frame counter stores
its 11-bit value; the read-only last-frame register remains zero while the
controller is disabled. SIE control stores EP0 buffering and interrupt
configuration; other SIE control functions return an error. No frame
generation is modeled. SIE status reads require a caller-supplied status
through `rp2040_set_usb_sie_status`; write-clear fields can be cleared, and
USB reset invalidates the supplied status. The caller must update it as
external conditions change. Host interrupt-endpoint enables are stored, but
do not initiate transfers. Buffer completion and endpoint stall/NAK status
remain zero because the controller cannot be enabled; writes clear their
already-clear flags. Writes to
the read-only buffer selector are ignored, but its reads remain unsupported
because its value is valid only for completed buffers. Endpoint abort requests
are stored while the controller is disabled; completion must be supplied with
`rp2040_set_usb_abort_done`. Abort changes and USB reset invalidate it; the
caller must update it as completion progresses. Supplied completion bits are
write-clear. Endpoint-zero stall-arm bits and host NAK poll delays are stored,
but packet processing and poll timing are not modeled. USB mux and power
override settings are stored without modeling physical connections or power
signals. PHY direct control, override and resistor-trim settings are stored; direct-control
reads require caller-supplied physical status via `rp2040_set_usb_phy_inputs`.
Changing these settings, the mux or power overrides invalidates PHY inputs and
SIE status. Atomic write aliases are supported for SIE control, subject to the
same restrictions as ordinary writes. The reserved register slot at offset `0x88` remains unmapped.
The firmware test separately explores the unverified assumption that a write
to that slot is ignored, then skips the unsupported controller-enable and
pull-up writes only to explore later execution. These are not evidence of a
working USB device.
Writes to the read-only raw interrupt register are
ignored; its reads are not yet modeled. Writes to the read-only masked
interrupt status register are likewise ignored, and reads remain unsupported.
Interrupt-enable and force bits are stored, but USB interrupt delivery and
masked interrupt status are not modeled.
USB DPRAM supports CPU byte, halfword and word accesses while the controller
is out of reset. Its initial contents and reset retention are unknown: reads
of bytes not written since initialization or USB reset return an error.
Access while USB is in reset is conservatively unsupported. USB hardware does
not yet modify DPRAM.
Other USB registers and atomic aliases remain unsupported.
USB reset completion is still caller-supplied.
The RTC divider, calendar setup fields, and force-not-leap-year bit are stored.
RTC enable and load
are unsupported; reads of control require caller-supplied active status via
`rp2040_set_rtc_active`. A control write or reset invalidates that status;
the caller must update it as conditions change. The clock and calendar are
not modeled, and other RTC registers remain unsupported. The conditional
firmware trace assumes the RTC has stopped after the disable request, then
skips the load and enable writes, assumes it is active, and supplies the
setup fields as a synthetic calendar. Calendar register reads require values
from `rp2040_set_rtc_calendar`; the caller must update them as the hardware
would, including any read-snapshot behavior. RTC control writes and reset
invalidate the supplied calendar.
Both PIO blocks accept writes to their 32 instruction-memory locations.
Their reset contents are treated as unknown; PIO execution, state machines,
and other PIO registers are not modeled.
GPIO bank control registers retain function selection and override fields,
but GPIO status, pin drive, peripheral connections and interrupts are not
modeled. SIO input reads apply input-enable and input-override settings to
physical pin levels supplied via `rp2040_set_gpio_inputs`. The caller must
update these levels when external or output conditions change; configuration,
output and pad changes invalidate them. SIO GPIO output and output-enable registers and their set, clear and
XOR aliases retain their values, without yet driving pins. GPIO bank reset
completion remains caller-supplied.
The conditional trace supplies synthetic GPIO levels while exploring the
firmware's hardware-ID detection; these are not a board model.
Both SPI controllers retain their clock prescaler and control configuration
while disabled. Enabling either controller returns an error; SPI transfers,
other registers and reset completion are not modeled.
Atomic write aliases are
supported for XIP cache control, the clock, NMI, reset control, GPIO/QSPI pads,
QSPI controls, XOSC control and startup, timer pause and watchdog scratch and
tick configuration registers, but not for
chip-reset status or timer counter writes; reads through those aliases are not
implemented. Reset control records all 25 peripheral reset bits, but asserting
the system-configuration reset after its release is unsupported because its
reset effects are not fully modeled. Reset completion for the GPIO pad bank,
QSPI pads and controls, and timer is treated as immediate; it does not imply
full peripheral functionality. For other released lines, callers must supply
their readiness bitmask with `rp2040_set_reset_done_inputs`; reading RESET_DONE
without it returns an error. Values for lines still in reset are masked off.
The caller controls those readiness values, including delays due to clocks;
they are cleared by `rp2040_reset`. The firmware test supplies ready bits for
its initial reset release as a test assumption, not a clock model. Most
peripheral reset effects and register interfaces remain unimplemented.
The 32 SIO spinlocks support claim-on-read, release-on-write and state reads.
Chip reset releases them. Only one processor is modeled, so contention and
simultaneous multicore arbitration are not simulated.
Timer ARMED reads as zero and disarm writes succeed because arming an alarm is
not yet supported; accesses to the alarm registers return errors. Timer
interrupt enables are stored, but do not generate interrupts.
The system and USB PLLs store control, power and divider registers and reset
their modeled state when their reset lines are asserted. Reset completion for
those lines is still supplied by the caller. Lock starts clear on reset;
configuration changes invalidate it until the caller supplies a new value with
`rp2040_set_pll_locked`. The caller must update lock status as source
availability changes; PLL frequencies and lock timing are not simulated. The
firmware test assumes both PLLs eventually lock.
Clock resuscitation remains disabled: the timeout field is stored, status
reports no resuscitation, and writes enabling, forcing, or clearing
resuscitation return an error. Clock failures and recovery are not modeled.
Reference and system clock control and divisor fields are stored, but their
sources, switching, divisors, and resulting clock rates are not simulated.
Peripheral, USB, ADC and RTC clock controls and their documented divisors
are likewise stored without simulating their effects. Their SELECTED registers
read as hardwired one. The undocumented `CLK_PERI` divisor slot remains
unmapped rather than assuming reserved-register behavior.
For exploratory firmware coverage only, the test manually resumes after one
read as zero and two ignored writes at that slot. This is an unverified
hypothesis, not core behavior or evidence of hardware behavior. The test then
assumes all released peripherals report reset completion.
Each reference or system SELECTED read requires a caller-supplied one-hot
value or zero through `rp2040_set_clock_selected`, even after reset; changing that clock's control
or resetting the chip invalidates the supplied value. The caller must update
it for changes in source availability or switch progress. The firmware test
supplies switching and selected values as assumptions, not a timing model.
XOSC control stores only the configurations `0x000aa0`, `0xfabaa0`, and
`0xd1eaa0`, covering the SDK's initialization and disable sequences; other
control values return an error rather than modeling invalid writes. Startup
configuration is stored, but oscillator startup and clock generation are not
simulated. XOSC status reads require the caller to supply STABLE, BADWRITE,
and ENABLED using `rp2040_set_xosc_status`; configuration changes and chip
reset invalidate those values. Dormant mode, the XOSC counter and status
writes are not implemented. The firmware test supplies an unstable and then
a stable status as an explicit test assumption, not a startup timing model.
Access to the modeled GPIO pad, QSPI, and timer registers while reset is
asserted returns an error. SIO QSPI input reads use the six physical levels
provided by `rp2040_set_qspi_inputs`, applying pad input-enable and QSPI input
overrides. Reads needing levels that have not been supplied return an error.
Levels persist across `rp2040_reset` but must be supplied again after
`rp2040_init`. The caller must resolve output feedback, pulls, external wiring,
and contention; these electrical behaviors, QSPI status and interrupts are not
modeled.

The XIP cache controller stores its control bits, including the rule that
powering down the cache disables it. Cache flush completes immediately and
status reports an empty streaming FIFO. Cache data, cache-as-SRAM, streaming,
cache aliases, and cache hit behavior are not modeled; unimplemented registers
and accesses return errors. Read-only byte, halfword, and word accesses to the
main XIP window are supported only for the second-stage bootloader's quad
continuous-read SSI configuration and within the attached 2 MiB image. They
read the image immediately without modeling cache state, bus stalls, or
per-read SSI timing; incorrect SSI or QSPI configuration returns an error,
even where real hardware might serve a cached hit.

The XIP SSI model supports 8-bit, mode-0 standard-SPI transmit/receive
transfers and the second-stage bootloader's specific `ebh` quad-read
configuration. Forced chip-select transfers remain instantaneous. Automatic
chip-select transfers use a 16-entry TX FIFO and one active frame; the caller
must advance them using `rp2040_advance_ssi`, in SSI input-clock cycles.
Each standard-SPI frame takes eight times the baud divider, and chip select
stays asserted while frames remain queued. The supported quad transaction
waits for its command and address/mode words, then takes 28 times the divider
and returns one 32-bit word, with the first flash byte in its most significant
byte. These are transaction-level approximations: CPU execution does not
advance SSI, and clock edges and receive sample-delay timing are not modeled.
The firmware test supplies one SSI clock per instruction as a test schedule,
not as a claim about actual CPU timing.

The caller can attach a read-only 2 MiB flash image with
`rp2040_attach_flash`; its buffer must remain valid while attached. The flash
starts in ordinary SPI mode and supports sequential read (`03h`) and status
register 2 read (`35h`), plus the eight-byte unique ID command (`4bh`).
Supply the unique ID in wire order with `rp2040_set_flash_unique_id`; it is
device-specific and unavailable from the flash image. The command consumes four
dummy bytes and errors if the ID has not been supplied or the host clocks past
its eight bytes. The ID survives chip reset but not image replacement or
`rp2040_init`. Supply status register 2 with
`rp2040_set_flash_status2`: it is not present in the flash image, and a read
without a supplied value returns an error. For a factory-default W25Q16JV
IQ/JQ variant, the QE bit is set, but the fitted component and its actual
status must be verified. The attachment and supplied status survive
`rp2040_reset`; `rp2040_init` and replacing the image discard the supplied
status. `ffh` starts an ignored transaction until chip select rises, as
needed by the boot ROM's exit sequence when already in SPI mode. The modeled
quad read requires QE and enters continuous-read mode when complete. That
mode survives chip-select deassertion and RP2040 reset; attaching an image
starts a new flash instance in ordinary SPI mode. The supported main-window
XIP reads use that continuous-read state. One eight-clock continuous-read
transaction with all four externally supplied data levels high and their
outputs disabled sets an exit mode; chip-select deassertion then restores
ordinary SPI. Continuing that transaction into dummy/data clocks is not yet
modeled and returns an error. To explore later execution only, the firmware
test skips three such transfers, assumes their discarded received bytes are
zero, and supplies a synthetic unique ID; these are not core behavior or
evidence of real flash data. Other continuous-read transactions and recovery
from QPI mode are not modeled and return errors.
Reset during an active quad transaction is unsupported because its
intermediate flash state is not modeled. Other commands and reads
beyond the image return errors. Deasserting chip select or resetting the
RP2040 ends the current transaction.

The caller still supplies physical QSPI input levels. When the flash is
selected, the model uses the supplied SD0 level if that output is disabled
and requires SD3 high; it drives SD1 during read data, and otherwise samples
the supplied SD1 level. Input-enable and input overrides apply to SSI receive.
The caller must avoid external contention; output pin waveforms are not
modeled. The quad transaction requires the QSPI pins to be connected normally,
with data inputs enabled and outputs not disabled. Received frames enter a
16-entry FIFO; disabling an idle SSI clears both FIFOs. Empty reads and FIFO
overflows return errors rather than modeling the corresponding hardware
conditions. A failed clock advance retains completed
frames and the failing frame, but does not apply the remaining requested
cycles. Changing QSPI controls, pads, or external input levels, disabling
SSI, and changing slave selection during an active automatic transfer return
errors. Other SPI modes, flash writes and erases, and SSI interrupts remain
unimplemented. Configuration writes while enabled also return errors.

The timer advances only when its caller supplies microsecond ticks using
`rp2040_advance_time`; instruction execution and clock sources do not advance
it automatically. Counter reads, staged writes, and pause are modeled, but
alarms, interrupts, and debug pause are not. TBMAN reports a hard-wired ASIC
identity, including while its reset bit is asserted. Watchdog scratch
registers initialize to zero and persist across `rp2040_reset`; the watchdog
timer and reset causes are not modeled. Watchdog tick ENABLE and CYCLES are
stored, but tick generation, phase, and clock timing are not modeled. Reads
of TICK require caller-supplied RUNNING and COUNT values via
`rp2040_set_watchdog_tick_status`; chip reset or a configuration change
invalidates them. Although the SDK's
[`watchdog_start_tick`](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/hardware_watchdog/watchdog.c)
notes that this tick also supplies the timer reference, this model's
`rp2040_advance_time` remains a separate caller-supplied input.
The single modeled core's SIO divider supports signed and unsigned operands,
result save/restore, READY and DIRTY. Each operand write restarts an
eight-system-clock calculation; callers advance it with
`rp2040_advance_divider`, independently of CPU execution. Result reads while
busy return an error because intermediate values are not modeled. Divide by
zero results are also not modeled and return an error when read; direct result
writes can restore them. The firmware test advances the divider by two system
clocks per instruction as a test schedule, not a CPU timing model. Divider
behavior and latency were checked against the Pico SDK's
[SIO register definitions](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/sio.h)
and [divider interface](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/hardware_divider/include/hardware/divider.h).
Register definitions and reset values were checked against the
[clock](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/clocks.h),
[XOSC](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/xosc.h),
[PLL](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/pll.h),
[system configuration](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/syscfg.h),
[chip-reset](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/vreg_and_chip_reset.h),
[reset controller](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/resets.h),
[USB registers](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/usb.h),
[USB DPRAM layout](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_structs/include/hardware/structs/usb.h),
[RTC registers](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/rtc.h),
[PIO registers](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/pio.h),
[SPI registers](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/spi.h),
[GPIO pads](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/pads_bank0.h),
[GPIO bank controls](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/io_bank0.h),
[QSPI pads](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/pads_qspi.h),
[QSPI control](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/io_qspi.h),
[SIO](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/sio.h),
[XIP cache control](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/xip.h),
[memory map](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/addressmap.h),
[processor registers](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/m0plus.h),
[SSI](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/ssi.h),
[timer](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/timer.h),
[TBMAN](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/tbman.h),
and [watchdog](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/watchdog.h)
headers from the Pico SDK revision pinned by MicroPython, including its
[Cortex-M0+ register definitions](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/m0plus.h). The clock
initialization sequence follows the SDK's
[clock implementation](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/hardware_clocks/clocks.c).
PLL initialization follows its [PLL implementation](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/hardware_pll/pll.c).
Barrier and spinlock usage follows its [synchronization header](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/hardware_sync/include/hardware/sync.h).
The XOSC startup
sequence follows its [XOSC implementation](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/hardware_xosc/xosc.c).
The supported XIP
configuration and boot exit sequence follow its
[Winbond second-stage bootloader](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/boot_stage2/boot2_w25q080.S)
and [exit helper](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/boot_stage2/asminclude/boot2_helpers/exit_from_boot2.S).
Unimplemented
accesses and instructions return errors; they are not yet modeled as hardware
exceptions. Thumb instruction encodings and behavior were also checked against
the MIT-licensed [rp2040js implementation](../deps/thumby-code-editor/rp2040js/src/rp2040.ts)
in the pinned Code Editor submodule. `MULS` retains the low 32 product bits,
updates N and Z, and preserves C and V; CPU instruction timing is not modeled.
Register-offset word loads use the same memory and alignment checks as other
word loads. Register-offset byte and halfword transfers, including signed
loads, use the existing memory and alignment rules. Register-controlled logical shifts use the low eight shift-count
bits and preserve carry when that count is zero. `UXTH` and `UXTB` zero-extend,
and `SXTH` and `SXTB` sign-extend, without modifying flags. High-register `ADD` preserves flags,
uses the pipelined PC, and aligns writes to SP or PC. High-register `CMP`
updates arithmetic flags and rejects unpredictable PC or low-register-only
encodings; the [Arm instruction reference](https://mikhailarkhipov.github.io/ARM-doc/A32/cmp_r.html)
describes the encoding (copyright Arm, all rights reserved; no code copied).
`ADCS` uses the incoming
carry and updates N, Z, C and V. Arithmetic right shifts sign-extend and
handle immediate and register-controlled shift counts. `DMB SY` advances as
a no-op while CPU memory accesses are synchronous and ordered; multicore
ordering and CPU timing are not modeled.
`SEV` sets the modeled core's event latch; `WFE` consumes it or enters a wait
that returns `RP2040_WAITING_EVENT` on subsequent steps until
`rp2040_send_event` supplies an event. Other event sources, including
interrupt-driven wakeup and signaling a second core, are not modeled. The
event latch's reset value is not assumed: `WFE` returns an input error until
an explicit event establishes it.
`MRS`, `MSR`, `CPSID i` and `CPSIE i` can read or change PRIMASK, but
interrupt delivery, privilege levels, and exceptions are not modeled.
Register `BX` and `BLX` accept only Thumb
targets and reject PC as the source. `MSR` supports only MSP; `STMIA` with
the base register in its list is not modeled. Byte and halfword accesses
support ROM and configured XIP reads, SRAM and USB DPRAM reads/writes, and
reads of SIO core ID; other narrow peripheral register accesses are unsupported.
On a multiword transfer error, completed transfers are retained but PC and base/stack pointer
writeback do not advance; hardware exception and restart behavior is not
modeled. Flash writes, full XIP and cache behavior, most peripherals, interrupts, the second
processor, CPU timing, and game execution remain unimplemented.

## Libretro

- [Canonical libretro.h](https://github.com/libretro/libretro-common/blob/0dba3604873f41c37cd166dfb700a335743cc343/include/libretro.h)
  defines the frontend/core API. The unmodified copy in
  [`src/libretro/libretro.h`](../src/libretro/libretro.h) is from libretro-common commit
  `0dba3604873f41c37cd166dfb700a335743cc343`; SHA-256:
  `c514c89581056191046860cba32d5a2ec61d694c7d054f08041cf0720a3c55f9`.
  **License:** MIT, with copyright and permission notice in the header itself.
  This license statement is specific to the header, not all of libretro-common.
- [Developing libretro cores](https://docs.libretro.com/development/cores/developing-cores/)
  explains the core lifecycle and points to examples.
  **License:** [MIT](https://github.com/libretro/docs/blob/master/LICENSE)
  for the documentation repository.
- [Skeletor](https://github.com/libretro/skeletor) is a minimal sample core and
  build setup. **License:** no repository-wide license was found; do not copy
  code without establishing permission. Its libretro-common submodule has its
  own licenses.

## Hardware and peripherals

- [Thumby specifications and API documentation](https://thumby.us/) describe
  the RP2040, 72x40 monochrome display, controls, sound, and programming API.
  See the [API reference](https://thumby.us/API/Get-Started/).
  **License:** the [website repository](https://github.com/TinyCircuits/Thumby-Website)
  has a [GPL-3.0 license file](https://github.com/TinyCircuits/Thumby-Website/blob/main/LICENSE);
  check individual assets and notices.
- [Thumby hardware design](https://github.com/TinyCircuits/ASM4008-TinyCircuits-Thumby)
  contains schematics and board revisions for wiring and components.
  The [current schematic](https://github.com/TinyCircuits/ASM4008-TinyCircuits-Thumby/blob/3e866e2bc1069ab494d4ac092ce753eb7e12ddcf/design_files/ASM4008.sch)
  associates the 16-Mbit SPI flash device set and part number AS-ITM-00628
  with W25Q16JVUXIQ, but its instantiated part value says AT24C512C. The exact
  fitted component therefore still needs independent verification.
  **License:** the [README](https://github.com/TinyCircuits/ASM4008-TinyCircuits-Thumby#license)
  says design files are CC BY-SA 3.0 and requires its notice on redistribution
  or derived designs; the repository also contains a GPL-3.0 license file.
  Check which terms apply to the particular material.
- [RP2040 datasheet](https://datasheets.raspberrypi.com/rp2040/rp2040-datasheet.pdf)
  describes the Cortex-M0+ processors, memory map, boot, and peripherals.
  **License/terms:** the datasheet identifies CC BY-ND 4.0, includes third-party
  material, and its legal disclaimer restricts use of its resources to use in
  conjunction with Raspberry Pi products. Review those terms for emulator work
  before relying on or redistributing it.
- [Pico SDK](https://github.com/raspberrypi/pico-sdk) provides register
  definitions and hardware examples. **License:** primarily
  [BSD-3-Clause](https://github.com/raspberrypi/pico-sdk/blob/master/LICENSE.TXT);
  check individual files and bundled dependencies.
- [RP2040 boot ROM source](https://github.com/raspberrypi/pico-bootrom/tree/ef22cd8ede5bc007f81d7f2416b48db90f313434)
  documents the boot-time
  [flash initialization and SPI transfers](https://github.com/raspberrypi/pico-bootrom/blob/ef22cd8ede5bc007f81d7f2416b48db90f313434/bootrom/program_flash_generic.c).
  **License:** [BSD-3-Clause](https://github.com/raspberrypi/pico-bootrom/blob/ef22cd8ede5bc007f81d7f2416b48db90f313434/LICENSE.TXT)
  for that source file; the repository has separately licensed files.
- [Winbond W25Q16JV-DTR datasheet](https://www.winbond.com/resource-files/W25Q16JV_DTR%20RevI%2005252026%20Plus.pdf)
  describes the 2 MiB device, its SPI read command, and signal behavior.
  **License:** copyrighted manufacturer documentation; no redistribution
  license was identified. Check applicability to the exact fitted variant.
- [rp2040js](https://github.com/wokwi/rp2040js) is an existing RP2040 emulator
  useful for understanding implementation approaches and testing.
  **License:** [MIT](https://github.com/wokwi/rp2040js/blob/main/LICENSE).

## Firmware, content, and compatibility

- [Thumby Code Editor](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor)
  contains an emulator, firmware images, and
  [Thumby API files](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/tree/master/CoreThumbyFiles/lib),
  including the modified SSD1306 display driver. The required API files are in
  the [`deps/thumby-code-editor`](../deps/thumby-code-editor) submodule's
  `CoreThumbyFiles/lib` directory. The submodule includes the whole editor
  repository, not just the library.
  **License:** repository [GPL-3.0 license file](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/master/LICENSE);
  some API files specify GPL-3.0-or-later, while the bundled
  [rp2040js](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/master/rp2040js/LICENSE)
  is MIT. Check each file, firmware image, and asset separately before reuse.
- [TinyCircuits' MicroPython fork](https://github.com/TinyCircuits/micropython)
  provides the required runtime and is included as the
  [`deps/micropython`](../deps/micropython) submodule. Its pinned revision
  `ef54c1377d35f2eaf35fb94f814df8c81a048239` is on the `thumby-1.19.1`
  branch. The Code Editor's `ThumbyFirmware.uf2` contains the build string
  `MicroPython v1.18-624-gef54c1377 on 2025-03-07`, which identifies the same
  short revision. This is evidence of a match, not proof of an identical build:
  configuration, local changes, toolchain, and dependencies still need
  verification. Its
  [upstream MicroPython project](https://github.com/micropython/micropython)
  is also a useful reference.
  **License:** primarily [MIT](../deps/micropython/LICENSE), with listed
  exceptions and third-party components under other terms.
- [Thumby grayscale library](https://github.com/Timendus/thumby-grayscale)
  is planned for eventual inclusion and compatibility support; it is not yet
  included. Its [`thumbyGrayscale.py`](https://github.com/Timendus/thumby-grayscale/blob/main/lib/thumbyGrayscale.py)
  uses a second-core thread, timed display updates, and contrast modulation to
  produce four shades on the monochrome OLED. Supporting it will require
  multicore execution and appropriate display and timing behavior; the
  library requires MicroPython 1.19.1 or later. Its README cautions that the
  flickering effect may be unsuitable for people with epilepsy.
  **License:** the library file states GPL-3.0-or-later; the repository
  includes the [GPL-3.0 license text](https://github.com/Timendus/thumby-grayscale/blob/main/LICENSE).
  Check other files and assets separately before distribution.
- [littlefs](https://github.com/littlefs-project/littlefs) documents and
  implements a flash filesystem relevant to MicroPython images.
  **License:** [BSD-3-Clause](https://github.com/littlefs-project/littlefs/blob/master/LICENSE.md).
  Verify the filesystem and version used by each firmware image.
- [Thumby C/C++ library](https://github.com/TinyCircuits/TinyCircuits-Thumby-Lib)
  is a reference for native programs and hardware interactions.
  **License:** its [license file](https://github.com/TinyCircuits/TinyCircuits-Thumby-Lib/blob/master/LICENSE.txt)
  states CC BY-SA 3.0 for all files and requires its notice on redistribution
  or derived designs.
- [Thumby games](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games)
  provide potential compatibility examples. **License:** no repository-wide
  license was found; games and assets may have different rights holders and
  terms. Check each game and obtain permission where needed before reuse or
  distribution.

The libretro header is vendored and the TinyCircuits MicroPython fork and
Code Editor are Git submodules. Initialize them with `git submodule update
--init`; additional nested dependencies may be needed for a particular build.
These sources do not grant permission to redistribute their contents beyond
their applicable licenses.

## Thumbulator license

Thumbulator's original work is licensed under GPL-3.0-or-later; the GPL
version 3 text is in [LICENSE.md](../LICENSE.md). Third-party material retains
its own licenses, and distribution obligations depend on what is actually
copied, linked, modified, or distributed:

- The imported MIT header, primarily MIT-licensed MicroPython, MIT-licensed
  rp2040js code, and BSD-3-Clause SDK or littlefs code can generally be
  incorporated into a GPL-3.0-licensed project, preserving the applicable
  notices and other conditions. Verify the exact MicroPython build and its
  non-MIT components separately.
- Copying or adapting GPL-3.0-or-later Thumby API code into the emulator would
  require a GPL-compatible distribution of the resulting covered work; an
  exclusively MIT-, BSD-3-Clause-, or Apache-2.0-licensed combined work would
  not suffice. [Apache's compatibility explanation](https://www.apache.org/licenses/GPL-compatibility.html)
  discusses the direction of Apache-2.0/GPLv3 compatibility.
- Shipping GPL-covered firmware or API files separately alongside the core is
  a different fact pattern from incorporating their code into it. Preserve
  their applicable notices and comply with their source and distribution
  obligations; whether the core is a separate work or part of a combined work
  depends on the actual integration and distribution. User-supplied firmware
  also does not by itself settle that question.
- CC BY-SA design files or library code, the RP2040 datasheet's restrictions,
  unlicensed examples or games, and bundled firmware/assets require separate
  review. Do not assume a software license selection overrides their terms or
  permits copying them.

Before distributing a build, identify the required MicroPython configuration
and dependencies, decide how to distribute the Thumby API/firmware, and assess
the exact files and their licenses. Seek qualified legal advice where needed,
especially for combined works or the datasheet's stated restrictions.
