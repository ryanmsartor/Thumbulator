# Implementation plan

The target is the original monochrome Thumby and its TinyCircuits MicroPython
runtime and API library. The plan is two independently buildable libretro
cores:

- **Thumbulator** emulates the Thumby hardware and aims to run the canonical
  firmware.
- **Tetracheilostoma** runs game code in a host-built MicroPython runtime with
  high-level Thumby API adapters; it does not boot the RP2040 firmware.

The cores may share components where their behavior matches, but have separate
builds, metadata, and save-state formats. See [SOURCES.md](SOURCES.md) for
references, licenses, and distribution caveats.

## Execution approaches

Thumbulator's planned firmware-emulation modes execute the same firmware and
share the RP2040 CPU, memory, and hardware-visible interfaces. Firmware
machine code still requires emulation or translation on hosts that cannot
execute it directly.

- **Accurate** aims for detailed RP2040 and board behavior, including timing,
  interrupts, multicore execution, and peripheral interactions.
- **Fast** aims for functionally compatible, lower-cost peripheral models,
  implementing the behavior needed by firmware without promising cycle accuracy.
  Any firmware-specific shortcut must be explicitly identified and gated to a
  recognized build, with unsupported cases reported rather than silently faked.
Neither core is complete. Tetracheilostoma currently exists as an opt-in
experimental native libretro core. The opt-in
`THUMBULATOR_LIBRETRO_EXPERIMENTAL` core loads a complete UF2 and a
user-supplied 16 KiB `bootrom.bin` from the frontend system directory, then
executes bounded batches of firmware instructions. It currently stops and
reports unavailable hardware inputs rather than applying the test-only boot
assumptions automatically. Its instruction and clock pacing is approximate;
audio is silent. Frontend buttons are mapped to active-low board GPIOs; other
GPIO input levels are currently supplied as zero, not electrically modeled.
The `Experimental boot inputs` core option is disabled by default and takes
effect when content is loaded; reset retains that selection. It accepts only
the pinned Code Editor ROM and decoded firmware, identified using non-security
FNV-1a fingerprints. It supplies synthetic QSPI levels and flash ID, assumes
quad-enable is set and USB is disconnected, and immediately supplies reset
completion, XOSC stability, PLL lock and clock mux selection when requested.
RTC active/load status is supplied from its control and setup registers, SPI
DMA is paced by FIFO readiness, and the unverified SSD1315 IREF interpretation
is enabled. While the CPU waits, remaining per-frame clock budget is advanced
before execution resumes on a later frame, so wakeups can be delayed to the
next frame. With the pinned images and these assumptions, the libretro test
observes the top 24 rows of the firmware startup logo, including after reset;
this is not evidence that a game runs.
The reserved clock slot reads zero and ignores writes; the USB slot accepts
only a zero write. These are exploratory assumptions, not an electrical or
clock-timing model. Other unsupported accesses still stop execution.
They have separate metadata and build targets, with
shared framebuffer and tone utilities. Actual performance and compatibility
differences must be measured. Keep reusable RP2040 components separate from
Thumby board wiring and devices.

The native backend may share libretro video, input, audio, storage and
configuration interfaces, game-level compatibility tests, and board-level
display or input abstractions where their semantics match. Adapters may be
needed; filesystem images and controller-level behavior are not automatically
interchangeable. CPU, peripheral, interrupt and firmware-boot emulation work
does not directly transfer to host execution.

