# Architecture and implementation

The target is the original monochrome Thumby, not Thumby Color. This project
has two independently buildable libretro cores:

| | Thumbulator | Tetracheilostoma |
| --- | --- | --- |
| Approach | Emulate RP2040 and board hardware and execute firmware | Execute game Python on a host-built MicroPython runtime with Thumby API adapters |
| Content | Complete `.uf2` flash image or single `.py` game, plus a boot ROM | Trusted `.py` source |
| Runtime | Emulated CPU and peripherals in the core | MicroPython in a separate worker process |
| Display and sound | Emulated SPI display; approximate PWM audio | High-level framebuffer and approximate synthesized tones |
| Current status | RP2040 firmware and board emulation ([game results](GAME_COMPATIBILITY.md)) | Host MicroPython Thumby adapters ([game results](GAME_COMPATIBILITY.md)) |
| Save states | Versioned Thumbulator machine checkpoints | Unsupported |

Neither core is a substitute for the other. Tetracheilostoma does not boot
firmware or emulate hardware accesses, timing, native/Viper execution, inline
assembly, or multicore behavior. Thumbulator aims to execute the firmware
itself, but hardware emulation is incomplete. Both builds and metadata are
separate; save-state formats are core-specific.
See [SOURCES.md](SOURCES.md) for provenance, licenses and distribution caveats.

Thumbulator checkpoints have deterministic reset semantics: RP2040 reset clears
fault fields and volatile SSI/flash transaction state while preserving attached
flash contents, backing pointers, status registers and unique ID. The dedicated
`rp2040_reset` test verifies those invariants. Format details follow below.

## Shared

### Interfaces and components

Both cores target libretro, accept port-zero joypad directions and A/B, and
output a 72x40 XRGB8888 image at 60 Hz and 48 kHz audio. Both report errors
for unsupported execution rather than claiming broad compatibility. Thumbulator
supports versioned machine checkpoints; Tetracheilostoma does not support save
states or cheats.

The common [`framebuffer`](../src/shared/thumby/framebuffer.h) stores pixels in
vertical pages, supports drawing and conversion to XRGB8888, and is used by
the native display adapters and firmware display snapshots. The common
[input adapter](../src/shared/libretro/input.c) maps libretro buttons to Thumby
buttons and publishes the same controller and input descriptors for frontend
remapping in both cores. R2 requests hold-to-fast-forward through frontend
overrides, without taking ownership of an already-active fast-forward. The
shared [tone renderer](../src/shared/thumby/tone.c) is used by the native core;
the firmware core instead approximates the PWM-driven buzzer.

Shared utilities do not imply shared execution, filesystems, controller
semantics, or state. Keep RP2040-specific components separate from the
high-level API adapters, and share additional code only where behavior agrees.
Performance and compatibility differences still need measurement.

Source and test trees are each organized into `shared`, `thumbulator`, and
`tetracheilostoma` directories. Core-specific libretro frontends and runtime
code live with their respective core; shared libretro interfaces and Thumby
utilities live under `shared`. Thumbulator separates the RP2040 model,
board, and external devices; Tetracheilostoma separates its host runtime from
its libretro frontend. Tests are grouped by core and interface.

### Build and test

Initialize the pinned submodules with `git submodule update --init`. The
default CMake build enables the hardware model and its tests; neither
libretro core is built unless explicitly enabled. Build commands
for each core are in the [README](../README.md).

Use synthetic tests for edge cases and, where available, locally supplied
authentic games for compatibility. Game files and their generated residue
must not be committed. Optional native game test paths include
`THUMBULATOR_1NVADER_SOURCE`, `THUMBULATOR_MAGIC8BALL_SOURCE`,
`THUMBULATOR_TINYCALC_SOURCE`, `THUMBULATOR_FIFTEEN_SOURCE`,
`THUMBULATOR_COIN_FILE`, `THUMBULATOR_FONT_FILE`, and
`THUMBULATOR_FONT8_FILE`; see [CMakeLists.txt](../CMakeLists.txt) for
which combinations enable tests.
Set `THUMBULATOR_FIRMWARE_1NVADER_SOURCE` to a local 1nvader Python file to
exercise its title screen and start-button transition through the firmware
core and libretro interface. Set `THUMBULATOR_FIRMWARE_FIFTEEN_SOURCE` to
exercise Fifteen's title, start-button transition and a tile move through the
same path. Both tests also reset the core and check that the title reappears.
Set `THUMBULATOR_FIRMWARE_THUMBDOKU_SOURCE` to a local Thumbdoku Python file
to exercise the grayscale path and check for intermediate pixel
intensities; this is not a hardware-accuracy test.

## Thumbulator: hardware emulation

### Approach and status

The firmware core owns a boot ROM, decoded flash image, RP2040 model and
board/display adapter in-process. It executes bounded instruction batches,
services the display and maps frontend buttons to active-low GPIO. It does
not use the native MicroPython worker. The firmware itself supplies its
MicroPython runtime and Thumby library.

The long-term goal is accurate RP2040 and board behavior, including
peripherals, interrupts, multicore and timing. A faster functional model may
use cheaper approximations, but firmware-specific shortcuts must remain
explicitly identified and gated, with unsupported cases reported. There
are not currently separate accurate and fast core modes.

Thumbulator save states use a fixed-size, versioned machine checkpoint. The
record contains boot ROM and flash images, SRAM, CPU and core-1 registers,
peripherals, inter-core state, flash transaction state, display controller
state, machine scheduling flags and fixed-point firmware-audio phase. A second
section preserves the firmware session's display/audio and restaging flags.
The current machine format is version 2 and includes PWM shadow TOP/compare
and DIVMODE input state.
The format validates a boot-ROM fingerprint, header and payload sizes, native
architecture fields, and an FNV checksum before any state is committed.
It rejects mismatched boot ROMs and flash images, peripheral ABI sizes, active
core values, and invalid flash transaction ranges before replacing live state.
Save/restore/save must reproduce the same checkpoint bytes for the same
machine state. Format-version migration is not implemented. Cross-architecture
or cross-compiler byte-layout compatibility is not guaranteed while raw
peripheral structures remain in the payload. States do not include host
pointers, reserved-handler context, Python source buffers, frontend palette,
or backend-specific session resources.

Set `THUMBULATOR_BUILD_LIBRETRO=ON` to build
`thumbulator_libretro`. It requires `bootrom.bin` of exactly 16 KiB in
`<system directory>/thumby/` (with the system directory itself as fallback)
and a complete `.uf2` as content. A single `.py` game can instead be selected
as content if the pinned Code Editor image is available as
`<system directory>/thumby/ThumbyFirmware.uf2` (again, with a root fallback).
The decoder requires the complete 2 MiB flash image in 256-byte UF2 payload blocks; it
accepts out-of-order blocks but rejects duplicates, missing blocks, other
families and unsupported flags. Sparse and extended UF2 files are unsupported.
The session owns the decoded flash in memory; there is no persistence to the
content file. No embedded firmware or ROM fallback is included pending
verification of redistribution rights.

