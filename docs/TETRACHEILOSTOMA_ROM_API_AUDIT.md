# Tetracheilostoma ROM API audit

## Purpose

This audit compares the pinned Code Editor ROM library under
[`CoreThumbyFiles/`](../deps/thumby-code-editor/CoreThumbyFiles/) with the
modules registered by Tetracheilostoma and the APIs used by the local
TinyCircuits game corpus. It identifies adapters that are missing or too
limited for correct native-runtime behavior.

The audit is reproducible with:

```sh
python3 tools/tetracheilostoma/audit_rom_api.py \
  deps/thumby-code-editor/CoreThumbyFiles \
  /home/ry/Github/TinyCircuits-Thumby-Games \
  src/tetracheilostoma/runtime
```

The tool uses Python AST inspection and C string registration patterns. It does
not infer runtime behavior or prove that a symbol is correct. Dynamic tests
remain necessary for argument semantics, timing, object identity, and mutable
buffer behavior.

## Scope and interception model

The current Tetracheilostoma runtime intentionally intercepts the ROM's main
Python modules before they are imported from `/lib`. It registers:

- `thumby`
- `thumbyGraphics`
- `thumbyButton`
- `thumbyAudio`
- `thumbySprite`
- `thumbySaves`
- `thumbyHardware`
- `thumbyGrayscale`
- `ssd1306`
- selected `polysynth`, `ssd1306grey`, and dual-plane modules
- `machine`
- the optional `emulator` marker

These registrations are performed in
[`runtime.c`](../src/tetracheilostoma/runtime/runtime.c). Most ROM imports
therefore describe the public API contract rather than Python code that
Tetracheilostoma executes. The ROM's `main.py` and `menu.py` are also bypassed
because content is loaded directly instead of booting the firmware shell.

## ROM imports

The ROM library and shell import the following meaningful runtime surfaces:

| Surface | ROM use | Tetracheilostoma status |
| --- | --- | --- |
| `sys` | Platform detection, paths, modules | Unix MicroPython |
| `os` | Files, directories, save operations | Posix VFS adapter |
| `time`, `utime` | Millisecond/microsecond sleeps and ticks | Unix MicroPython plus poll-integrated behavior |
| `gc` | Collection | Unix MicroPython |
| `json`, `ubinascii` | Save serialization | Unix MicroPython |
| `machine` | Pin, PWM, SPI, Timer, UART, I2C, memory and reset | Partial adapter |
| `thumby*` | Thumby API modules | Mostly replaced natively |
| `ssd1306` | Display controller classes | Python compatibility module |
| `emulator` | Web-emulator branches and breakpoints | Optional empty marker only |
| `engine*` | Thumby Color paths | Not applicable to the legacy hardware model |

The `TinyCircuits Thumby Color`, Linux, Web, and `engine*` branches are not ROM
library compatibility requirements for the current legacy Thumby backend.

## Corpus API use

Across the inspected authentic-game checkout, direct `thumby` attributes used
most frequently were:

| Attribute | Calls | Files |
| --- | ---: | ---: |
| `display` | 6,404 | 178 |
| `Sprite` | 878 | 92 |
| `buttonA` | 454 | 147 |
| `audio` | 426 | 87 |
| `saveData` | 352 | 35 |
| `buttonB` | 297 | 129 |
| `buttonD` | 235 | 118 |
| `buttonU` | 234 | 114 |
| `buttonL` | 226 | 126 |
| `buttonR` | 212 | 119 |
| `reset` | 56 | 51 |
| `link` | 32 | 6 |

The high-volume display, sprite, input, audio, and save surfaces are all
registered. The two important top-level gaps are `reset` and `link`.

## Findings

### 1. `thumby.reset` is missing

The ROM exposes `reset` in
[`thumby.py`](../deps/thumby-code-editor/CoreThumbyFiles/lib/thumby.py), and
the corpus contains 56 calls in 51 files. Tetracheilostoma implements
`machine.reset` and `thumbyHardware.reset`, but the registered `thumby` module
does not contain `reset`.

Implemented: `thumby.reset` aliases the existing `machine.reset` function. The
runtime test verifies object identity and exercises the normal source restart
path, including a frame rendered after the reset.

### 2. `thumby.link` transport