Native compatibility is not a substitute for firmware accuracy. In particular,
native/Viper code, inline assembly, direct register access, timing, multicore
behavior and grayscale support require separate investigation and may be
unsupported. Verify runtime isolation, execution scheduling, host portability,
save states and licensing before promising compatibility or distribution.
The optional native development build embeds the pinned fork's Unix port and
can execute one named source buffer in a fresh runtime, reporting exceptions and
rejecting embedded NUL bytes. It also
builds the Unix executable as a separate smoke test. It accepts only trusted code:
the Unix runtime is not a
sandbox. The low-level runner is synchronous, rejects concurrent or reentrant calls, and
can request a `KeyboardInterrupt` at bytecode jump checks via a host poll
callback. This is cooperative: scripts may catch the exception, and native
code, blocking calls, compilation and execution between checks cannot be
forcibly stopped. It is not a security or timeout guarantee.
The low-level runner can explicitly mount the host filesystem for trusted
scripts through `allow_host_filesystem`. This grants unrestricted access under
the user's permissions, including writes; it is disabled by default and is not
available through the session interface.
An interim `thumby.display` adapter implements
only `width`, `height`, `fill`, `setPixel`, `getPixel`, `drawLine`,
`drawRectangle`, `drawFilledRectangle`, `blit`, `blitWithMask`, `drawSprite`, and
`drawSpriteWithMask` against a caller-owned
framebuffer, plus `update` via a caller-provided synchronous presentation
callback. `drawText` uses an optional caller-provided 5x7 font or a game-supplied
font stream and reports an error if no font is supplied. Font streams must
support seeking and reading into the configured glyph bitmap; truncated glyphs
raise an error.
`setFont` resolves named fonts from explicit caller-supplied memory mappings;
the supplied default font also maps to `/lib/font5x7.bin`. This does not mount
or access the host filesystem.
It loads the canonical `thumbySprite` module after removing its
`micropython.native` decorators, which the host port cannot compile, and exposes
its `Sprite` class through `thumby`. It does not yet load the rest of the
canonical Thumby API library or connect to a frontend. `setFPS` paces updates
against the host monotonic clock and samples buttons during waits; host scheduling
is not cycle-accurate. Frame waits check the cooperative stop request. Missing API features and
unavailable or failed presentation raise errors.
The low-level `display.display.show()` presents without frame pacing, and
`display.display.buffer` refers to the live framebuffer. The default font
dimensions are exposed as text attributes.
The host can supply current button levels for the six `pressed` methods and
the `inputPressed`, `dpadPressed` and `actionPressed` helpers. Missing,
failed or invalid input is reported as an exception. Individual `justPressed`
and `update` methods and the corresponding aggregate edge helpers maintain
per-run press and latch state.
The same display and button objects are exposed through the partial
`thumbyGraphics` and `thumbyButton` modules used by some games.
The low-level runner can send nonblocking `audio.play` and `audio.stop` requests
to host callbacks. The host must stop each tone after its duration; missing or failed
audio output raises an exception. Sessions queue up to 256 ordered tone requests
for the host to drain; overflow raises an exception instead of dropping sound.
Requests currently have no timestamps, so their playback timing is approximate.
An independent square-wave renderer produces timed stereo PCM for a host, but
is not yet connected to a frontend. A session mixer drains queued events before
rendering each block; because events lack timestamps, intermediate tones can be
inaudible if the host drains too infrequently. `playBlocking` waits on the worker thread
and checks cooperative interruption; the host must drain tone events while it
waits and silence any active tone when the session stops, since interruption
may bypass the final stop event. Other audio methods are not implemented.