For Python content, the core verifies the pinned ROM and decoded firmware,
mounts the firmware's LittleFS in the session-owned flash, and stages the
source as `/Games/<game>/<game>.py` using its filename, falling back to
`ThumbulatorContent` when a safe name is unavailable. It changes the
in-memory copy of the pinned `main.py` to import that file after normal display
initialization, instead of entering the menu. Reset repeats this direct launch
using that staged image. This is a firmware-specific content-loading shortcut,
not hardware flash programming, and the original UF2 is not modified.
The filesystem region is exposed as libretro save RAM for Python content and
the unmodified pinned UF2;
frontends that persist it can restore saves on the next load. The currently
selected source is restaged before the first frame after frontend restoration.
If restaging fails, the restored filesystem bytes are rolled back before the
core reports an error.
The snapshot includes the entire filesystem, not just `/Saves`; incompatible
or corrupt snapshots can prevent loading. Other UF2 images expose no save RAM
because their flash layout is unknown.
On Unix, `.py`, `.mpy`, `.bin`, `.txt`, `.json`, `.ujson`, `.dat`, `.ch8`,
`.mid`, `.tsh`, `.bas`, and `.ima` files are staged recursively from a
same-named game directory. Hidden entries are skipped and
symbolic links are rejected. Other extensions and pathless content are not
staged. Each companion is limited to 1 MiB, with at most 256 files, 64
subdirectories and eight directory levels; errors fail loading. Companion files are
restaged after save RAM restoration, without rewriting identical files, but
files modified by the game or lacking a staging baseline are preserved with a
warning rather than overwritten. A hidden filesystem manifest also preserves
game deletions of previously staged files and directories; older snapshots
cannot identify deletions made before those entries were tracked. Baselines
use non-security fingerprints.
Files removed on the host may remain in an older filesystem snapshot. Other
host platforms currently do not stage
companion files and log a warning. The core executes the game
in the emulated firmware, not the native worker.

The disabled-by-default `Use Python content directory` option uses the host
parent directory as the game directory even when the entrypoint has a
different name. This permits games with nonstandard entrypoints but may stage
supported files elsewhere in that directory. The option is sampled on load.

Both cores provide the `Palette` option: Default, Light Mode, Terminal,
Virtual, and Blue Raspberry.
Changes apply while content is running. Thumbulator maps intermediate
grayscale intensities between the selected background and foreground colors;
this does not make the grayscale model more accurate.

Strict behavior is the default: unavailable hardware inputs and unsupported
operations stop execution and report an error. Frame scheduling converts the
requested guest time to CLK_SYS clocks using the current modeled frequency and
carries fractional time across calls and clock changes. The scheduler retains
per-core instruction stalls and advances peripherals from the resulting system
cycles and elapsed timer microseconds. It batches only when the active machine
state and instruction stream meet its safety checks; otherwise it advances one
clock at a time. Button pins are supplied, while other GPIO inputs are currently
supplied as zero rather than electrically modeled.

This timing model is not cycle-accurate hardware emulation. Instruction effects
occur at issue, memory wait states and bus contention are not modeled, and
exception entry has no cycle cost. Timer time advances in whole microseconds.
[`machine_time_tests.c`](../tests/thumbulator/rp2040/machine_time_tests.c)
compares batching with a test-only single-clock driver. Both paths use the
same low-level clock primitive, so this establishes batching equivalence rather
than physical timing accuracy.

Core 1 runs automatically, including after reset. Both CPUs use shared memory, with separate CPU
and divider state, inter-core FIFOs, SEV/WFE, event-on-pending, WFI and core-1 reset. The pinned
boot ROM handshake and a core-1 SRAM program are tested. FIFO reads while empty
set the error flag and return zero as an approximation. Scheduling and peripheral
interrupts are not cycle-accurate. A firmware integration test starts a
MicroPython `_thread` worker, synchronizes it with a lock, observes its result,
and repeats after reset.
Optional local 1nvader, Fifteen and TinyBlocks tests
also exercise startup, input and reset with both cores active.
The TinyBlocks test continues through game over and an in-game restart.
The instruction model treats DMB, DSB and ISB as ordering barriers without
additional delays because explicit memory accesses are synchronous and
instructions are fetched on each step.

### JIT execution

The libretro option defaults to JIT. The guest-time scheduler first offers safe
straight-line one-cycle blocks to the JIT within its current clock budget. Other
work uses the instruction-budgeted JIT dispatcher or interpreter, with the same
budget and peripheral advancement rules.

Translation must preserve the scheduler's existing instruction budget and
return to the board after memory operations, exceptions, waits, and other
peripheral-visible instructions. A conditional or unconditional branch can
end a translated block. The dispatcher follows a cached boot ROM or XIP
target when the entire next block fits the remaining budget. It returns the
total instruction count to the board. SRAM targets return to the normal
dispatch path for opcode validation.

The instruction-budgeted `JIT` is available on supported POSIX x86-64, AArch64,
and ARMv7
hosts. Its translator compiles straight runs of Thumb `MOVS Rd, #imm`,
immediate `LSL`/`LSR`/`ASR`, immediate `CMP`/`ADDS`/`SUBS`, low-register
three-operand `ADDS`/`SUBS`, register `CMP`/`AND`/`EOR`, and high-register
`MOV`/`ADD` operations that do not touch PC from boot ROM, XIP flash, or SRAM;
other instructions and instruction sources use the interpreter. SRAM blocks
compare their cached guest opcodes
against current SRAM on every cache hit, so CPU, DMA, and other writes are
observed before native code executes. The existing JIT eligibility checks keep
the second core inactive. It preserves arithmetic and shift flags, the
interpreter's batch boundary, and the board's normal clock advancement by
returning the translated instruction count to the scheduler.

The dispatcher handles BL, BX, PUSH, POP, LDM and STM directly at batch
entry or at an uncached branch target. BL and BX can continue through
cached boot ROM or XIP blocks that fit the remaining instruction budget.
Within a chain, a successful PUSH or POP can continue under the same budget.
Standalone register-list transfers, LDM and STM end the batch.
Multiple-register transfers require a complete aligned SRAM range. Invalid
targets, exception returns and accesses requiring the bus go to the interpreter
before the dispatcher changes registers or memory.

The native code cache is per RP2040 instance and excluded from save-state data.
The default cache holds up to 8,192 slots in pairs. Each pair replaces its
less recently used block on a miss. The JIT halves the slot count as needed
to keep executable mappings within 64 MiB. This gives 4,096 slots on hosts
with 16 KiB pages. The power-of-two `THUMBULATOR_JIT_CACHE_SIZE` override
sets an explicit slot count for benchmarking.
It is discarded on reset, reinitialization, and unload, and invalidated when
flash is attached, written, or restored. Native memory is writable only during
emission and executable only after finalization. An interpreter fallback
leaves existing cache entries intact; the bounded cache replaces entries only
when translating a new block. This small subset is a correctness and
integration starting point, not yet a broad acceleration path.

### Pinned editor compatibility

The pinned Code Editor compatibility exception is selected automatically from
non-security FNV-1a fingerprints of the boot ROM and decoded firmware. It is
retained over reset and applies only to matching images. Universal board setup
is separate and runs for every ROM/firmware during machine initialization.
Pinned compatibility supplies:

- Undocumented short display multiplex values are recorded for grayscale
  initialization. Short-multiplex COM mappings are approximated; scan timing
  remains unsupported. The
  library's undocumented `0x3e` padding command is accepted as a no-op in
  horizontal addressing mode. After short multiplex is observed with the
  display on, the frontend samples
  static display states at audio-sample intervals and averages them using
  contrast as a linear intensity. A six-frame presentation average reduces
  phase flicker, followed by sRGB encoding to improve perceived brightness.
  This adds motion persistence; its history resets on reset
  and state load. This is an approximation, not
  an OLED scan, analog brightness, or flicker model; a mid-frame activation
  averages only the samples after activation.
- SPI flash erase and page-program transactions are modeled. The pinned editor
  ROM's `BKPT 27` hook instead copies bytes directly, matching the Code Editor;
  it does not emulate physical flash programming.