The ROM exports a `thumbyLink.LinkClass` instance. Its emulator branch only
defines no-op `send` and `receive` methods, while hardware mode implements a
UART framing protocol:

- initialize UART 0 on pins 0 and 1;
- frame payloads with length and checksum;
- wait for an echo or timeout;
- receive framed packets.

Tetracheilostoma implements `machine.UART`, but it has no peer or serial
transport. This leaves the `thumby.link` import entirely unhandled.

Six games contain 32 direct uses, including Keyboard, TarGoal, Tennis,
Tiny Monster Trainer, TreeTasker, and WallRacer.

Implemented:

- `thumbyLink.link` and `thumby.link` are the same native packet object.
- `init()` succeeds without hardware initialization.
- `send(data)` accepts at most 512 bytes and returns `True` when queued for a
  connected peer, otherwise `False`.
- `receive()` returns the next complete `bytes` payload, or `None`.
- Tetracheilostoma registers libretro's reliable netpacket interface with
  protocol identifier `Thumbulator-Link/1`.
- Exactly one peer is accepted. Packets are versioned and framed as `TL` plus a
  little-endian payload length and the original game payload.
- The worker, process socket, frontend bridge, and netpacket callbacks use
  bounded queues. Queue overflow is surfaced as an error rather than silently
  dropping a completed packet.
- Disconnect status is ordered after already-flushed packets and before
  reconnect traffic, so worker queues are cleared at the connection boundary.

This is asynchronous, application-level multiplayer rather than deterministic
lockstep netplay. Each Thumby instance retains independent timing and game
state; games continue to implement their own handshake and synchronization.
Raw `machine.UART(0)` games are not yet routed through this transport.

### 3. `thumbyHardware` compatibility exports

The native module currently exports:

- `swL`, `swR`, `swU`, `swD`, `swA`, `swB`
- `reset`
- `__version__`

The ROM also exposes:

- `swBuzzer`
- `HWID`
- `IDPin`
- `i2c`
- `spi`

The current corpus uses `swL` through `swB` and `reset` directly. `HWID` is
used by bundled grayscale sources, but Tetracheilostoma normally intercepts
the known grayscale module before that source executes.

Implemented:

- `HWID` is the conservative legacy value `0`; it is a compatibility identity,
  not detected physical hardware.
- `swBuzzer` is backed by `machine.PWM` on pin 28.
- `IDPin` is pin 12 configured as input with pull-up; it reads high in the host
  model.
- `i2c` and `spi` are present and `None`, truthfully representing the absence
  of peer buses in Tetracheilostoma.
- `thumby.thumbyHardware` aliases the registered `thumbyHardware` module.

### 4. `thumby.thumbyHardware`

The ROM normally imports hardware symbols rather than attaching the module to
`thumby`. One game nevertheless calls
`thumby.thumbyHardware.reset()` in Thelda.

Implemented: the registered `thumbyHardware` module is attached as
`thumby.thumbyHardware`, avoiding a game-specific source rewrite.

### 5. `machine.I2C` is absent

The ROM shell and display code import `I2C`; the Tetracheilostoma machine
adapter registers Pin, SPI, UART, ADC, PWM, Timer, memory objects, and reset,
but not I2C.

No current in-scope corpus entrypoint directly constructs `machine.I2C`.
The direct compatibility adapter for `SSD1306_I2C` also does not need actual
I2C transfers.

Recommendation: defer I2C unless full ROM-shell support or a direct game
dependency is added. A stub I2C that reports successful writes without a peer
could hide real behavior errors.

### 6. SSD1306 methods are only partially represented

Tetracheilostoma's
[`ssd1306_compat.py`](../src/tetracheilostoma/runtime/ssd1306_compat.py)
provides:

- `SSD1306`, `SSD1306_SPI`, and `SSD1306_I2C`
- `show`, `contrast`, `invert`, `poweroff`, and `poweron`
- framebuffer methods through `framebuf`

The ROM's `SSD1306` and subclasses additionally expose or call:

- `init_display`
- `reset`
- `write_cmd`
- `write_window_cmd`
- `write_data`

Current direct game use is mostly constructor plus `show`, but the ROM shell
and some third-party display drivers rely on the missing methods.

Recommendation: add no-op `init_display`, `reset`, and command-transfer methods
with validation where their behavior cannot be modeled. This is useful for API
coverage, but should not be presented as emulation of electrical display
initialization.