The development build enables the fork's optional random helpers used by games,
disables unrelated Unix-port features, and treats upstream
compiler warnings as nonfatal; modern GCC warns about its stack-top marker.
It uses MicroPython's setjmp-based non-local returns because the pinned
AArch64 assembly build did not retain the raised exception with GCC 14.2.
A host-driven experimental session runs the interpreter on a worker thread,
pauses at display updates, and exposes frame snapshots and button levels through
nonblocking state polling. A session can take its own copies of an optional
default font and named font assets. Calls on a session must be serialized by the host;
the single interpreter still rejects concurrent runs. Stop is cooperative, so
blocked native code or a script that catches interrupts may prevent completion;
destroy is allowed only after the worker finishes. This is not yet a libretro
core. The thread-backed session is not safe for frontend shutdown.
An experimental process protocol is being developed to isolate interpreter
execution and permit the host to terminate non-cooperative games. Process
isolation will not sandbox scripts or restrict their OS permissions.
The experimental child manager uses `posix_spawn`, a nonblocking parent
socket, targeted `SIGKILL`, and nonblocking reaping. It requires the host not
to reap its child or change `SIGCHLD` handling concurrently; automatic child
reaping is rejected. Reaping is not guaranteed to complete within a deadline.
An explicit blocking wait is also available for hosts that accept that risk;
it must not be mistaken for bounded shutdown. If a child was already reaped
elsewhere, the core reports the missing exit status and releases its local
resources, but competing child reapers remain unsupported.
An experimental worker executes a source buffer in the child and exchanges
frames, button levels, and tone requests over the protocol. A nonblocking
process-session API owns startup, event delivery, termination and reaping.
The worker separates its protocol socket from the script's standard input,
which reads EOF; interactive console input is not supported.
While executing Python bytecode, the worker periodically checks for a
disconnected frontend and exits even if the script catches interrupts. This
does not cover compilation, blocking native calls, or time between checks.
An experimental process bridge connects it to libretro-style video, input, and
audio callbacks. Its frontend-side library links independently of MicroPython;
the interpreter remains in the worker executable. Named font mappings are not
yet supported by this process protocol. Tests forcibly stop scripts that catch
interrupts or sleep in native code; the host must still poll until the child
is reaped and respect the child-management restrictions above.
A separate input adapter maps libretro's port-zero joypad directions and A/B
buttons to session button levels. An experimental nonblocking bridge polls
input, resumes the session and presents its most recent frame as XRGB8888.
The thread-backed bridge does not resolve session shutdown.
An independent libretro audio adapter retains partially consumed PCM batches
until the frontend accepts them, reporting backpressure and invalid responses.
With `THUMBULATOR_NATIVE_DEV=ON` and
`THUMBULATOR_NATIVE_LIBRETRO_EXPERIMENTAL=ON`, the build also produces
`tetracheilostoma_libretro` as a development-only shared core. Set
`THUMBULATOR_BUILD_HARDWARE=OFF` to omit the Thumbulator hardware model and its
tests from a native-only build. The previous `thumbulator_native_libretro` build
target remains as an alias target, but produces the new artifact name. On Linux the
core embeds the matching worker executable and runs it from a sealed anonymous
file through `/proc/self/fd`; execution requires kernel and frontend policies
that permit executable `memfd` files and access to procfs. The worker still
requires the dynamic libraries and loader for which it was built by default.
Linux builds may set `THUMBULATOR_NATIVE_STATIC_WORKER=ON` to link the worker
statically instead; this requires the toolchain's static development libraries.
Rebuild static workers when their libraries receive security updates. The
shared core itself still requires its platform C runtime. On other supported
Unix hosts, place `thumbulator_native_worker` under
`<system directory>/thumbulator/`. The core embeds a public-domain 5x7
fallback font. To use a different font, place a 480-byte `font5x7.bin` directly
in the frontend's system directory. The previously supported
`<system directory>/thumbulator/font5x7.bin` is also accepted if the root
override is absent. On Linux, if the frontend provides no system directory,
the core uses the built-in font. A present but invalid or unreadable override causes content
loading to fail. The fallback looks different from the original Thumby font;
see [SOURCES.md](SOURCES.md) for provenance and redistribution caveats.
The worker startup payload is versioned; mismatched versions are rejected.
The core loads trusted `.py` content, uses XRGB8888, 60 Hz video and 48 kHz
audio, and supports reset by restarting the script. Save states and cheats are
unsupported. Port zero supports a joypad or disconnected input. Audio timing is
approximate; backpressure may drop output while tone time continues advancing.
The Palette core option can be changed while running: Default uses white on
black, Light Mode uses black on white, and Terminal uses light green on black.
The worker has no game filesystem mounted, so games requiring external data,
game-local Python modules, or persistent saves will not work as written.
The startup protocol limits the combined source, filename and font payload to
1 MiB. This filesystem limitation is not a security sandbox.
The core's unload/reset waits for the killed child and **can block indefinitely**;
it requires exclusive child reaping and compatible `SIGCHLD` handling. It is
not yet suitable for general frontend distribution or untrusted code.

## Native persistent save-state design investigation

Save states are not implemented. The following is a design direction, not a
claim that the pinned MicroPython runtime can yet be checkpointed. It applies
to the native process backend, not either firmware backend.

The current frame boundary is insufficient: the worker sends the framebuffer
and waits for resume inside the native `display.show` call. Python execution,
including its VM and native call frames, is still on the C stack. The current
build uses setjmp-based exception handling, and MicroPython may allocate bytecode
frames on that stack. A heap dump would miss live execution and retain invalid
addresses; copying the C stack or `jmp_buf` across processes is not a portable
solution. `MICROPY_STACKLESS` is currently off, and enabling it alone would not
make native calls, generators, exception state or external resources serializable.

The candidate approach is a **semantic checkpoint**, rather than a process
image:

1. Investigate a cooperative suspension point that returns control to the
   worker with every active Python frame and exception handler represented as
   explicit resumable state. This likely requires changes to the pinned VM and
   to blocking native adapters. The existing VM poll hook only requests an
   interrupt; it does not capture execution. Nested native-to-Python calls,
   generators and exceptions must be addressed, not assumed safe.