- PWM configuration and buzzer audio use averaged phase timing. Channel A/B
  compare levels, channel-B enable and PH_CORRECT counting are modeled. TOP
  and compare values are double buffered and load at counter wrap. DIVMODE
  free-running, B-high, B-rising and B-falling input gating are modeled;
  fractional divider timing remains averaged.
- A read-zero/write-ignored reserved clock slot and only a zero write to a
  reserved USB slot.

These are exploratory assumptions, not validated electrical or timing
behavior. With this profile, the libretro frontend test observes the top 24
rows of the pinned TinyCircuits startup logo, including after reset. A
synthetic Python game also renders after loading and reset, and a local
1nvader test reaches its title prompt and responds to the start button, while
Fifteen reaches its puzzle grid and moves a tile with a sound that starts and
stops. The unmodified firmware test reaches the post-logo `Start` menu,
supplies A input, observes the firmware's watchdog-scratch soft-reset request,
and reaches the TinyBlocks title. Pressing A again reaches the in-game score
HUD; this does not yet verify movement, game-over handling or broad compatibility.
A synthetic Python test also produces and stops a
1.2 kHz tone. These
tests do not establish general compatibility or full gameplay. The strict
profile does not silently apply these assumptions.

If display RAM is temporarily unknown during initialization, the core logs a
warning and repeats its last fully known frame (or black if none exists)
rather than reporting unknown pixels as valid. Unsupported display
configurations still stop execution.

A separate in-process firmware test proceeds further with additional
assumptions, including GPIO interrupt and dormant-core approximations and a
fixed ROSC bit. It reaches the
TinyBlocks title screen and exercises PWM channel-B enable/compare behavior
when A is held. Remaining PWM phase and DIVMODE cases are unsupported. This is
a test trace, not an end-to-end libretro gameplay result. The
editor-specific flash hook directly copies to writable memory and is not
hardware flash program emulation. The hook is recognized when the ROM matches
the editor hook signature and has a writable flash image.

### Model boundaries

- The RP2040 model covers two processors when core 1 is enabled,
  boot ROM, SRAM, partial XIP/SSI flash,
  a subset of Thumb instructions and portions of GPIO, reset, clocks, SPI,
  DMA, timer, USB, RTC and other peripherals. Unsupported accesses and
  instructions return errors; they are not modeled as hardware exceptions.
  RESET_DONE is derived immediately from the modeled reset-control register;
  reset timing and asynchronous reset completion are not yet modeled.
  PLL LOCK is derived from enabled feedback-divider and power-control state.
  Configured PLL output rates use the modeled dividers and the board's 12 MHz
  crystal; bypass, startup delay and post-divider settling are not modeled.
  Watchdog scratch is modeled, but the watchdog TICK status is supplied through
  a host API rather than advanced from guest time. The SDK divides XOSC to
  generate the timer reference, and the TICK count reports input-clock cycles;
  CLK_SYS cycles cannot stand in for that separate phase. No TICK-register use
  was found in the local Thumby game corpus, so clocked status is deferred until
  the model has a justified XOSC-time requirement.
  NMI and fault exception behavior, full interrupt priority/control-register
  coverage, cycle-accurate clock timing, PIO execution, and much of the peripheral set
  remain unimplemented. GPIO bank 0 models per-pin level and latched edge
  events, per-core enable/force/status registers, NVIC routing, and nested
  priority-based exception entry and return. GPIO input levels still come
  from the caller-supplied board inputs.
- Universal board setup enables RP2040 multicore support with core1 held in
  PSM reset, and configures the Thumby QSPI input pattern `0x3e` automatically
  during machine initialization. Pinned-editor compatibility is limited to
  the exact-ROM flash-copy hook and display shortcuts.
- Timer counters, alarms and timer interrupts advance from elapsed whole
  microseconds derived from CLK_SYS clocks. SSI, divider, PWM and DMA advance
  from modeled system cycles. The scheduler retains fractional guest time and
  refreshes its cached frequency after guest clock-register changes; this is
  still an approximate timing model, not bus-accurate peripheral timing.
  The approximate DMA scheduler uses
  FIFO readiness rather than actual DREQ, arbitration or bus timing.
- The PWM register model is enabled by default. The board scheduler advances counters with approximate system
  cycles; fractional dividers use averaged timing rather than cycle-accurate
  sigma-delta timing. A zero integer divider reports an unavailable counter.
  Channel B enable, channel-A/B compare levels and PH_CORRECT upward/downward
  counting are modeled for register reads, writes and GP28 buzzer output.
  TOP and compare are buffered until wrap. DIVMODE free-running, B-high,
  B-rising and B-falling input gating are modeled at the scheduler boundary.
  The libretro buzzer renderer samples the GP28 PWM settings throughout each
  frame and derives the system clock from CLK_SYS selected source and divider.
  It uses the active buffered TOP and compare values, then does not model
  analog filtering; clock changes, phase and high-frequency aliasing can
  therefore sound incorrect.
  The Audio Model core option selects the default LLE per-slice PWM sampling or
  an HLE renderer that captures PWM pin/settings once per 64-sample window.
  HLE can miss PWM changes shorter than that window and therefore requires a
  content reload when selected or changed. Machine and session save
  state does not store the model; serialized audio phase can be restored in
  either mode.
  Both libretro cores also offer a presentation-only Audio Low-Pass Cutoff
  and Audio Filter Mix. The filter cascades two low-pass stages at the chosen
  cutoff. The cutoff defaults to Off; the mix blends the filtered signal with
  the original and does not change emulated audio state.
  Constant output levels are silent. Frontend audio backpressure can drop
  samples and is logged.
- The display adapter models SPI transfers to an SSD1306-style controller and
  maps a static 72x40 panel view with COM remapping, offset and start line.
  Its SPI exchange is frame-level, not
  electrical or clock-accurate. The fitted controller and the optional IREF
  interpretation are unverified; I2C, analog brightness and scrolling are
  not fully modeled.
- Flash status, ID and physical QSPI inputs must be supplied; direct XIP
  reads depend on the modeled configuration. Sector erase and page program are instantaneous,
  requires writable backing and unprotected configured status, and assumes
  individual sector locks are disabled. Other flash writes and erases,
  USB traffic and physical pin feedback remain unsupported. Write-enable and
  write-disable instructions update a latch on chip-select deassertion.
  Status register 1 reports the supplied protection bits and latch, with BUSY
  currently always clear.
  RTC calendar progression advances with elapsed modeled time and enforces the
  `FORCE_NOTLEAPYEAR` control. It still does not verify real crystal input or
  RTC clock-divider timing beyond the modeled 46.875 kHz source and divider.

Detailed behavior and fault cases are documented by the model interfaces and
tests in [`src/thumbulator/rp2040`](../src/thumbulator/rp2040),
[`src/thumbulator/board`](../src/thumbulator/board),
[`src/thumbulator/devices`](../src/thumbulator/devices) and
[`rp2040_tests.c`](../tests/thumbulator/rp2040_tests.c). The test-only boot trace and
profile must not be presented as verified physical behavior.

### Release and validation priorities

Tie public compatibility claims to the exact paths covered by repeatable tests.
The [compatibility matrix](GAME_COMPATIBILITY.md) is the current record of
game-level evidence; a game name alone does not imply full-game coverage.

- Boot ROM and flash: pinned boot ROM startup, XOSC/PLL/clock setup, SSI/XIP,
  flash status/unique ID, writable page writes and reset invariants.
