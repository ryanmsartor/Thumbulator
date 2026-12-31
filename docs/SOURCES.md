# Sources and licenses

These resources concern the original monochrome Thumby, not Thumby Color.
License descriptions below apply to the linked material, not automatically to
other files in the same project. Check individual notices and dependencies
before copying, adapting, or distributing code, firmware, or assets.

## Source inventory

| Source | Role |
| --- | --- |
| libretro-common | Vendored MIT header shared by both cores. |
| TinyCircuits MicroPython fork | Tetracheilostoma runtime and Thumbulator's LittleFS v2 dependency. |
| Thumby Code Editor | Firmware, boot ROM, API references, test assets and the adapted sprite module. |
| RP2040, board, display and flash documentation, Pico SDK and boot ROM | Hardware references for Thumbulator. |
| rp2040js | Hardware and editor ROM references. |
| UF2 specification | Reference for the original firmware image decoder. |
| Thumby grayscale library | API reference for the original Tetracheilostoma adapter. |
| Thumby games and Code Editor fonts | Local compatibility inputs. The embedded fallback fonts have separate sources. |

The repository's [implementation notes](IMPLEMENTATION.md) describe core
behavior. The [compatibility matrix](GAME_COMPATIBILITY.md) lists tested paths.

## Implementation references

The Thumbulator RP2040 GPIO interrupt registers, IRQ routing, NVIC priorities,
and exception entry/return behavior are implemented from the hardware
descriptions in the [RP2040 datasheet](https://datasheets.raspberrypi.org/rp2040/rp2040-datasheet.pdf),
particularly sections 2.3, 2.4, and 2.19. This is a documentation reference;
no implementation code was copied or translated from it.

Tetracheilostoma's bounded, read-only `TIMERAWL` register model also uses the
RP2040 datasheet's timer and IO_BANK0 GPIO status register descriptions as
references; its guest-clock and bounded output-bit models are original and do
not reproduce the peripheral hardware.

The Linux worker uses constants from
[`linux/memfd.h`](https://github.com/torvalds/linux/blob/master/include/uapi/linux/memfd.h)
and [`linux/fcntl.h`](https://github.com/torvalds/linux/blob/master/include/uapi/linux/fcntl.h)
and syscall numbers from the [ARM EABI table](https://github.com/torvalds/linux/blob/master/arch/arm/tools/syscall.tbl)
and [arm64 definitions](https://github.com/torvalds/linux/blob/master/include/uapi/asm-generic/unistd.h).
No kernel implementation code was copied.

Tetracheilostoma embeds the pinned Code Editor's
[`thumbySprite.py`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/CoreThumbyFiles/lib/thumbySprite.py),
copyright Mason Watmough, Jason Marcum, and Ben Rose for TinyCircuits and
licensed GPL-3.0-or-later. The build removes its `micropython.native`
decorators for the host runtime; the remaining source is used as supplied.
The source and its license notice must accompany distributions as required by
its license.

Tetracheilostoma’s custom-font support follows the `setFont` behavior in
[`thumbyGraphics.py`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/CoreThumbyFiles/lib/thumbyGraphics.py),
by Mason Watmough, Jason Marcum, and Ben Rose for TinyCircuits
(GPL-3.0-or-later). No implementation code was copied.

Tetracheilostoma's original SSD1306 adapter follows the buffer, presentation
and control interfaces in the pinned
[`ssd1306.py`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/CoreThumbyFiles/lib/ssd1306.py)
and the TinyCircuits MicroPython fork's
[`drivers/display/ssd1306.py`](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/drivers/display/ssd1306.py).
No implementation code was copied. `os.uname()` uses the pinned MicroPython
fork's [`extmod/moduos.c`](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/extmod/moduos.c)
implementation and build version (MicroPython contributors; MIT license).

The contiguous dual-plane display adapter is original code informed by the
[Umby&Glow display driver](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/blob/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/Umby%26Glow/display.py)
and its callers, credited to John van Leeuwen and Auri in the game. No game
implementation code was copied; original files remain local test inputs.

The SSD1306 grayscale compatibility adapter is original code. Its grayscale plane
mapping follows the public buffer layout in David Steinberg's
[Journey3Dg driver](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/blob/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/Journey3Dg/ssd1306grey.py).
The PWM register handling
uses the RP2 PWM frequency formula in the pinned MicroPython fork's
[`machine_pwm.c`](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/ports/rp2/machine_pwm.c).
No game implementation code was copied or translated. Journey3Dg's source and
the test inputs remain in the external local game checkout.

Tetracheilostoma's original hardware adapter follows the button-pin and reset
interfaces in [`thumbyHardware.py`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/CoreThumbyFiles/lib/thumbyHardware.py),
by Mason Watmough, Jason Marcum, and Ben Rose for TinyCircuits
(GPL-3.0-or-later). No implementation code was copied.

Tetracheilostoma’s original save adapter follows the API and JSON/byte encoding of
[`thumbySaves.py`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/CoreThumbyFiles/lib/thumbySaves.py),
by Mason Watmough, Jason Marcum, and Ben Rose for TinyCircuits (GPL-3.0-or-later).
It is an independent implementation; no source code was copied.

Tetracheilostoma includes an adapted copy of the pinned TinyCircuits fork's
[`extmod/modframebuf.c`](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/extmod/modframebuf.c),
Copyright Damien P. George (MIT). The copy retains its license notice and adds
buffer, dimension and argument checks; its buffer protocol is disabled.

The in-process execution investigation references the pinned MicroPython fork's
[`py/vm.c`](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/py/vm.c)
(Damien P. George and Paul Sokolovsky),
[`ports/unix/mpthreadport.c`](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/ports/unix/mpthreadport.c)
(Damien P. George for Pycom),
[`ports/unix/modtime.c`](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/ports/unix/modtime.c)
(Paul Sokolovsky and Damien P. George), and
[`py/modbuiltins.c`](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/py/modbuiltins.c)
(Damien P. George), all MIT-licensed. The existing checkpoint probe adapts a
VM suspension sequence as credited in its source; the stop probe is original.

The Tetracheilostoma VM profile adds original, diagnostic-only counters to the
pinned fork's `py/vm.c`, `py/runtime.c`, `py/map.c`, and `py/obj.c`. They are
compiled only when `TETRACHEILOSTOMA_VM_PROFILE` is enabled; normal builds
compile the hook sites out.

### Tetracheilostoma worker licenses

On Linux, the shared core contains the complete native worker executable.
Embedding it does not remove the licenses of the components in that executable
or the GPL obligations for the combined distribution. For this build:

- The pinned [TinyCircuits MicroPython fork](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/LICENSE) is
  primarily MIT-licensed. The MIT notice is copied into
  [`docs/licenses/MICROPYTHON-MIT.txt`](licenses/MICROPYTHON-MIT.txt) for the
  binary package; individual files still need review for additional notices.
- MicroPython's enabled regular-expression module includes `lib/re1.5`.
  The pinned TinyCircuits fork is commit
  `04d97bf4e61a9cb288d8337d3305067b7b668556`. It contains the module sources,
  but not their referenced `lib/re1.5/LICENSE`; the source history records the
  code's move into `lib/re1.5` at commit
  `d1d172f536247df4716b76b105a875477ea75d65`. The upstream
  [re1.5 license](https://github.com/pfalcon/re1.5/blob/master/LICENSE) is
  BSD-3-Clause; its notice is included in
  [`docs/licenses/RE1.5-BSD-3-Clause.txt`](licenses/RE1.5-BSD-3-Clause.txt).
  The imported headers identify Russ Cox and Paul Sokolovsky and refer to that
  missing license file. This supports the bundled BSD-3-Clause notice, though
  the exact original license revision remains unavailable in the pinned fork.
- MicroPython's enabled `uzlib` sources carry the license notice in
  `lib/uzlib/tinflate.c` and related files. The notice is included in
  [`docs/licenses/UZLIB-LICENSE.txt`](licenses/UZLIB-LICENSE.txt); retain it
  and mark altered source versions.
- The included `lib/crypto-algorithms/sha256.c` and header state that their
  author released them into the public domain.
- The embedded, modified `thumbySprite.py` is GPL-3.0-or-later as described
  above; the fallback font and libretro header have their separate notices
  described below.

The Tetracheilostoma release includes a corresponding source archive with a
manifest of the project and submodule revisions. Review the worker dependencies
and notices for each distribution, including any statically linked toolchain
libraries.

### Local compatibility inputs

The [game inventory](GAME_COMPATIBILITY.md) and local tests use
[TinyCircuits-Thumby-Games at `5e1c52ff246d55da4c63d656c778447bbe7ba2f8`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8).
Inputs include `1nvader/1nvader.py`, `Coinflip/coin.bin`, `Magic8Ball/Magic8Ball.py`,
`TinyCalc/TinyCalc.py`, `Fifteen/Fifteen.py`, `Langton/Langton.py`,
`TinyBlocks/TinyBlocks.py`, `TimePlanner/events.py`,
`Thumbdoku` and its companions, `Canvas`, `HollowSeeker`, `TheTowers`,
`vpoker`, `Thexecutor`, `Bugdivers`, `DVD-Corner-Remix`, `Float`,
`MineSweep`, `EscapeRoom2`, `SwordPlay`, `TinySh`, `Thario` and
`Journey3Dg`,
[OSMods](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/OSMods),
[SongOfMorus](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/SongOfMorus),
[ThumbCommander](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/ThumbCommander),
[ThumbWeb](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/ThumbWeb),
[Tiny Monster Trainer](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/Tiny_Monster_Trainer),
[TinyFreddy](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/TinyFreddy),
[TinyGolf](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/TinyGolf) by Daniel Schroeder,
[MidiPlayer](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/MidiPlayer),
[PSdemo](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/PSdemo),
[BadApple](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/BadApple)
and [XirbysDreamland](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/XirbysDreamland).
The masked-marker compatibility audit also inspected the local source for
[DemoRT](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/DemoRT),
[RocketCup](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/RocketCup),
[Thexecutor](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/Thexecutor),
[Tinymine](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/Tinymine),
[Umby&Glow](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/Umby%26Glow), and
[Orion_Trail_Beta](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/Orion_Trail_Beta).
DemoRT, by Will DiSanto, supplies the local
[`DemoRT.py`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/blob/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/DemoRT/DemoRT.py)
fallback and `thumbyrt.mpy` used for the raytracing investigation. A temporary
C translation of the fallback was evaluated and removed; it is not included in
the project. The synthetic reference test runs the user-supplied local module
without copying game source or the module into the repository. No redistribution
license for those game files was established in the local checkout.
The BadApple buffer adapters are original code. Local tests also use the
Code Editor's `CoreThumbyFiles/lib/font5x7.bin` and `font8x8.bin`.
The ThumbCommander source-substitution investigation also referenced xris99's
[upstream source at `6308d0d`](https://github.com/xris99/ThumbCommander/tree/6308d0dac8e3391e99c89e4fd70124322f259687)
and the pinned MicroPython fork's [`.mpy` format documentation](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/docs/reference/mpyfiles.rst)
and [architecture flags](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/py/persistentcode.h).
The upstream entrypoint differs from the local arcade version; no game code was copied into this project.
TinyFreddy credits TransitorTestor for its bundled polysynth; MidiPlayer credits
transistortester for `polysynth.py` and `midi.py`. The adapter independently
models the documented control and waveform behavior of those local synth
sources; it is a behavioral translation, not a copied implementation. The
pinned Code Editor's `thumbyAudio.py` was also referenced when investigating
the emulator audio breakpoint. No game source or assets are distributed here.
These game and font inputs are excluded from release packages. Check each
asset's terms before reuse.

DiscDungeon's `numberFont.bin` is a zero-byte tracked asset in the pinned
[`5e1c52f` corpus revision](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/blob/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/DiscDungeon/numberFont.bin)
and current upstream [`master`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/blob/master/DiscDungeon/numberFont.bin).
It was introduced empty in the 2023
[`Added DiscDungeon game` commit](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/commit/55b0919a55e168b6df4b5144b7a9e7a6a2c45b12);
the parent commit does not contain the file. The missing numeric glyphs are an
upstream asset omission, not a loss in the local game checkout.

### Default 5x7 font provenance

The 480-byte Code Editor font at pinned revision
`5b3710cc100a5e9aefeb627bb5b4e166abebc879` has SHA-256
`b5b0f5519c936a68d92e4a334390bb4270db4ef2db3e6370e41fc96da4c54175`.
Its bitmap is byte-for-byte identical to the 480 values in the
[Procyon AVRlib `font5x7.h`](https://ccrma.stanford.edu/courses/250a-fall-2003/docs/avrlib-new/font5x7_8h-source.html),
which identifies Pascal Stang as author and is dated October 19, 2001. The
[archived AVRlib documentation](https://ccrma.stanford.edu/courses/250a-fall-2003/docs/avrlib-new/main.html)
was generated in 2003. The match establishes identical bitmap data, not the
precise route by which it reached TinyCircuits or ownership of the glyphs.

The Code Editor's Git history has the same bitmap in
[`testing/ThumbyGames/lib/font5x7.bin`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/commit/6c3592f339a9c2dcfa4c213d5d8cff6019be2a01)
in December 2021; its [root GPL-3.0 license file](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/commit/75f1c787743e8c52da4a87f4e157f864285d3e75)
was added in June 2022. This is evidence of the repository's licensing, not
confirmation that TinyCircuits can license every third-party asset.

The archived AVRlib font header names its author but contains no explicit
license. Its accompanying [`glcd.c`](https://ccrma.stanford.edu/courses/250a-fall-2003/docs/avrlib-new/glcd_8c-source.html)
includes that header and says it is distributed under the GNU Public License
without specifying a version. A [downstream project](https://github.com/fnoop/flirone-v4l2/blob/b07e3a1d065befbb92aafcb2981638a22934bb13/src/font5x7.h)
interprets a similar notice in another AVRlib source file as allowing later
GPL versions, but that is not an explicit license grant for the font header.

**Distribution status:** promising GPL-compatible evidence, but no
font-specific grant or authoritative confirmation of its provenance was
identified. Before embedding the bitmap in a distributed core, seek
confirmation from TinyCircuits and, if necessary, the original rights holder
that these exact bitmap values may be redistributed under GPL-3.0 or a
compatible license. Preserve applicable attribution and notices, and provide
corresponding source as required. The core instead uses the fallback below
unless the user supplies a font; embedding the original would not avoid
redistribution obligations.

### Embedded fallback fonts

Tetracheilostoma embeds the X11 `misc-fixed` 5x7 font from the
[Unicode X11 font package](https://www.cl.cam.ac.uk/~mgk25/ucs-fonts.html).
The `5x7.bdf` file in the linked
[source archive](https://www.cl.cam.ac.uk/~mgk25/download/ucs-fonts.tar.gz)
has SHA-256
`4371f26897dda5bb16aaca76016ec0fb4f5d6e5a06a645656a2a17e19f74450a`
and states: "Public domain font.  Share and enjoy." The package maintainer
states that the original ASCII font's creators are not documented and that
the Unicode-extension contributors retained the public-domain notice.

The embedded data converts the 5x7 bounding box from seven top-to-bottom
bitmap rows to five columns with the top pixel in the least-significant bit.
It uses Unicode U+0020 through U+007E in ASCII order and maps U+2190 (left
arrow) to slot 0x7F, matching the original font's character assignment.
This is a visually different fallback, not an exact Thumby font replacement.

The `/lib/font3x5.bin` fallback uses the ASCII glyphs from Adafruit's
[TomThumb font](https://os.mbed.com/users/oliverb/code/Adafruit-GFX-Library-master/file/3bf8ef959338/Fonts/TomThumb.h/),
converted from 3-bit scanlines to the target's three column bytes per glyph.
The source header credits Brian J. Swetland and Vassilii Khachaturov for the
original 3x5 font, and Robey Pointer for readability modifications. It grants
use under the 3-clause BSD license. The 96th slot uses the public-domain X11
left-arrow glyph. This conversion preserves ASCII 0x20–0x7e plus that arrow
at slot 0x7f; it does not copy the unverified Code Editor `font3x5.bin`.

The full original copyright, conditions, and disclaimer are retained in
[`docs/licenses/TOMTHUMB-BSD-3-Clause.txt`](licenses/TOMTHUMB-BSD-3-Clause.txt).

The `/lib/font8x8.bin` fallback pads the documented public-domain X11 5x7
glyphs by one blank column on the left and two on the right. It keeps the
original seven bitmap rows in the 8-row cell, with 96 glyphs including the
left arrow at slot 0x7f. This avoids redistributing the Code Editor's
`font8x8.bin`, whose font-specific terms remain unverified.

### Hardware and format provenance

The [UF2 format specification](https://github.com/microsoft/uf2/blob/master/README.md)
describes the firmware image format. **License:** [MIT](https://github.com/microsoft/uf2/blob/master/LICENSE.txt);
the decoder is an original implementation, not copied from the reference.

Divider behavior and latency were checked against the Pico SDK's
[SIO register definitions](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/sio.h)
and [divider interface](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/hardware_divider/include/hardware/divider.h).
The [Cortex-M0+ Technical Reference Manual instruction summary](https://support.arm.com/documentation/ddi0484/c/Programmers-Model/Instruction-set-summary)
describes instruction cycle counts and the distinction between single-cycle
I/O and other memory accesses. It informed investigation of the reference
scheduler; instruction timing is not implemented from it yet.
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
[ROSC registers](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/rosc.h),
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
headers from the Pico SDK revision pinned by MicroPython. The clock
initialization sequence follows the SDK's
[clock implementation](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/hardware_clocks/clocks.c).
PLL initialization follows its [PLL implementation](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/hardware_pll/pll.c).
SPI initialization and FIFO usage were checked against its
[SPI implementation](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/hardware_spi/spi.c).
Timer alarm and interrupt behavior was also checked against the pinned
MIT-licensed [rp2040js timer](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/rp2040js/src/peripherals/timer.ts).
Barrier and spinlock usage follows its [synchronization header](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/hardware_sync/include/hardware/sync.h).
The XOSC startup
sequence follows its [XOSC implementation](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/hardware_xosc/xosc.c).
The supported XIP
configuration and boot exit sequence follow its
[Winbond second-stage bootloader](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/boot_stage2/boot2_w25q080.S)
and [exit helper](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/boot_stage2/asminclude/boot2_helpers/exit_from_boot2.S).
The 32-clock all-high flash-exit sequence also follows the BSD-3-Clause
[boot ROM flash implementation](https://github.com/raspberrypi/pico-bootrom-rp2040/blob/ef22cd8ede5bc007f81d7f2416b48db90f313434/bootrom/program_flash_generic.c);
the model does not copy its implementation.
The SDK's [watchdog implementation](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/hardware_watchdog/watchdog.c)
describes the watchdog tick.

Thumb instruction encodings and behavior were also checked against the
MIT-licensed [rp2040js implementation](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/rp2040js/src/rp2040.ts)
in the pinned Code Editor submodule, including its exception stacking and return
logic. The
[Arm instruction reference](https://mikhailarkhipov.github.io/ARM-doc/A32/cmp_r.html)
describes the `CMP` encoding (copyright Arm, all rights reserved; no code copied).

## Libretro

- [Canonical libretro.h](https://github.com/libretro/libretro-common/blob/0dba3604873f41c37cd166dfb700a335743cc343/include/libretro.h)
  defines the frontend/core API. The unmodified copy in
  [`src/shared/libretro/libretro.h`](../src/shared/libretro/libretro.h) is from libretro-common commit
  `0dba3604873f41c37cd166dfb700a335743cc343`; SHA-256:
  `c514c89581056191046860cba32d5a2ec61d694c7d054f08041cf0720a3c55f9`.
  **License:** MIT, with copyright and permission notice in the header itself.
  This license statement is specific to the header, not all of libretro-common.
- [Developing libretro cores](https://docs.libretro.com/development/cores/developing-cores/)
  explains the core lifecycle and points to examples.
  **License:** [MIT](https://github.com/libretro/docs/blob/master/LICENSE)
  for the documentation repository.

## Hardware and peripherals

- [Thumby specifications and API documentation](https://thumby.us/) describe
  the RP2040, 72x40 monochrome display, controls, sound, and programming API.
  See the [API reference](https://thumby.us/API/Get-Started/).
  **License:** the [website repository](https://github.com/TinyCircuits/Thumby-Website)
  has a [GPL-3.0 license file](https://github.com/TinyCircuits/Thumby-Website/blob/main/LICENSE);
  check individual assets and notices.
- The pinned Thumby API's [`thumbyHardware.py`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/CoreThumbyFiles/lib/thumbyHardware.py)
  identifies the six button GPIO pins and pull-ups; [`thumbyButton.py`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/CoreThumbyFiles/lib/thumbyButton.py)
  confirms their active-low behavior. The GPIO mapping is an original implementation.
- [SSD1306 controller datasheet](https://cdn-shop.adafruit.com/datasheets/SSD1306.pdf)
  documents display commands, graphics RAM addressing, segment remapping and COM offset/remapping
  (tables 10-1 and 10-2), used in the original controller and static panel
  mapping models; no implementation was copied. **License:** copyright 2008
  Solomon Systech Limited; no redistribution license was identified.
- [SSD1315 datasheet](https://github.com/janhavelka/SSD1315/blob/a3c32c2afab163018847fbd9cdd2f2d8248a9796/docs/SSD1315_datasheet.pdf),
  Appendix IV, documents the IREF selection command used in the optional
  undocumented extension; no implementation was copied. **License:** Solomon
  Systech documentation; no redistribution license was identified. The fitted
  Thumby display controller has not been verified to be an SSD1315.
- [Thumby hardware design](https://github.com/TinyCircuits/ASM4008-TinyCircuits-Thumby)
  contains schematics and board revisions for wiring and components.
  The [referenced schematic](https://github.com/TinyCircuits/ASM4008-TinyCircuits-Thumby/blob/3e866e2bc1069ab494d4ac092ce753eb7e12ddcf/design_files/ASM4008.sch)
  associates the 16-Mbit SPI flash device set and part number AS-ITM-00628
  with W25Q16JVUXIQ, but its instantiated part value says AT24C512C. The exact
  fitted component therefore still needs independent verification. The display
  is identified as AS-ITM-00485, a 0.42-inch 72x40 OLED, without identifying
  its controller.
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
- The Pico SDK's RP2040
  [DMA register definitions](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/dma.h)
  document channel registers and reset values. The model is original; no
  implementation was copied. Its [DREQ definitions](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/dreq.h)
  identify SPI transfer requests. **License:** BSD-3-Clause.
- The Pico SDK's RP2040
  [PWM register definitions](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/pwm.h)
  and [PWM API](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/hardware_pwm/include/hardware/pwm.h)
  inform the original PWM approximation. No implementation was copied.
  **License:** BSD-3-Clause.
- The Pico SDK's RP2040
  [PSM register definitions](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/psm.h)
  and [core-1 reset sequence](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/pico_multicore/multicore.c)
  inform the original core-1 reset model. The SIO definitions and boot ROM
  source also informs the mailbox and core-1 launch model; the
  SDK's [multicore API](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/pico_multicore/include/pico/multicore.h)
  documents clearing FIFO errors. No
  implementation was copied. **License:** BSD-3-Clause.
- [RP2040 boot ROM source](https://github.com/raspberrypi/pico-bootrom/tree/ef22cd8ede5bc007f81d7f2416b48db90f313434)
  documents the boot-time
  [flash initialization and SPI transfers](https://github.com/raspberrypi/pico-bootrom/blob/ef22cd8ede5bc007f81d7f2416b48db90f313434/bootrom/program_flash_generic.c).
  **License:** [BSD-3-Clause](https://github.com/raspberrypi/pico-bootrom/blob/ef22cd8ede5bc007f81d7f2416b48db90f313434/LICENSE.TXT)
  for that source file; the repository has separately licensed files.
- [Winbond W25Q16JV-DTR datasheet](https://www.winbond.com/resource-files/W25Q16JV_DTR%20RevI%2005252026%20Plus.pdf)
  describes the 2 MiB device, SPI instructions, status, and signal behavior.
  **License:** copyrighted manufacturer documentation; no redistribution
  license was identified. Check applicability to the exact fitted variant.
- [rp2040js](https://github.com/wokwi/rp2040js) is an existing RP2040 emulator
  useful for understanding implementation approaches and testing.
  **License:** [MIT](https://github.com/wokwi/rp2040js/blob/main/LICENSE).
  The pinned Code Editor's [`bootrom.bin`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/bootrom.bin)
  maps its flash-program entry to `BKPT 27`, handled as a host flash copy by
  the bundled [`rp2040.ts`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/rp2040js/src/rp2040.ts).
  Thumbulator's C implementation of this editor-specific hook is original.

## Firmware, API and game sources

- [Thumby Code Editor](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor)
  contains an emulator, firmware images, and
  [Thumby API files](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/tree/master/CoreThumbyFiles/lib),
  including the modified SSD1306 display driver. The
  [`deps/thumby-code-editor`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/tree/5b3710cc100a5e9aefeb627bb5b4e166abebc879) submodule includes
  the editor repository at `5b3710cc100a5e9aefeb627bb5b4e166abebc879`.
  The original board and framebuffer implementations use
  [`thumbyHardware.py`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/CoreThumbyFiles/lib/thumbyHardware.py)
  and [`thumbyGraphics.py`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/CoreThumbyFiles/lib/thumbyGraphics.py)
  as references for SPI wiring, pixel layout and drawing. The
  [brightness range](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/CoreThumbyFiles/lib/thumbyGraphics.py#L104-L111)
  comes from the same API. The line drawing test oracle adapts the
  GPL-3.0-or-later routine by Mason Watmough, Jason Marcum and Ben Rose.
  [`menu.py`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/CoreThumbyFiles/menu.py) supplies
  the boot menu reference.
  The firmware boot test reads the pinned `TClogo.bin`, `thumbyLogo.bin`, and
  `font5x7.bin` assets to verify startup and menu frames, and references
  `main.py` and `menu.py` for their placement; it does not copy these assets
  into Thumbulator. Their individual distribution terms still require
  verification.
  The native input adapter follows the public pressed-state API in
  [`thumbyButton.py`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/CoreThumbyFiles/lib/thumbyButton.py).
  The native tone callback follows the nonblocking `play` interface in
  [`thumbyAudio.py`](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/CoreThumbyFiles/lib/thumbyAudio.py).
  **License:** repository [GPL-3.0 license file](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/master/LICENSE);
  some API files specify GPL-3.0-or-later, while the bundled
  [rp2040js](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/master/rp2040js/LICENSE)
  is MIT. Check each file, firmware image, and asset separately before reuse.
- [TinyCircuits' MicroPython fork](https://github.com/TinyCircuits/micropython)
  provides the targeted runtime and is included as the
  [`deps/micropython`](https://github.com/TinyCircuits/micropython/tree/04d97bf4e61a9cb288d8337d3305067b7b668556) submodule. Its pinned revision
  `04d97bf4e61a9cb288d8337d3305067b7b668556` is on the `thumby-1.19.1`
  branch. The Code Editor's `ThumbyFirmware.uf2` contains the build string
  `MicroPython v1.18-624-gef54c1377 on 2025-03-07`, which refers to an older
  short revision. The firmware and source revisions are distinct. The
  [upstream MicroPython project](https://github.com/micropython/micropython)
  is also a useful reference. The optional native development build uses the
  fork's [`ports/unix`](https://github.com/TinyCircuits/micropython/tree/04d97bf4e61a9cb288d8337d3305067b7b668556/ports/unix) directly; it does not
  copy its implementation into project source files. The native runtime also
  references the fork's [embedding example](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/examples/embedding/README.md)
  and Unix port initialization. The execution poll uses MicroPython's
  [`MICROPY_VM_HOOK_LOOP`](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/py/mpconfig.h) extension point.
  The fork's [native emitter](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/py/emitnative.c)
  and [object representation](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/py/obj.h)
  were consulted for the Viper investigation; no implementation was copied.
  The [machine compatibility classes](../src/tetracheilostoma/runtime/machine_compat.c)
  are original code.
  The isolated checkpoint experiment adapts the yield-state handling in
  [`py/vm.c`](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/py/vm.c); its
  [probe header](../tests/tetracheilostoma/checkpoint_vm/usermods/probe/probe.h) retains the
  upstream copyright and MIT notice. It is not part of the production runtime.
  The native variant also enables the fork's existing optional
  [`random` helpers](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/extmod/modurandom.c); no random
  implementation is copied. The fork's
  [`framebuf` module](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/extmod/modframebuf.c) was reviewed
  and is excluded from the build.
  **License:** primarily [MIT](https://github.com/TinyCircuits/micropython/blob/04d97bf4e61a9cb288d8337d3305067b7b668556/LICENSE), with listed
  exceptions and third-party components under other terms.
- [Thumby grayscale library](https://github.com/Timendus/thumby-grayscale)
  and its [`thumbyGrayscale.py`](https://github.com/Timendus/thumby-grayscale/blob/main/lib/thumbyGrayscale.py)
  provide the API and hardware behavior reference. Tetracheilostoma's
  [adapter](../src/tetracheilostoma/runtime/grayscale_compat.c) is original
  code. Neither core incorporates the library. Its README warns that the
  flickering effect may be unsuitable for people with epilepsy.
  **License:** the library file states GPL-3.0-or-later; the repository
  includes the [GPL-3.0 license text](https://github.com/Timendus/thumby-grayscale/blob/main/LICENSE).
  Check other files and assets separately before distribution.
- [littlefs](https://github.com/littlefs-project/littlefs) documents and
  implements a flash filesystem relevant to MicroPython images. The firmware
  core links the pinned fork's `lib/littlefs/lfs2.c` and `lfs2_util.c`; its
  storage layout and mount parameters follow the pinned RP2040 port and VFS.
  **License:** [BSD-3-Clause](https://github.com/littlefs-project/littlefs/blob/v2.5.0/LICENSE.md):

  > Copyright (c) 2022, The littlefs authors.
  >
  > Copyright (c) 2017, Arm Limited. All rights reserved.
  >
  > Redistribution and use in source and binary forms, with or without modification,
  > are permitted provided that the following conditions are met:
  >
  > - Redistributions of source code must retain the above copyright notice, this
  >   list of conditions and the following disclaimer.
  > - Redistributions in binary form must reproduce the above copyright notice, this
  >   list of conditions and the following disclaimer in the documentation and/or
  >   other materials provided with the distribution.
  > - Neither the name of ARM nor the names of its contributors may be used to
  >   endorse or promote products derived from this software without specific prior
  >   written permission.
  >
  > THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS" AND
  > ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED
  > WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE
  > DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
  > ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES
  > (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES;
  > LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON
  > ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT
  > (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
  > SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
- [Thumby games](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games)
  provide local compatibility inputs. **License:** no repository-wide
  license was found; games and assets may have different rights holders and
  terms. Check each game and obtain permission where needed before reuse or
  distribution.

## Project license and distribution

Original work in both cores is licensed under GPL-3.0-or-later; the GPL
version 3 text is in [LICENSE.md](../LICENSE.md). Third-party material retains
its own licenses, and distribution obligations depend on what is actually
copied, linked, modified, or distributed:

- The imported MIT header and primarily MIT-licensed MicroPython are used in
  the builds as described above. Preserve applicable notices and verify the
  exact MicroPython build and its non-MIT components separately. The
  MIT-licensed rp2040js and BSD-3-Clause SDK are references, not linked core
  dependencies. The firmware core links BSD-3-Clause littlefs as noted above.
- Tetracheilostoma embeds GPL-3.0-or-later Thumby API code and a test adapts
  its graphics routine. Distribution of the resulting covered work requires
  GPL compliance; an exclusively MIT- or BSD-3-Clause-licensed combined work
  would not suffice.
- Shipping GPL-covered firmware or API files separately alongside the core is
  a different fact pattern from incorporating their code into it. Preserve
  their applicable notices and comply with their source and distribution
  obligations; whether the core is a separate work or part of a combined work
  depends on the actual integration and distribution. User-supplied firmware
  also does not by itself settle that question.
- CC BY-SA design files, the RP2040 datasheet's restrictions, unlicensed games,
  and bundled firmware/assets require separate review. Do not assume a
  software license selection overrides their terms or permits copying them.

Before distributing a build, identify the required MicroPython configuration
and dependencies, decide how to distribute the Thumby API/firmware, and assess
the exact files and their licenses. Seek qualified legal advice where needed,
especially for combined works or the datasheet's stated restrictions.