2. Encode the reachable object graph with stable object IDs and typed records,
   preserving shared references and cycles. Represent code locations by
   validated code identity and offsets, not pointers. This includes module
   globals, dynamic qstrs, functions and closures, classes and instances,
   containers, generators, exception stacks and VM roots. Built-in functions
   and modules need stable identifiers. The set of supported types and the
   treatment of bytecode and constants require a feasibility prototype;
   unknown objects must cause an explicit save failure, not be omitted.
3. Capture state outside the Python heap: framebuffer and its by-reference
   buffer aliases; button levels and edge latches; display pacing; the random
   module's static generator and initialization state; and frontend tone and
   pending PCM. The existing audio codec is only one part of this. Host
   monotonic timestamps cannot simply be restored on another run: define and
   test a clock policy that preserves game-visible elapsed-time semantics.
   Font data and memory-backed streams must be retained or reconstructed with
   their positions and aliases. The worker currently has no game filesystem;
   any future filesystem and external resources need their own explicit policy.
4. Quiesce worker and frontend at the same logical boundary, with all earlier
   frame and tone messages accounted for and no partially transferred protocol
   message. `retro_run` currently resumes the worker automatically, and the
   process transport allows only one queued outbound message. The protocol and
   scheduling need redesign; a frontend calling `retro_serialize` cannot assume
   the worker is already paused. Busy or unsupported states must fail explicitly,
   and the design must avoid an unbounded wait for a blocked game.
5. Restore into a separate candidate worker, validate the entire state and
   its readiness without replaying game code or external side effects, and
   replace the live session only on success. Failed loads
   must leave the running worker, frontend framebuffer and audio unchanged.
   The protocol, child-reaping and cleanup failure cases need explicit handling;
   current worker shutdown can itself block indefinitely.

The eventual container needs explicit version and backend identifiers, bounded
lengths, compatibility identifiers for the runtime/build and game content,
and identification of effective font assets. Start with same-build compatibility;
cross-build or cross-platform compatibility is not yet promised. The libretro
serialized size cannot increase during a loaded game, so the complete worst-case
size, including representation overhead and all non-heap state, must be bounded
before advertising support. Validate all records, references, offsets and
resource limits before installation, including any restored executable code.
Structural validation alone does not make arbitrary bytecode safe. State files
are not a security sandbox: the worker, game code and state must still be trusted.

Before implementing general capture and restore, prototype the suspension
boundary and prove continuation through nested calls, exceptions, generators,
and a native display update in a fresh process. Then prototype graph
reconstruction with cycles, aliases and representative runtime objects. Tests
must include a save to disk, complete worker shutdown, restore in a new worker,
and comparison of subsequent framebuffer, button-edge and audio behavior.
Also test corrupted or incompatible data, unsupported objects, blocked workers,
failed candidate startup and unchanged live state after failed restoration.
If these requirements cannot be met without restricting supported games or
changing timing behavior, that tradeoff needs a separate decision before
enabling the feature.

An opt-in, test-only suspension experiment builds a separate MicroPython
library with stackless execution and a modified VM hook:

```
cmake -S . -B build/checkpoint-prototype -DTHUMBULATOR_NATIVE_DEV=ON \
  -DTHUMBULATOR_CHECKPOINT_PROTOTYPE=ON -DBUILD_TESTING=ON
cmake --build build/checkpoint-prototype --target checkpoint_suspension_tests
ctest --test-dir build/checkpoint-prototype -R '^checkpoint_suspension$' --output-on-failure
```

In the tested cases it repeatedly suspends and resumes nested bytecode calls
and an active exception handler in the same process, including across garbage
collection. It defers a request while a generator is executing through a
reentrant VM call and lets a pending keyboard interrupt be handled. A request
from the real display presentation callback is honored only after that C
callback returns and execution reaches a later VM jump check. Straight-line
execution may finish without reaching a suspension point.

This is not a worker checkpoint: it uses live pointers, relies on a
conservatively scanned C-stack root, and neither writes a state nor survives
process exit. It does not suspend a blocked native call, preserve the precise
display boundary, handle all reentrant/native execution or establish a
cross-process representation. Injecting new pending events while paused is
not covered. The experimental stackless/setjmp build also emits GCC warnings
that VM locals may be clobbered by `longjmp`; those require investigation
before the approach can be considered safe. Production builds and save-state
metadata are unchanged.

For a local, experimental RetroArch trial:

1. Configure and build with `THUMBULATOR_NATIVE_DEV=ON` and
   `THUMBULATOR_NATIVE_LIBRETRO_EXPERIMENTAL=ON`.
2. On non-Linux Unix hosts, put the resulting worker in the RetroArch system
   directory's `thumbulator` subdirectory; it must be executable and match the
   core build. On Linux, no separate worker file is needed. Optionally, put a
   480-byte `font5x7.bin` in the system directory to override the embedded font.
3. Optionally copy the generated `tetracheilostoma_libretro.info` to
   RetroArch's core info directory. Its name matches the experimental core
   artifact; its source metadata is also `tetracheilostoma_libretro.info`.
   The separate `thumbulator_libretro.info` describes the experimental firmware core.
4. Load `tetracheilostoma_libretro.so` as the core and a trusted `.py` game
   as content. Use a disposable RetroArch instance and be prepared to terminate
   it externally if unload or reset blocks.

A headless RetroArch 1.20.0 check loaded Fifteen, captured its title screen
using the null video driver, initialized SDL dummy audio, and unloaded. This
does not verify a real display, audible sound, or interactive controller input.
A user also reported that a windowed 1nvader trial worked; audio, controller
behavior, reset and unload still need focused interactive verification.
In an interactive Magic8Ball trial, its B-button branch raised `NameError`:
the game calls `thumby.reset()` without importing `thumby`. The canonical
firmware imports games as separate modules, so the native runtime does not
inject that missing global. This is separate from implementing the reset API.
An optional `THUMBULATOR_1NVADER_SOURCE` CMake path enables a test of the
local, user-supplied 1nvader game's initialization and sprite data; it does not
run the game's main loop. Supplying `THUMBULATOR_FONT_FILE` as well enables a
separate test of the unmodified game's menu text, start and fire inputs, and
first gameplay frames. With the experimental core enabled, a shared-core test
also checks its menu, start input, controller disconnect, reset and unload.
`THUMBULATOR_COIN_FILE` enables a file-backed sprite
test against the local Coinflip asset using the opt-in host filesystem; it
also checks the font-stream reader against a host file.
`THUMBULATOR_MAGIC8BALL_SOURCE` enables a test of the unmodified game's splash
frames using standalone module imports; with a font supplied it also tests an
input-triggered response and direct presentation.
With `THUMBULATOR_TINYCALC_SOURCE`, `THUMBULATOR_FONT_FILE` and
`THUMBULATOR_FONT8_FILE`, an optional test runs TinyCalc through initial input,
including its in-memory 3x3 font and font switching.
`THUMBULATOR_FIFTEEN_SOURCE` plus the default font enables an optional test of
Fifteen's initial tone, title screen, and transition into gameplay, plus a
test of the same path through libretro-style video, input, and audio callbacks.
The same game path is also tested in the process-backed bridge, including
forced worker termination, and in the experimental shared core with a test
frontend.
The pinned fork's `framebuf` is disabled: it does not validate backing buffer
sizes. An exploratory Langton run passed its initial frames but crashed when
its simulation constructed a framebuffer over an empty bytearray.

## Fast MVP

The MVP runs the canonical firmware from reset without test-only instruction
skips, displays its startup screen in libretro, and accepts a button input.
An observable headless firmware milestone may precede the display milestone,
but is not itself a complete MVP. Firmware and filesystem image distribution
remain subject to the licensing decisions in [SOURCES.md](SOURCES.md).

Prioritize shared, firmware-relevant functionality:

1. Establish a repeatable boot test with explicit, documented board inputs and
   observable milestones; distinguish exploration from an unmodified boot.
2. Resolve the reserved clock access and remaining flash behavior using reliable
   evidence, then implement the needed clock, reset, and flash behavior.
3. Implement firmware-visible USB and RTC startup, followed by SPI, DMA, GPIO,
   display and input behavior as the actual boot path requires.
4. Integrate libretro and verify the startup screen and a button end to end.

Defer functionality not required by the measured boot path; eventually support
the grayscale library and its multicore and display-timing requirements.
Neither undocumented behavior nor a successful boot should be invented to
advance a trace. Review timing approximations and mode differences explicitly.

## Current model and limitations

A reusable 72x40 Thumby framebuffer stores pixels in the API's vertical-page
format and provides drawing, clipped bitmap blitting, and XRGB8888 conversion for
future frontend use. It is not yet connected to the firmware-emulation backend
or a frontend; native execution uses it.