- Peripheral path: timer and PWM counter/compare behavior, RTC calendar/load,
  GPIO input/edges, divider, watchdog scratch and wake/SEV/WFE behavior.
- Core path: Thumb subset, core 0, two-processor scheduling when enabled,
  SRAM, and the tested boot-ROM/core-1 handshake.
- Display: static 72x40 SSD1306-style SPI mapping, known 5x7/3x5/8x8 font
  assets, palette selection and the tested logo/menu frames.
- Compatibility: local 1nvader, Fifteen, TinyBlocks and synthetic Python
  startup/reset cases, with the exact tested path and environment recorded.
- Save states: fixed-size machine checkpoint, boot-ROM/flash fingerprint,
  checksum, reset invariants, and successful save/restore for the tested
  peripheral subset.

Do not claim PIO execution, USB host traffic, complete interrupt-priority or
exception coverage, cycle-accurate timing, NMI behavior, analog display
brightness, or general save-state compatibility across architectures or
versions.

The matrix records TinyBlocks title, score, game-over and restart paths; the
next game-level step is sustained movement and menu navigation. For other
games, select work from named open areas in the matrix, such as grayscale paths
or direct hardware use. Extend flash programming, GPIO interrupts, core-1,
ROSC and PWM behavior when a measured path needs them. Keep unrelated hardware
deferred and unsupported operations explicit. Grayscale exposure is implemented
but still needs broader game-level validation against its open matrix entries.

Keep a high-level display path deferred unless grayscale compatibility work
shows a need and a repeatable whole-game benchmark demonstrates a gain. Any
reduced display model must preserve palette mapping and report unsupported
configurations.

## Tetracheilostoma: native MicroPython

### Approach and status

The core runs a named Python source buffer on the pinned TinyCircuits
MicroPython fork's Unix port, not the RP2040 firmware. Its partial Thumby
adapters implement drawing, text, sprites, buttons, save data and tone requests.
Button instances support identity-based dictionary and set keys and expose
active-low `pin.value()` reads. The partial `thumbyHardware` adapter exposes
those pins and `reset`; board identification and other hardware are not modeled. The adapter reports the pinned Thumby API
version `2.0`; this does not imply full API coverage. The
canonical `thumbySprite` module is embedded after removing its
`micropython.native` decorators; the rest of the canonical Thumby library is
not loaded wholesale. An adapted `framebuf` module checks dimensions, backing buffer sizes, and
resized buffers before drawing. It accepts mutable bytearrays and arrays;
memoryviews and the framebuffer buffer protocol are not supported.

On Linux, fast forward scales the worker's monotonic clock to follow sustained
frontend throughput; the frontend controls throttling. The worker freezes its guest clock after a
frontend pause, and changes rate without jumping the clock. Throughput is
measured over a 250 ms window, so abrupt load changes take time to settle.
The Q16 clock rate is limited by its 32-bit representation. Games that cannot
keep up with the frontend can still produce fewer frames. Other platforms
retain normal worker clock speed.

The host build does not supply a machine-code emitter. Native execution,
Viper pointer semantics, and inline assembly remain unsupported; games that
depend on those semantics require the corresponding RP2040 firmware path.
The runtime adds `machine.freq()` compatibility reporting 125 MHz and
rejecting unsupported frequency changes. Setter calls preserve the emulated
system frequency rather than changing host CPU performance. It adds a `machine.Pin` value stub and inert `machine.SPI` methods so
games can use these APIs without touching host GPIO or SPI devices. Callable
`machine.Pin` input objects for the six Thumby button pins read the active-low
frontend button state; other pin values are local to each object. SPI writes
have no hardware effect. `machine.mem32`
models a small set of GPIO, PWM and timer registers; unsupported `mem8`,
`mem16` and `mem32` accesses raise `NotImplementedError` instead of delegating
RP2040 addresses to the Unix port's host-pointer implementation.
The runtime provides `os.uname()` with the embedded MicroPython version and a
Tetracheilostoma host identity. It includes `/lib` on the guest Python import
path, enables
MicroPython regular-expression substitution, and preloads a
`thumbyGrayscale` adapter that aliases the grayscale
library's two-plane drawing surface to this 2bpp framebuffer. The adapter also
supports its display context manager and `show()` interface. The partial
`ssd1306` adapter supports 72×40 SPI and I2C display objects backed by the
same presentation path. Their buffers remain separate until `show()`, and
contrast, inversion and power state affect presentation without accessing host
hardware. Contrast uses Tetra's 0–127 brightness scale, clamping higher values.
The worker recognizes the known `ssd1306grey.py` driver from the local
Journey3Dg release by source fingerprint, in either original or staged form,
and replaces it with an adapter mapping its two shade planes to the host
framebuffer. Selection is independent of the game entrypoint; unknown driver
versions and unrelated modules with the same name are left untouched. Exact
fingerprints do not establish compatibility with modified driver versions.

A recognized contiguous dual-plane `display.py` driver is also replaced by a
host-display adapter, selected by the driver's source fingerprint rather than
by game name. It preserves the two 360-byte display views and presents them at
60 Hz. Its exported raw `display_buffer` spans the complete 720-byte backing
allocation because Viper callers of the original 360-byte memoryview access the
adjacent shade plane through a pointer. Consequently its Python length differs
from the original memoryview; unknown driver versions and unrelated modules
with the same name are not substituted.

Journey3Dg’s original loader detects an `emulator` marker and displays its
refusal. Tetracheilostoma masks that marker by default for all content. Its PWM register writes are translated to the host tone output.
A 600-frame production-core run verifies moving video and audible music;
interactive controls remain to be exercised.

### Local game compatibility inventory

A source scan of 337 Python files in the local
[TinyCircuits Thumby games repository](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games)
found 319 `@micropython.native` and 399 `@micropython.viper` uses. The native
MicroPython build does not emulate native or Viper execution semantics.
Standard `staticmethod`, `classmethod` and `property` decorators are handled
by the language runtime.

The scan found nine `@rp2.asm_pio` uses in `MidiPlayer`, `PSdemo` and
`TinyFreddy`. General PIO behavior remains unsupported; the restricted
polysynth adapter described below handles only recognized library versions.

The 399 Viper decorators occur in 49 files. A host Python AST scan classified
375 functions; three files containing the other 24 decorators do not parse as
host Python because of indentation or syntax differences. Of the classifiable
functions, 86 have no `ptr8`, `ptr16` or `ptr32` syntax and no obvious RP2040
address literal; 10 mention a pointer type only in an annotation or name; 279
call a pointer cast, including 35 that also contain an obvious RP2040 address
literal. These are syntax signals for triage, not proof that a function can
run with ordinary bytecode. In particular, annotations, integer widths,
overflow and Viper-specific coercions may affect scalar-only functions too.
The malformed files need a tolerant or source-level follow-up scan before the
inventory can be considered complete. No game source was copied into this
repository.

Review of the 86 parseable scalar-syntax function bodies found 43 whose calls
are limited to no calls or basic built-ins; the other 43 call game, adapter or
library functions, so their callees and data flow are part of the compatibility
boundary. `TinyGolf/game_state.py:smoothstep_f10` is a useful first candidate:
it takes and returns integers, clamps its fixed-point input, and uses only
integer arithmetic. Its three call sites pass animation fractions, including
an initial negative fraction during the reset freeze, so the clamp behavior
must be preserved. This makes it a focused candidate for an ordinary-Python
equivalence test, while not establishing that all scalar-syntax Viper
functions are interchangeable.

### Native and Viper compatibility work plan