### 7. Display buffer replacement has identity semantics

The native panel exposes bytearrays backed by the active framebuffer. Mutating
`display.display.buffer` and `display.display.shading` works correctly. Some
games instead replace `buffer` with a new object:

```python
thumby.display.display.buffer = other_buffer
```

Examples exist in Canvas and MineSweep helper libraries. Replacing a normal
module attribute would not retarget Tetracheilostoma's C framebuffer pointer.

Implemented: the panel is a controlled object rather than a Python module.
Reading `buffer` or `shading` returns the original host-backed bytearray.
Assigning a 360-byte buffer copies its contents into that object and preserves
the C framebuffer backing pointer; invalid sizes raise `ValueError`. Mutation,
reassignment, and renderer behavior now share one buffer identity.

### 8. `machine.mem8`, `mem16`, and unsupported addresses

Tetracheilostoma exposes `machine.mem8`, `mem16`, and `mem32`, but only a
restricted set of 32-bit accesses is meaningful. `mem8` and `mem16` raise
`NotImplementedError`; supported `mem32` addresses cover SIO GPIO output and
PWM slice 6 divider/top registers.

No direct corpus use of `mem8` or `mem16` was found. ROM/menu use includes the
watchdog scratch address `0x4005800c`, which is currently unsupported. That
use is not needed for direct game loading.

Recommendation: retain the narrow register adapter. Add watchdog scratch only
if the ROM shell becomes an actual Tetracheilostoma execution path.

### 9. The exposed `emulator` marker is intentionally minimal

Exposing the marker selects software fallback branches in games, but the marker
has no `screen_breakpoint`, `audio_breakpoint`, or `brightness_breakpoint`
attributes. Several bundled grayscale and polysynth files call those methods.
Known Tetracheilostoma adapters normally intercept those libraries before the
calls execute.

Recommendation:

- Keep the marker masked by default.
- Treat marker exposure as a general feature-detection aid, not a full
  `rp2040js` emulator API.
- If exposed fallback branches are supported, add explicit no-op or host-event
  implementations with tests rather than allowing partial `AttributeError`
  behavior.

### 10. Full ROM startup is out of scope

[`main.py`](../deps/thumby-code-editor/CoreThumbyFiles/main.py) and
[`menu.py`](../deps/thumby-code-editor/CoreThumbyFiles/menu.py) require:

- watchdog scratch behavior;
- physical HWID pins;
- I2C/SPI board selection;
- firmware `/Games` layout;
- `main.py` reset/relaunch behavior;
- firmware menu configuration.

Tetracheilostoma is a direct-content native core, so reproducing the firmware
shell would duplicate its frontend/session behavior and is not a useful
compatibility target.

## Covered surfaces

The following ROM-contract areas are broadly covered:

- button objects and aggregate input helpers;
- display dimensions, drawing, sprites, masks, fonts, brightness, FPS, and
  updates;
- display panel buffers and shading for normal mutation;
- audio enable, set, play, stop, and blocking play;
- save name, item, binary data, and persistence operations;
- sprite construction and frame switching;
- Pin, SPI, UART, ADC, PWM, and Timer APIs used by the corpus;
- standard `os`, `json`, `ubinascii`, `gc`, `sys`, and time APIs;
- Viper pointer conversion and selected shifts through source translation.

## Recommended implementation order

1. Expose `thumby.reset` through the existing reset implementation and add a
   focused runtime test.
2. Attach `thumbyHardware` as `thumby.thumbyHardware`.
3. Add the no-peer ROM `thumbyLink` compatibility module and document actual
   multiplayer as unsupported.
4. Add `thumbyHardware.HWID` and `swBuzzer`.
5. Add an SSD1306 method-shape test covering the ROM class contract.
6. Add a mutable-versus-rebound framebuffer test and fix rebinding only if
   authentic games require it.
7. Defer I2C and full ROM startup.

## Sources

The local ROM library is the pinned Code Editor dependency. The authentic
game corpus is the local
[`TinyCircuits-Thumby-Games`](../../TinyCircuits-Thumby-Games/) checkout used
for compatibility and benchmark validation. Existing attribution and
redistribution notes are maintained in [`SOURCES.md`](SOURCES.md).