An independent SSD1306 model supports selected configuration commands and
horizontal, vertical and page-addressed display RAM writes. RAM bytes are
unknown until written. Rendering, scrolling, analog behavior, and unrecognized
commands are not modeled; unsupported commands return an error. It is not yet
connected to libretro.

The Thumby SPI display adapter connects SPI0 SCK 18 and MOSI 19 to the
controller, with SIO-driven CS 16, D/C 17 and reset 20. The caller must poll
after every CPU step to observe reset changes and supply the SPI input level;
each poll completes at most one queued frame. This is a frame-level
approximation, not a timing or electrical model. It accepts only 8-bit mode-0
SPI and the modeled normal GPIO configuration; unknown or unsupported pin
configurations return an error when a frame is queued. An unsupported display
command also returns an error without consuming the frame. A snapshot can
extract the Thumby driver's 72x40 RAM window in its normal orientation, with
display-off, inverse and entire-display-on behavior. It rejects unknown visible
RAM and unsupported display mappings instead of guessing. The I2C display
variant is not modeled.

The Thumby firmware decoder accepts complete 2 MiB RP2040 UF2 flash images
with 256-byte payloads, including out-of-order blocks. It rejects duplicates,
missing blocks, other families, and unsupported UF2 flags without modifying the
destination. Sparse and extended UF2 files are not yet supported.