1. **Run directly supplied `@micropython.native` functions as bytecode.** Blank
   the decorator line before compilation while preserving line numbers and
   string contents. This does not provide native execution speed or semantics.
   The first implementation covers the main game source; imported modules need
   a separate import-time path.
2. **Normalize imported game modules in worker staging.** Transform only
   staged `.py` files in the worker-owned temporary game directory, leaving the
   original game files untouched. Test package and nested imports. Explicit
   user-provided filesystem roots remain unchanged until a safe overlay path
   is available.
3. **Classify each local `@micropython.viper` function by syntax and behavior.**
   Separate ordinary scalar Python operations from typed-pointer access,
   RP2040 address access and inline assembly. Keep per-game source and test
   references outside the repository. The initial syntax triage is recorded
   above; the first focused candidate and its call-site constraints are also
   recorded above.
4. **Support only a proven bytecode-compatible Viper subset.** Normalize
   functions that use scalar operations and supported annotations, then test
   their outputs against ordinary Python equivalents. Leave functions that
   depend on pointer or assembly semantics unsupported.
5. **Add bounded pointer adapters for Python buffers.** If game call sites
   justify it, map `ptr8`, `ptr16` and `ptr32` to checked bytearray/array views.
   Test indexing, writes, bounds, signed values, alignment and lifetime. Do not
   map arbitrary RP2040 addresses into host memory.
6. **Keep hardware-specific execution as a separate boundary.** `machine.mem32`,
   inline assembly and `rp2.asm_pio` need explicit hardware models or a
   documented unsupported result; decorator removal cannot supply those
   behaviors.
7. **Validate the staged coverage with authentic games and synthetic cases.**
   Record which source paths and constructs each test exercises, and keep local
   game files and generated residue out of commits.

The focused `smoothstep_f10` synthetic test records ordinary-bytecode results
at negative, in-range and over-range inputs, including fixed-point rounding.
The optional
[`viper_scalar_equivalence.py`](../tests/tetracheilostoma/runtime/viper_scalar_equivalence.py)
harness reads the function from a caller-supplied local game source and runs
both its Viper form and a decorator-free copy in a Viper-enabled MicroPython
executable. It compares 1,029 inputs and does not store game source in the
repository. The cases include every integer around the clamp interval and
both signed-32-bit input extremes; the function's clamp makes those cases
representative of its full signed-32-bit input domain. This passed with an
x86-64 MicroPython probe under QEMU. That checks x86-64 Viper against bytecode;
it does not establish RP2040 32-bit behavior or justify enabling production
Viper normalization. The harness also checks that the candidate's clamped
fixed-point intermediates fit signed 32-bit for every checked input. A 32-bit
Viper comparison could not be run in
this environment because it has no ARM cross compiler or 32-bit C sysroot;
that target-width comparison is still needed before treating this candidate
as proven.

The source normalizer removes standalone `@micropython.native` and
`@micropython.viper` decorator lines and preserves line numbers; decorator-like
text in triple-quoted strings stays untouched. Step 1 applies to directly
supplied game source, and step 2 applies to `.py` modules copied into the
worker-owned staging directory. User-provided filesystem roots remain
unmodified.

The runtime supplies checked little-endian buffer indexing through `ptr8`,
`ptr16` and `ptr32`. For short bitmap and mask buffers, display blits treat
missing bytes as zero, matching the bounded `ptr8` fallback; native firmware
reads beyond the buffer do not have a defined value. Ordinary bytecode uses Python integer semantics.
`ptr()` and integer conversions also provide guest addresses for buffer-backed
pointers. Addresses resolve to registered buffers or to the read-only
RP2040 `TIMERAWL` register at `0x40054028`. When the supported polysynth
adapter is active, they also resolve its bounded GPIO status window; other
hardware and host addresses are rejected. The register's 32-bit microsecond count follows the worker guest
clock, including pause and fast-forward, and wraps at 2^32 microseconds. On 64-bit hosts, four-byte guest elements of
long and pointer arrays are mapped to their wider host elements. Buffers whose
addresses are exported are pinned for the lifetime of the runtime, and resizing
such buffers is not a supported use of exported addresses. These are bounded
compatibility views, not general RP2040 memory emulation. Input-driven TinyGolf
probes with the marker both masked and exposed reached level start, aim, power
selection and ball roll with these views. The masked path starts at a graphics
selection screen on a fresh save. A separate headless test selects black and
white, checks the saved choice, and reloads the game. Its visual and timing
accuracy still need interactive verification.
Font glyphs use one byte per column, as in the editor library's `setFont`.
If a requested text height exceeds eight, the additional rows are blank rather
than reading beyond that buffer. With `Empty Custom Font Fallback` disabled,
empty custom font files have zero glyphs and draw no text. This does not
implement multi-page font data.
The normalizer wraps pointer-annotated parameters for Viper functions with
simple single-line signatures and a simple first statement. Other signatures,
docstring-first functions and compound first statements retain the ordinary
bytecode fallback. Pointer reads outside either end of the supplied buffer
return zero; writes outside it raise `IndexError`. These bounds are a safe
fallback, not a claim about values read on hardware. SongOfMorus's title
animation uses pointer-annotated bitmap arguments and reads outside its bitmap.
A temporary local probe wrapping those arguments passed the original failure
but failed on a negative pointer read, so conversion alone was insufficient.
With bounded negative reads and parameter wrapping, an authentic 1,500-frame
no-input run completed and interactive gameplay was tested; timing and visual
accuracy remain open.

ThumbCommander's local arcade release imports an ARMv6-M native
`platform_loader.mpy` at startup. Tetracheilostoma rejects it with
`ValueError: incompatible .mpy arch`; `fpmath.mpy` and `grayscale.mpy` also
declare that architecture. Thumbulator completed a 60-warmup, 120-measured
frame JIT run, but no title or gameplay path was established. A temporary
source-substitution probe used the upstream `platform_loader.py` at the
revision cited in [SOURCES.md](SOURCES.md#local-compatibility-inputs), which
is not proven to match the local arcade binary. It passed the architecture
check but failed because Tetracheilostoma's `thumbyButton` does not export
`ButtonClass`. That probe does not establish later compatibility. The
upstream grayscale and fixed-point modules use hardware access and Viper, so
their behavior and additional APIs need separate investigation; neither
replacing compiled modules with unrelated source nor treating ARM machine
code as host bytecode is a general compatibility solution.

Tiny Monster Trainer's nested `Curtain` modules now stage and import on
Tetracheilostoma. Previously, an input probe froze after A was pressed because
the game waited for release without presenting a frame, and only frame resumes
carried button state. Running-state control messages now carry the latest
frontend button sample as well as the worker clock rate. A synthetic game tests
press and release while no new frame is presented; input is still sampled by
the frontend, so transitions between samples are not guaranteed. A temporary
instrumented game probe passed the old freeze, created a player and monster,
saved, and moved in the wilderness. The game's Link Battle uses
`thumby.link`, which Tetracheilostoma does not currently provide; broader
single-player gameplay remains unverified. Thumbulator completed a 180-frame
no-input JIT run, without establishing a game-level path.

TinyFreddy imports its bundled `polysynth.py`, which imports `rp2` and defines
PIO wave generators and a mixer. The unmodified game previously stopped at the
missing `rp2` import on Tetracheilostoma. Its bundled synth has an emulator path
that replaces state machines with placeholders and sends its first square-wave
channel to `emulator.audio_breakpoint`; the runtime exposes the `emulator`
marker but not that function. A temporary probe with a decorator-only `rp2`
stub exposed the missing breakpoint. A second temporary probe made the
breakpoint silent and reached the title, selected a game, dismissed the phone
prompt and entered the office loop during 1,500 frontend frames. This was a
diagnostic of the visual path, not a sound or complete-game compatibility
test, and neither stub was added to production. The existing 50 Hz Timer path
did not stop that probe, but callback timing and interactions remain open.

The synth's built-in emulator branch reduces audio to one channel and the
game's emulator branch changes progress behavior, including starting at night 2
and bypassing normal save loading. A higher-level alternative is to let the
game's own Python sequencer run and model the specific mixer and channel
operations it sends to `rp2.StateMachine`. A temporary silent probe hid the
emulator marker and substituted state-machine stand-ins; the normal branch
created one mixer and seven channel machines, sent channel updates during the
title, and reached the office loop. The stand-ins did not render audio or model
FIFO timing, so this establishes a possible integration boundary, not sound
accuracy or compatibility with arbitrary PIO programs.

The worker identifies three known normalized versions of the shared
polysynth library by length and fingerprint, independently of game name, and
provides a restricted `rp2` adapter for its three programs; unrelated PIO
declarations are rejected. The marker is masked by default. If it is exposed,
the library selects its own emulator fallback instead of the PIO path.
The game's own sequencer sends timestamped channel and mixer operations to a
frontend renderer with seven square/noise voices. The renderer mixes with the
existing tone or PCM stream. Its oscillator, FIFO and phase behavior are
approximations: `tx_fifo()` reports available space, and a full four-write
render queue replaces its last pending write. The worker also models the
configured channel output pins from the same commands and guest timestamps.
GPIO status reads expose only output-to-pad bit 9; unassigned pins read low,
and other status fields are zero. This worker-side approximation is not a
full GPIO or PIO model and is not guaranteed to be phase-aligned with audio.
When the mixer is active, all configured channels advance even if only some
are mixed, matching the shared PIO inhibit signal.

Synthetic tests cover multiple voices, timed changes, noise, clipping,
unsupported declarations and library identity. A 360-frame headless run of
the authentic TinyFreddy title produced changing video and nonzero audio, and
the normal progress branch created a save. An input-driven probe reached the
office loop. Audio has not been auditioned or compared with hardware, and
broader gameplay, overlapping effects, timer behavior, save reload, pause and
fast-forward remain open. A 720-frame input-driven PSdemo run produced changing video and nonzero audio
without a background-thread exception. A temporary 1,200-frame instrumented
probe observed nonzero captured channel bits; oscilloscope phase and audio
fidelity have not been verified interactively. Thumbulator
completed a 180-frame no-input JIT run, with no game-level path established.
An initial 120-frame no-input source-corpus probe with the marker masked covered the
24 in-scope directories containing an explicit `import emulator`, including
bundled libraries. Twenty completed the frontend run; PSdemo additionally
reported a background-thread exception. Completion is not evidence of playable
screens, audio, saves or full gameplay. The concrete failures were:

- The pinned Code Editor ROM library and current corpus were statically
  compared against Tetracheilostoma's registered modules. The complete API-gap
  inventory, priorities, and reproduction command are in
  [TETRACHEILOSTOMA_ROM_API_AUDIT.md](TETRACHEILOSTOMA_ROM_API_AUDIT.md).
  Top-level `thumby.reset` is now supported. `thumby.link` transports
  complete payloads through libretro's reliable netpacket interface, with a
  bounded worker/process queue and a two-participant limit. This is
  asynchronous link-cable support, not deterministic netplay or raw UART
  emulation.
- DemoRT selects its ARM-native `thumbyrt.mpy`, which the host runtime rejects.
  The module exports `productf`, which takes a light position and fills a
  2,880-byte array with monochrome pixel values. Setting the
  `Mask emulator module` core option to `Disabled` exposes the general
  `emulator` marker. DemoRT then selects its bundled pure-Python raytracer
  instead of importing the ARM-native module. Five uncapped, zero-warmup runs
  of 3,600 frames completed with a 0.026929-second median on this host. This
  provides a playable compatibility path, but does not claim native-module
  equivalence or physical-board timing. A synthetic probe running the
  local module on the pinned firmware under Thumbulator checks two positions,
  output bounds and compact output checksums; it does not establish physical
  board behavior. Enable it with `THUMBULATOR_DEMORT_SOURCE` pointing to the
  local `DemoRT.py` and run `ctest -R thumbulator_raytrace_reference`.
  An independently written C translation of the game's Python fallback matched
  that fallback for both positions and produced frames differing from the native
  module at 6 and 8 pixels respectively. The temporary adapter reached a
  changing, input-driven display in Tetracheilostoma, but was not retained:
  redistribution terms for the game source used to derive the scene and
  algorithm were not established. It also approximated the native module
  rather than implementing its fixed-point behavior. A compatible independent
  implementation with established source terms or ARM native execution remains
  necessary for native-path equivalence. The supported Tetracheilostoma path
  uses the game's existing Python fallback rather than adding game-specific
  `thumbyrt` behavior to the core.
- RocketCup's grayscale `Sprite` factory originally rejected keyword arguments,
  first seen for `key=1`. The factory now accepts the same arguments as the
  underlying sprite class, and an authentic 180-frame startup run completed.
  Hardware-mode link uses UART; Tetra's UART is a stub, so linked play needs a
  transport and separate testing.
- Tinymine requests `font5x7.bin` with height 10. The firmware's text renderer
  allocates only one byte per column and reads outside that buffer for rows
  above eight, so those rows are undefined on hardware. The runtime retains
  the requested height and treats those missing rows as zero, consistent with
  its bounded bitmap reads. An input-driven 900-frame run reached level one,
  created a level save, and produced audio; visual and audio fidelity remain
  unverified.
- Umby&Glow initially failed because its grayscale driver calls `Pin` objects
  and accesses RP2040 display registers. Callable pins, input mapping and the
  recognized dual-plane adapter now reach the animated menu and respond to
  input. An input-driven probe reaches gameplay but then fails on a negative
  shift in bytecode-fallback Viper code. Its source also contains many
  `<< 1 | 1` assignments that depend on Viper's raw small-integer
  representation. An optional synthetic reference test runs the pinned
  firmware in Thumbulator: it observes a tagged zero stored as Python zero,
  left shifts by -1 and 32 yielding zero, and a left shift by 256 yielding
  the original value. Signed right shifts preserve the sign, unsigned right
  shifts fill with zero, and signed addition wraps at the 32-bit boundary.
  This is an emulated RP2040
  reference, not a physical-board result. Enable it with
  `-DTHUMBULATOR_VIPER_REFERENCE_TESTS=ON` and run
  `ctest -R thumbulator_viper_reference` in that build directory.

  Tetracheilostoma now provides internal 32-bit shift primitives, with the
  signed and unsigned cases checked against those reference observations and
  additional boundary cases. The source normalizer translates a restricted
  form of parenthesized literal left shift by an explicitly typed Viper
  parameter, including a decimal offset. Functions with strings, nested scopes
  or unsupported signatures retain the previous fallback. Ordinary Python
  operators are unchanged. Synthetic tests cover direct source, staged imports
  and staged files read by `exec`; dynamically generated source is not covered.
  An input-driven probe of a temporary local game copy reached the main gameplay
  loop and completed 900 frames without shutdown. This does not establish
  gameplay fidelity: other typed arithmetic and object conversions remain
  unsupported.

  A temporary negative-coordinate guard advanced the game but reached a huge
  shift and a memory allocation failure, so it was rejected. A temporary
  game-copy AST rewrite of tagged stores and shifts reached 1,200 gameplay
  frames without an exception, but guessed signedness and overflow behavior
  and needed special handling for dynamically executed code. It was rejected
  as a production fix and does not establish gameplay correctness. A synthetic native-Viper probe on this
  AArch64 host terminated with SIGBUS directly and SIGSEGV under qemu-aarch64;
  it did not establish RP2040 semantics and is not a production solution.
- PSdemo's oscilloscope originally failed when casting RP2040 GPIO and timer
  addresses to Viper pointers. The bounded timer and polysynth output-pin models
  now support its observed reads; a headless run and a temporary capture probe
  reached the synth display. Other GPIO register behavior is not implemented.
- Thexecutor's initial input-driven probe failed in its audio thread at the
  RP2040 microsecond timer register and produced silence. A read-only guest-time
  timer model now permits this access. A 420-frame input-driven run produced
  positive and negative nonzero samples. Audio fidelity and complete playback
  remain unverified; deterministic tests cover guest-clock pause and rate.
  Thumbulator also reached its sound-selection menu and produced audio after a
  scripted button press, using its JIT backend and the parent-directory option
  to stage the alternate entrypoint and bundled assets. An optional headless
  test checks that path when `THUMBULATOR_THEXECUTOR_SOURCE` points to the local
  `Thexecuter.py`. This does not establish audio fidelity or all sound effects.

MidiPlayer's local checkout contains no `songs` directory; its short run can
show the no-songs message without exercising playback. TinyFreddy's audio HLE,
BadApple's streaming audio, Journey3Dg's grayscale path, TinyGolf's visual and
timing fidelity and each game's remaining save or thread behavior require the longer or
interactive tests described elsewhere. Orion_Trail_Beta's source saves under
`Games/Orion_Trail_Beta` but loads from `Games/Orion`, an apparent game-side
path mismatch that should be verified before proposing a generic filesystem
change. Thexecutor requires its alternate entrypoint `Thexecuter.py` and its
bundled audio assets.

The optional `emulator` module lets games select their editor-emulator path.
The Unix build enables MicroPython's `_thread` module. With the default mask,
BadApple can start its audio thread.

On the RG Cube XX, an AArch64 release build with the embedded worker
passed playback, menu and replay through a libretro harness calling
`retro_run` at 60 Hz. MainUI was paused. The first ten seconds included
108 distinct image changes, with 57 intervals longer than 50 ms.
The ten seconds after selecting replay included 125 changes and 58
such intervals. These counts include transitions and repeated images
can span multiple video frames.

Timing a temporary copy of the decoder on the same handheld showed that
frames 61–90 averaged 78.4 ms in `nextframe()`. Moving checked buffer
indexing into C reduced that average to 10.4 ms. All 270 measured frames
decoded within the 33.3 ms budget. The timed ten-second sample recorded
246 image changes and zero gaps over 50 ms, compared with 116 changes
and 57 such gaps before the change.

The local scan found `machine.freq()` in 24 files, `machine.reset()` in 14,
`ADC` in 8, `Timer` in 5, `PWM` in 4, `UART` in 2, `soft_reset()` in 2 and
`unique_id()` in 1. These are call-site counts, excluding repeated copies of
`thumbyGrayscale.py`, not counts of fully compatible APIs. The adapter defines
limited behavior for frequency, reset, ADC, timers, PWM and UART; it does not
emulate physical UART traffic. `machine.unique_id()` raises
`NotImplementedError` because the runtime has no board identity to return.
`machine.mem32` models the SIO GPIO output latch and its set, clear and
toggle aliases, a few PWM registers, a read-only microsecond timer and, when
polysynth HLE is active, its limited GPIO status window. `mem8`, `mem16` and
other `mem32` addresses raise `NotImplementedError`.
This bounded model does not connect GPIO state to pins or emulate other RP2040
peripherals.

The high-level `Timer` dispatcher runs callbacks on the runtime's main thread
and prevents recursive dispatch while a callback is executing. This avoids
re-entering a callback that yields a display frame; it is not an RP2040
interrupt-priority or cross-core timing model.

`machine.soft_reset()` ends the current Tetracheilostoma game run with an OK
status and does not restart the same source. `machine.reset()` remains a
restart of the current game source. This distinction models the worker's
single-game execution boundary; it does not launch an OS menu or another game.

The process-backed core sends frames, button levels and tone events between
the frontend and a worker. The worker is separate so the frontend can
terminate a non-cooperative game; MicroPython is not embedded in the
frontend-side core. A separate thread-backed session and bridge
remain development interfaces and are not safe for frontend shutdown. The
[in-process execution investigation](IN_PROCESS_SANDBOX.md) records the current
stop probes, thread-lifecycle constraints and a candidate path to a controlled
in-process runtime.
The worker's standard input reads EOF; interactive console input is
unsupported.

The display adapter provides fill, pixels, lines, rectangles, bitmap and
sprite blits, text, frame updates and FPS pacing. `display.brightness(level)`
clamps the level to 0–127 and scales the presented palette colors linearly.
The guest framebuffer retains its original pixel values. The adapter exposes the live
2bpp framebuffer through `display.display.buffer` and `display.display.shading`;
`display.display.show()` presents without pacing. Pixel colors are BLACK=0,
WHITE=1, DARKGRAY=2 and LIGHTGRAY=3. The two 1bpp planes preserve standard
buffer layout while allowing four levels through pixel, shape and text drawing.
Bitmap and sprite blits accept 1bpp sources and paired 2bpp planes. Font streams must support seeking and
reading, and truncated glyphs fail. Button adapters provide held and edge-triggered
states. Audio adapters support nonblocking play/stop and blocking play;
session tone requests are bounded and untimestamped. Missing or unsupported
adapter behavior is reported rather than silently simulated.

**Run trusted code only.** Process isolation is not a sandbox and does not
restrict OS permissions. Reset and unload send SIGKILL and wait for at most
250 ms for the worker. If that wait times out while the core remains active,
the session is retained and later frames retry nonblocking reaping. Staged
files are removed only after the worker has exited. At final core teardown,
the core makes one last termination and reap attempt, then closes its parent
resources. If the worker is still alive, its PID is no longer retained by the
core and its staged directory is left in place; the worker may outlive the
frontend until the OS lets it exit. External reaping and `SIGCHLD` auto-reap
are supported, but make the exit status unavailable. Tests cover prompt
SIGKILL termination of a busy worker, not a worker that remains alive through
final teardown. Final cleanup is best effort.

### Frontend behavior and limitations

The opt-in `TETRACHEILOSTOMA_BUILD_RUNTIME` and
`TETRACHEILOSTOMA_BUILD_LIBRETRO` build produces
`tetracheilostoma_libretro`. `THUMBULATOR_BUILD_HARDWARE=OFF` excludes the
hardware model from a native-only build.

- On Linux the core embeds its worker and launches it from a sealed anonymous
  file via `/proc/self/fd`. This requires executable `memfd` and procfs
  support and, by default, the worker's dynamic loader and libraries. The
  optional `TETRACHEILOSTOMA_STATIC_WORKER=ON` links the worker statically;
  toolchain libraries and their distribution obligations still apply.
  The worker uses the Linux syscall directly and supplies missing UAPI
  constants and ARM syscall numbers for older headers. The
  [draft release workflow](../.github/workflows/build-tetracheilostoma-draft-release.yml)
  uses dynamic workers and checks the architecture and glibc requirements of
  both workers and cores. The [README](../README.md) lists the release archives.
- On other supported Unix hosts, put the matching executable
  `tetracheilostoma_worker` under `<system directory>/thumby/`. The system
  directory itself is checked as a fallback. The worker protocol is version
  12; update the external worker and core together.
- `Mask Emulator Module` is enabled by default, causing `import emulator` to
  raise `ImportError` for all games. Disable it to expose the editor-emulator
  marker; its breakpoint functions are not implemented. The setting is sampled
  when content starts or resets, and changing it can select different game
  paths for audio, saves, graphics, or other features.
- `Empty Custom Font Fallback` is enabled by default. When an empty custom font
  requests exactly 3x5, 5x7 or 8x8 dimensions, `display.setFont()` uses the
  matching canonical font. If disabled or no matching font is available, the
  empty font remains zero-glyph and draws no text. The setting is sampled when
  content starts or resets.
- The core embeds [fallback fonts](SOURCES.md#embedded-fallback-fonts) for
  the 5x7, 3x5 and 8x8 sizes. Optional 480-byte `font5x7.bin`, 288-byte
  `font3x5.bin` and
  768-byte `font8x8.bin` overrides are read from `<system directory>/thumby/`;
  the system directory itself is checked as a fallback. Invalid or unreadable
  overrides fail loading. The worker exposes all three sizes through
  `display.setFont()` under `/lib/`. Games may also load font files from
  their staged filesystem with `display.setFont()`.
- The startup payload, including source, filename, font and companion files, is
  limited to 1 MiB. When the content path names an existing regular file, the
  core reads supported regular `.py`, `.mpy`, `.bin`, `.txt`, `.json`,
  `.ujson`, `.dat`, `.ch8`, `.mid`, `.tsh`, `.bas`, `.ima`, `.mvf`, `.zdp`, `.sav` and `.cfg`
  files from the game directory and up to 16 levels of subdirectories. Hidden
  entries, symbolic links and other extensions are skipped. At most 128
  companion files are accepted, each no larger than 1 MiB. The worker mounts a
  private temporary copy at `/`, stores files under
  `/Games/<content-directory>`, adds that directory to Python's import path and
  mirrors direct sibling files at the root for relative file reads. The `thumby.saveData`
  and `thumbySaves` APIs share persistent `/Saves` storage at
  `<frontend save directory>/tetracheilostoma/Saves`. Each `/Games/<name>`
  directory is writable and persists at
  `<frontend save directory>/tetracheilostoma/Games/<name>/data`. The core seeds
  companions there and updates a seed only while it still matches the previous
  version; game-modified or deleted files are preserved. Unmodified seed copies
  are kept in the adjacent `baseline` directory for comparison. If the frontend
  does not provide a save directory, these writes are temporary and discarded
  on reset or unload. Writes elsewhere in the staged filesystem, including the
  root-level mirrors of companions, are temporary. The parent removes staged files
  after the worker is reaped; a worker that outlives final core teardown can
  leave its temporary directory behind. Games without a usable content path
  receive no companion files. This filesystem does not restrict trusted scripts
  as a security boundary.
- Reset restarts the script. Palette options are Default, Light Mode, Terminal,
  Virtual and Blue Raspberry. Timing is not cycle-accurate; queued audio events lack timestamps,
  and frontend backpressure may drop audio while tone time advances.
- The low-level runner's stop request is cooperative and cannot forcibly stop
  blocking native calls or code that catches interrupts. Its optional host
  filesystem access is disabled by default and unavailable via the session
  interface; enabling it grants the script host filesystem access.

Synthetic process and Libretro tests cover sibling-module imports and binary
companion reads. Selected local tests cover portions of 1nvader, Fifteen,
Magic8Ball and TinyCalc, among others. A headless RetroArch trial reached
Fifteen's title screen and unloaded; a user reported a windowed 1nvader
trial. These do not establish broad compatibility or fully verify audio,
interactive controls, reset and unload. Games and assets used for tests are
not redistributed.
See the [compatibility matrix](GAME_COMPATIBILITY.md) for game-specific results.

### Next milestones

Use the [compatibility matrix](GAME_COMPATIBILITY.md) to select a named game
path before adding API behavior. It records the current limited paths and open
requirements, including SongOfMorus timing, Tiny Monster Trainer link battles,
and audio or visual fidelity for selected games. Compare tone and streamed
audio with hardware where those fidelity questions are open.

Shutdown waits are bounded, and tests cover prompt SIGKILL termination. The
remaining child-management limitation is final teardown after a worker exceeds
the wait bound: the child and staged directory can outlive the core. If general
frontend distribution requires guaranteed eventual reaping and directory
cleanup, add an independent reaper or supervisor and a deterministic delayed-
reap teardown test. Otherwise, keep this documented as best-effort cleanup.
Save-state feasibility remains a separate investigation and production
support remains unavailable.

BadApple's video and audio stream completed on the RG Cube XX. Its `audio.py`
decompresses packed 4-bit samples and uses a background `_thread` to update
PWM duty at 8 kHz. The runtime enables MicroPython threads, batches those duty
samples through the worker protocol, and resamples them into the libretro
audio stream. The default masked `emulator` marker avoids the game's emulator-specific
mute. The device harness received 10,694,400 stereo
frames, including 8,839,326 nonzero frames, then observed the audio thread
finish and the game exit cleanly. The final compressed audio block is shorter
than the regular buffer size, so safe Viper pointer reads now provide zeroes
past the end of a buffer. The authentic local game's audio implementation is
referenced in [SOURCES.md](SOURCES.md); its assets remain local test material.

### Save-state investigation

Save states are not implemented. A display update pauses inside a native
call with Python and C execution state still live on the C stack. A heap dump,
copied C stack or `jmp_buf` is not a portable process-independent checkpoint;
turning on MicroPython stackless execution alone does not solve native calls,
generators, exceptions or external resources.

The candidate direction is a semantic checkpoint, contingent on feasibility:

1. Establish a cooperative suspension point with explicit resumable Python
   frames and exception state, including nested, generator and native calls.
2. Encode reachable objects using stable identities, preserving cycles and
   aliases, validated code identities and offsets. Unsupported objects must
   fail explicitly. Include framebuffer aliases, button latches, timing,
   random state, audio, fonts and any future external resources.
3. Quiesce worker and frontend at the same boundary, including in-flight
   protocol messages and audio. Avoid unbounded waits for blocked workers.
4. Validate and restore into a separate candidate worker without replaying
   game side effects; replace the live session only on success. Use bounded,
   versioned, backend- and content-specific records. Establish a fixed
   maximum serialized size before advertising libretro support.

The opt-in `TETRACHEILOSTOMA_CHECKPOINT_PROTOTYPE` tests same-process suspension
and resumption of selected nested bytecode calls and exception handling. It
does not serialize state, survive process exit, suspend blocked native code,
or guarantee an exact display boundary. It relies on live pointers and a
conservatively scanned C-stack root; its stackless/setjmp compiler warnings
need investigation. This prototype is not part of release packaging or release
validation. Production save-state support remains disabled.

```sh
cmake -S . -B build/checkpoint-prototype -DTETRACHEILOSTOMA_BUILD_RUNTIME=ON \
  -DTETRACHEILOSTOMA_CHECKPOINT_PROTOTYPE=ON -DBUILD_TESTING=ON
cmake --build build/checkpoint-prototype --target checkpoint_suspension_tests
ctest --test-dir build/checkpoint-prototype -R '^checkpoint_suspension$' --output-on-failure
```

Before any implementation promises, test fresh-process restoration,
generators, exceptions, aliases, framebuffer/input/audio continuity, corrupted
or incompatible data, unsupported objects and failed candidate startup.
Worker, game and state data remain trusted inputs.