An in-process board object combines the processor, attached flash and display,
and can execute a bounded number of CPU steps while servicing display
transfers. Waiting for an event is reported separately from faults. The caller
supplies explicit SSI and divider clocks and timer microseconds per CPU step,
and can advance them independently while the CPU waits. These ratios are not
a cycle-accurate timing model. It does not yet model all pin levels or run a
libretro frame; processor, display and clock errors are reported separately.
A synthetic CPU program exercises button reads and SPI display writes through
to XRGB8888 pixels; its GPIO and SPI setup is supplied by the test, not firmware
startup.
An in-process boot test loads the Code Editor's boot ROM and decoded firmware, reports
the initially missing QSPI input, then supplies explicit test-only QSPI and
flash-status values. With one SSI clock and two divider clocks per CPU step,
and explicit reset, oscillator, clock-selection and PLL readiness assumptions,
it reaches the reserved clock-register read without skipping instructions.
Those input and timing values are test assumptions, not a complete board model.
With a test-only read-zero/write-ignored hypothesis for that clock slot, all
reset lines assumed ready, and a synthetic flash ID, the same in-process test
continues without instruction skips to a reserved USB register write. A second
test-only hypothesis ignores the zero write there; with disconnected USB and
explicit RTC completion inputs, execution reaches a later clock-switch input.
With additional explicit clock/PLL assumptions and synthetic GPIO levels, it
then reaches a timer wait without instruction skips. In that test GPIO 15 is
high for its first hardware-ID read and subsequently low; this artificial
change is not a verified board wiring model. After advancing to the timer alarm
and assuming one microsecond per CPU step, the display receives initialization
commands and stops on unsupported command `0xad`. These hypotheses are not
evidence of physical hardware behavior. An additional opt-in experiment
interprets `0xad 0x30` as the SSD1315 IREF command and starts two DMA channels.
The test opts the machine into approximate DMA scheduling before the trigger.
The first 72x40 frame matches the DMA source buffer, and firmware subsequently
completes another DMA block. FIFO readiness is an assumption, not a modeled
DREQ signal. Continuing for roughly 29 million additional CPU steps reaches a
fresh system-clock selection request; its completion is not automatic.
Supplying additional explicit clock-selection and PLL-lock inputs permits a
further five million instructions. The display then matches the pinned
TinyCircuits splash asset loaded by the firmware's startup script. An opt-in
machine approximation can complete subsequent reference and system clock mux
selections after a supplied system cycle, without checking source readiness or
modeling switching delays. It preserves explicitly supplied selection inputs and
rejects an unconfigured selection with a reserved reference source. The next
PLL sequence still requires explicit lock inputs; after another 20 million steps
the display is unchanged. With further explicit PLL lock inputs, the test
subsequently reaches a frame matching the pinned Thumby logo at the position
used by the menu's startup animation, followed by its "Start" text rendered
with the pinned font. Pressing A sets the firmware's launch scratch register
and reaches an unimplemented GPIO interrupt-register write during soft reset.
With the inactive-GPIO-IRQ approximation enabled, cleanup advances to a
power-state-machine write requesting a core-1 reset. With the dormant-core
approximation enabled, it reaches the editor ROM's `BKPT 27` flash-program
hook. The pinned ROM's function table points its flash-program entry at this
hook, and the editor's rp2040js implements it as a host flash copy. This ROM
therefore cannot be treated as an unmodified hardware boot ROM for that path.
With the editor hook enabled on an in-memory writable copy, the firmware
completes a 256-byte flash copy, clears the launch scratch flag, and later
reaches a ROSC random-bit read. With a fixed zero bit supplied, the trace
reaches the TinyBlocks title screen: its top 24 rows match the local game's
bitmap, and the test checks their fingerprint. Holding A then reaches an
unmapped PWM write at `0x4005007c`, before gameplay is visible. The ROSC
register does not generate entropy or simulate the oscillator. This is an
experimental test path, not yet a playable firmware libretro core. The test
reads the other assets from the submodule;
they are not copied into the project. These remain startup hypotheses, not a
verified board timing model.
For experiments, `rp2040_set_experimental_gpio_irq_inactive` assumes no GPIO
interrupts are active and accepts edge acknowledgments and writes that leave
PROC0 GPIO interrupts disabled. It rejects attempts to enable them; GPIO IRQ
reads and actual interrupt behavior are not modeled. It is off by default.
Another opt-in experiment, `rp2040_set_experimental_core1_dormant`, exposes
the processor-1 PSM force-off control while assuming that core remains dormant.
Other PSM control bits are rejected. Releasing this bit does not execute core 1
or implement its boot handshake; this is not multicore support.
The optional `rp2040_set_experimental_editor_flash_program` hook supports that
specific editor ROM's flash-copy breakpoint with a caller-owned writable image.
It validates both ROM signature and guest ranges, and is disabled by default.
This direct copy is not SPI flash program or erase emulation.
This is not a faithful boot or timing model. The
fitted display controller has not been established; IREF's analog brightness
effect is not modeled.
The DMA model exposes channel read and write address registers and transfer
count reload values, channel control configuration, and simultaneous channel
start, register trigger aliases, abort of active channels, plus DMA interrupt
status, masking, forcing and NVIC delivery. Each externally scheduled transfer
is indivisible, so abort has no in-flight transfers to flush. A caller
can explicitly schedule individual byte transfers between SRAM and SPI FIFOs
for supported channel configurations. An optional approximate scheduler
advances at most one byte per active channel per supplied cycle whenever its
FIFO can accept or provide data. It does not model DREQ credit, SPI clock
timing, bus contention or DMA arbitration; it is not automatically enabled.
The machine can opt in via `thumby_machine_set_experimental_dma`, using the
caller-supplied system-cycle count. Scheduling failures are returned as clock
errors.
Other transfer configurations and registers are not yet modeled;
zero-length enabled starts are explicitly unsupported.
The board accepts button states on the original Thumby's active-low GPIO pins
while preserving separately supplied levels for other pins. It reapplies these
levels before each CPU step because GPIO configuration changes invalidate the
processor's input snapshot. Other physical levels must still be supplied by the
caller; output-to-input electrical feedback is not modeled.

The initial implementation in [`src/core`](../src/core) supports one processor,
boot ROM, SRAM, and partial XIP flash access, the vector table offset register
(VTOR), the SIO core ID, divider, spinlocks and QSPI inputs, clock wake/sleep enable, partial
reference/system clock controls and disabled resuscitation control, system NMI
mask, chip-reset status, reset control, GPIO/QSPI pad and
QSPI control registers, partial XOSC and PLL configuration, partial XIP cache controls
and SSI transfers, USB endpoint address registers, a timer
counter, watchdog scratch and tick configuration registers, the TBMAN platform identity, and a small
subset of Thumb instructions.
Clock gating, NMI behavior and reset causes are not yet modeled.
NVIC enable and pending registers track software writes and the modeled timer
interrupt signals; other peripheral interrupt signals are not modeled.
External interrupts can enter a handler using the main stack and VTOR, with
priority selection and basic exception return through `BX` or `POP`. Nested
preemption, process-stack and fault exception handling are unsupported.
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
to that slot is ignored. An explicit disconnected-device option permits
controller-enable and D+ pull-up register writes in device mode; it stores
the requests but does not model USB traffic or interrupt delivery. Without
that option those writes remain unsupported. Host mode remains unsupported,
and status inputs must still be supplied. This is not a working USB device.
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
The RTC divider, calendar setup fields, enable request and force-not-leap-year
bit are stored. A load request remains pending until the caller supplies its
completed calendar through `rp2040_complete_rtc_load`; the model does not
assume when the load takes effect. Reads of control require caller-supplied active status via
`rp2040_set_rtc_active`. A control write or reset invalidates that status;
the caller must update it as conditions change. The clock and calendar are
not modeled, and other RTC registers remain unsupported. The conditional
firmware trace assumes the RTC has stopped after the disable request, then
assumes the requested load completes and the RTC becomes active, and supplies
the setup fields as a synthetic calendar. Calendar register reads require values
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
Both SPI controllers support a limited Motorola master mode, eight-entry
transmit and receive FIFOs, and a board-driven frame exchange. The caller
supplies received data and decides when a frame completes; clock timing and
pin wiring are not modeled. A full receive FIFO drops subsequent input while
transmission continues and sets a sticky overrun flag that software can clear;
interrupt status and delivery remain unsupported. DMA enable bits are stored, but DMA
requests and transfers are not modeled. Other modes, SPI interrupts and
reset completion remain unsupported. Supported clock and frame configuration
can be changed while enabled if no transmit frame is queued; changes during a
queued transfer return an error.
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
For research, callers may explicitly install handlers for this slot and USB
offset `0x88`; no handlers are installed by default. These callbacks are not a
hardware model, do not handle other addresses or atomic aliases, and survive
chip reset but not initialization. The caller owns their context and behavior.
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
XIP reads use that continuous-read state. An eight-clock continuous-read
transaction with all four externally supplied data levels high and their
outputs disabled sets an exit mode; chip-select deassertion then restores
ordinary SPI. Further eight-clock transfers with those same levels are accepted
until deselection, supporting the boot ROM's 32-clock exit sequence. Received
values come from the supplied pin levels, not a model of flash dummy/data output.
The exploratory firmware test supplies a synthetic unique ID and still skips
other unsupported accesses. Other continuous-read transactions and recovery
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
unimplemented.

The timer advances only when its caller supplies microsecond ticks using
`rp2040_advance_time`; instruction execution and clock sources do not advance
it automatically. Counter reads, staged writes, pause, alarm matching on
advanced ticks, and timer interrupt state are modeled. Arming an alarm equal
to the current low counter value is unsupported; debug pause is not modeled.
Alarm matching is not evaluated when software writes the counter. Timer IRQs
can become pending and enter a handler. TBMAN reports a hard-wired ASIC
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
After the exploratory firmware trace reaches its first timer wait, the test
advances one microsecond per instruction solely to explore later execution;
this is not an RP2040 timing model. It also supplies synthetic zero SPI input
while feeding display initialization commands to the board adapter. It stops
at command `AD`, whose applicability to the modeled SSD1306 is unresolved.
The in-process trace can opt in to an SSD1315 IREF experiment, but the
exploratory trace retains the default rejection. The SPI input pin is not
modeled by either test.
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
Unimplemented accesses and instructions return errors rather than being
modeled as hardware exceptions.
`MULS` retains the low 32 product bits,
updates N and Z, and preserves C and V; CPU instruction timing is not modeled.
Register `RORS` uses the low byte of the shift register, preserves carry for
zero, and updates carry from the rotated result otherwise.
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
`rp2040_send_event` supplies an event or an interrupt is taken. Other event
sources, including signaling a second core, are not modeled. The
event latch's reset value is not assumed: `WFE` returns an input error until
an explicit event establishes it.
`MRS` can read IPSR and PRIMASK. `MSR`, `CPSID i` and `CPSIE i` can change PRIMASK, but
privilege levels and most system exceptions are not modeled.
Register `BX` and `BLX` accept only Thumb
targets and reject PC as the source. `MSR` supports only MSP; `STMIA` with
the base register in its list is not modeled. Byte and halfword accesses
support ROM and configured XIP reads, SRAM and USB DPRAM reads/writes, and
reads of SIO core ID; other narrow peripheral register accesses are unsupported.
On a multiword transfer error, completed transfers are retained but PC and base/stack pointer
writeback do not advance; hardware exception and restart behavior is not
modeled. Flash writes, full XIP and cache behavior, most peripherals, interrupts, the second
processor, CPU timing, and game execution remain unimplemented.
