# Sources and licenses

These resources concern the original monochrome Thumby, not Thumby Color.
License descriptions below apply to the linked material, not automatically to
other files in the same project. Check individual notices and dependencies
before copying, adapting, or distributing code, firmware, or assets.

## Roles in the two cores

The table distinguishes dependencies, compatibility targets and references.
The pinned editor firmware's build string identifies the same short revision
as the pinned MicroPython fork, but does not establish an identical build.
See [IMPLEMENTATION.md](IMPLEMENTATION.md) for current behavior.

| Source | Role |
| --- | --- |
| Canonical libretro.h | Vendored MIT header used by both cores. |
| TinyCircuits MicroPython fork | Built into Tetracheilostoma's worker; the runtime targeted by Thumbulator is supplied inside firmware, not linked to its core. |
| Thumby Code Editor and API | Pinned submodule supplying firmware, boot ROM, API references and test assets. Tetracheilostoma embeds the modified `thumbySprite.py`; Thumbulator executes user-supplied firmware. |
| RP2040, board, display and flash documentation; Pico SDK and boot ROM | Hardware behavior references for Thumbulator, not linked dependencies; individual document terms require review. |
| rp2040js | Reference for hardware behavior and the Code Editor's ROM hook; not linked into either core. |
| UF2 specification | Reference for Thumbulator's original image decoder. |
| Thumby grayscale library | Planned compatibility and eventual inclusion; not yet integrated. Each core needs a suitable approach. |
| littlefs | The firmware core links the pinned MicroPython fork's LittleFS v2 code to stage Python content in a session-owned flash image. |
| Thumby games and Code Editor font assets | Local compatibility test inputs; not redistributed as project files. The separately sourced fallback font is embedded. |

The compatibility matrix in
[`GAME_COMPATIBILITY.md`](GAME_COMPATIBILITY.md) was derived from the local
TinyCircuits-Thumby-Games checkout at commit
`5e1c52ff246d55da4c63d656c778447bbe7ba2f8`, plus the verified test evidence
and implementation limitations recorded in this repository. It records
theoretical status and known blockers; it does not claim that untested games
have been executed.

Thumbulator requires a compatible firmware image and boot ROM. A user-supplied
image does not itself establish permission to redistribute its contents.

## Implementation references

The Thumbulator RP2040 GPIO interrupt registers, IRQ routing, NVIC priorities,
and exception entry/return behavior are implemented from the hardware
descriptions in the [RP2040 datasheet](https://datasheets.raspberrypi.org/rp2040/rp2040-datasheet.pdf),
particularly sections 2.3, 2.4, and 2.19. This is a documentation reference;
no implementation code was copied or translated from it.

The Linux worker image uses the kernel UAPI definitions for memfd flags in
[`linux/memfd.h`](https://github.com/torvalds/linux/blob/master/include/uapi/linux/memfd.h)
and file-sealing commands in
[`linux/fcntl.h`](https://github.com/torvalds/linux/blob/master/include/uapi/linux/fcntl.h).
Fallback sealing constant values support older glibc headers; no kernel
implementation code was copied. The memfd syscall fallback uses the Linux
ARM EABI and arm64 syscall numbers from the kernel
[`arch/arm/tools/syscall.tbl`](https://github.com/torvalds/linux/blob/master/arch/arm/tools/syscall.tbl)
and
[`include/uapi/asm-generic/unistd.h`](https://github.com/torvalds/linux/blob/master/include/uapi/asm-generic/unistd.h)
when older headers do not define them.

The native development build embeds the pinned Code Editor's
[`thumbySprite.py`](../deps/thumby-code-editor/CoreThumbyFiles/lib/thumbySprite.py),
copyright Mason Watmough, Jason Marcum, and Ben Rose for TinyCircuits and
licensed GPL-3.0-or-later. The build removes its `micropython.native`
decorators for the host runtime; the remaining source is used as supplied.
The source and its license notice must accompany distributions as required by
its license.

### Experimental native worker distribution

On Linux, the shared core contains the complete native worker executable.
Embedding it does not remove the licenses of the components in that executable
or the GPL obligations for the combined distribution. For this build:

- The pinned [TinyCircuits MicroPython fork](../deps/micropython/LICENSE) is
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

The release workflow now sets `TETRACHEILOSTOMA_STATIC_WORKER=OFF` and checks
the embedded worker ELF as well as each libretro core for architecture and
glibc symbol floors. The inspected local native worker is dynamically linked
to `libc.so.6` and `libm.so.6`, like a normal Linux executable. This avoids
embedding static glibc in the release worker, but the cross-toolchain output
and its shared-library requirements still need inspection when the workflow
runs. The release workflow packages the cores, info file, license text,
source inventory and notices in the binary ZIP. It also creates
`tetracheilostoma_source.tar.gz` from the exact project revision, the full
pinned MicroPython source tree, and the Code Editor's required
`thumbySprite.py` and GPL license. Its manifest records both submodule
revisions and notes that optional nested MicroPython submodules are omitted
because this Unix build disables their dependent features. The source archive
is attached to the same release and workflow artifact. This addresses the
source-bundle gap for the checked-in build inputs. The
[workflow run for project revision `3becbb9`](https://github.com/ryanmsartor/Thumbulator/actions/runs/51910743953/job/160495206236)
failed during ARM64 CMake configuration because the runtime guard rejected
cross-compilation. The guard was corrected, and the next
[run at `61b2c46`](https://github.com/ryanmsartor/Thumbulator/actions/runs/51911916204/job/160498947376)
configured successfully but failed during the MicroPython build because the
toolchain image lacked `python3`. The workflow source was updated to install
Python 3 in each toolchain container when it is missing. The subsequent
[run for revision `dfcf94b`](https://github.com/ryanmsartor/Thumbulator/actions/runs/51912519529/job/160501448482)
failed at the same command, but its logged build script did not contain the
installer, so it did not exercise that update. The next
[run at `aced1d9`](https://github.com/ryanmsartor/Thumbulator/actions/runs/51914009966/job/160505597178)
used Python 3 and target-prefixed binutils. ARM64 passed; ARMHF then failed
because its headers omitted memfd/sealing constants. The next
[run at `9a9e1bd`](https://github.com/ryanmsartor/Thumbulator/actions/runs/51959110981/job/160648084632)
showed that the toolchain also lacks `linux/memfd.h`. The worker image code
now defines the small set of Linux UAPI constants it uses, so the build does
not depend on that header, and calls the syscall directly to avoid a newer
glibc wrapper dependency. The next
[run at `60da4c0`](https://github.com/ryanmsartor/Thumbulator/actions/runs/51959671787/job/160649843473)
showed that the ARMHF sysroot also omits `SYS_memfd_create`. The worker now
falls back to the ARM EABI or arm64 syscall number when headers do not provide
it. The source archive still needs a successful workflow run, and the
resulting ARM worker dependencies need inspection. This remains an incomplete
release license audit, not legal advice.

The optional native compatibility test uses the local, user-supplied
`1nvader/1nvader.py` from TinyCircuits-Thumby-Games (tested at commit
`5e1c52ff246d55da4c63d656c778447bbe7ba2f8`); it runs the initialization
prefix without copying the game into this repository. Check the game's terms
before redistribution. An optional file-backed sprite test similarly reads the
local `Coinflip/coin.bin` asset without copying it into this repository.
The optional 1nvader gameplay test also reads the Code Editor's
`CoreThumbyFiles/lib/font5x7.bin`; see the provenance investigation below
before redistributing it.
The optional Magic8Ball test reads local `Magic8Ball/Magic8Ball.py` from the
same games checkout without redistributing it.
The optional TinyCalc test similarly reads `TinyCalc/TinyCalc.py` and the Code
Editor's `font8x8.bin` locally; that font asset's separate terms also remain to
be established before redistribution.
The optional Fifteen test reads `Fifteen/Fifteen.py` locally without
redistribution; its individual licensing terms should be verified before reuse.
An exploratory run used local `Langton/Langton.py` from the same games checkout
without redistributing it.
The firmware trace's title-screen fingerprint was checked against the first 24
rows of `TinyBlocks/TinyBlocks.py` in that local checkout. The game and bitmap
are not copied into this repository; verify its terms before redistribution.
The Tetracheilostoma video playback check used the local
[BadApple directory](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/BadApple)
from the same checkout. The worker staged the game and media temporarily.
The buffer adapters are original implementations.

The Tetracheilostoma startup check used local
[XirbysDreamland](https://github.com/TinyCircuits/TinyCircuits-Thumby-Games/tree/5e1c52ff246d55da4c63d656c778447bbe7ba2f8/XirbysDreamland).
The brightness range follows [thumbyGraphics.py](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/5b3710cc100a5e9aefeb627bb5b4e166abebc879/CoreThumbyFiles/lib/thumbyGraphics.py#L104-L111).
Tetracheilostoma uses original code to scale the presented colors.

The optional firmware grayscale test reads local `Thumbdoku/Thumbdoku.py`
and its companion files from the same games checkout, without redistributing
them; verify their terms before reuse.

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

### Embedded fallback font

The libretro core embeds the X11 `misc-fixed` 5x7 font from the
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

Users can supply a 288-byte replacement as `font3x5.bin` in the frontend
system directory or `thumbulator/font3x5.bin` beneath it; absent either file,
the converted fallback is used. A present file of the wrong size is rejected,
matching the 5x7 font override behavior.

The `/lib/font8x8.bin` fallback pads the documented public-domain X11 5x7
glyphs by one blank column on the left and two on the right. It keeps the
original seven bitmap rows in the 8-row cell, with 96 glyphs including the
left arrow at slot 0x7f. This avoids redistributing the Code Editor's
`font8x8.bin`, whose font-specific terms remain unverified. Users can override
it with an exact 768-byte `font8x8.bin` in the frontend system directory or
`thumbulator/font8x8.bin` beneath it; absent an override, this padded fallback
is used, and a present file of another size is rejected.

### Hardware and format provenance

The [UF2 format specification](https://github.com/microsoft/uf2/blob/master/README.md)
describes the firmware image format. **License:** [MIT](https://github.com/microsoft/uf2/blob/master/LICENSE.txt);
the decoder is an original implementation, not copied from the reference.

Divider behavior and latency were checked against the Pico SDK's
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
headers from the Pico SDK revision pinned by MicroPython, including its
[Cortex-M0+ register definitions](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2040/hardware_regs/include/hardware/regs/m0plus.h). The clock
initialization sequence follows the SDK's
[clock implementation](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/hardware_clocks/clocks.c).
PLL initialization follows its [PLL implementation](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/hardware_pll/pll.c).
SPI initialization and FIFO usage were checked against its
[SPI implementation](https://github.com/raspberrypi/pico-sdk/blob/2062372d203b372849d573f252cf7c6dc2800c0a/src/rp2_common/hardware_spi/spi.c).
Timer alarm and interrupt behavior was also checked against the pinned
MIT-licensed [rp2040js timer](../deps/thumby-code-editor/rp2040js/src/peripherals/timer.ts).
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
MIT-licensed [rp2040js implementation](../deps/thumby-code-editor/rp2040js/src/rp2040.ts)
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
- The pinned Thumby API's [`thumbyHardware.py`](../deps/thumby-code-editor/CoreThumbyFiles/lib/thumbyHardware.py)
  identifies the six button GPIO pins and pull-ups; [`thumbyButton.py`](../deps/thumby-code-editor/CoreThumbyFiles/lib/thumbyButton.py)
  confirms their active-low behavior. The GPIO mapping is an original implementation.
- [SSD1306 controller datasheet](https://cdn-shop.adafruit.com/datasheets/SSD1306.pdf)
  documents display commands, graphics RAM addressing, segment remapping and COM offset/remapping
  (tables 10-1 and 10-2), used in the original controller and static panel
  mapping models; no implementation was copied. **License:** copyright 2008
  Solomon Systech Limited; no redistribution license was identified.
- [SSD1315 datasheet](https://github.com/janhavelka/SSD1315/blob/a3c32c2afab163018847fbd9cdd2f2d8248a9796/docs/SSD1315_datasheet.pdf),
  Appendix IV, documents the IREF selection command used in the optional
  experimental extension; no implementation was copied. **License:** Solomon
  Systech documentation; no redistribution license was identified. The fitted
  Thumby display controller has not been verified to be an SSD1315.
- [Thumby hardware design](https://github.com/TinyCircuits/ASM4008-TinyCircuits-Thumby)
  contains schematics and board revisions for wiring and components.
  The [current schematic](https://github.com/TinyCircuits/ASM4008-TinyCircuits-Thumby/blob/3e866e2bc1069ab494d4ac092ce753eb7e12ddcf/design_files/ASM4008.sch)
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
  source also inform the experimental mailbox and core-1 launch model; the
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
  The pinned Code Editor's [`bootrom.bin`](../deps/thumby-code-editor/bootrom.bin)
  maps its flash-program entry to `BKPT 27`, handled as a host flash copy by
  the bundled [`rp2040.ts`](../deps/thumby-code-editor/rp2040js/src/rp2040.ts).
  Thumbulator implements the same byte-replacement behavior in C; it is an
  editor-specific ROM hook, not an ordinary hardware flash program.

## Firmware, content, and compatibility

- [Thumby Code Editor](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor)
  contains an emulator, firmware images, and
  [Thumby API files](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/tree/master/CoreThumbyFiles/lib),
  including the modified SSD1306 display driver. The
  [`deps/thumby-code-editor`](../deps/thumby-code-editor) submodule includes
  the whole editor repository, not just its `CoreThumbyFiles/lib` API.
  The original board adapter follows the SPI pin assignments in
  [`thumbyHardware.py`](../deps/thumby-code-editor/CoreThumbyFiles/lib/thumbyHardware.py)
  and [`thumbyGraphics.py`](../deps/thumby-code-editor/CoreThumbyFiles/lib/thumbyGraphics.py);
  [`menu.py`](../deps/thumby-code-editor/CoreThumbyFiles/menu.py) defines the
  canonical boot-menu logo, Start text, bracket arrows and launch chevron used
  by the authentic firmware trace.
  the independent framebuffer also follows its pixel layout and fill/set/get
  and line, rectangle, bitmap-blit and one-page font rendering semantics. The independent line implementation uses
  bounded clipping while preserving the reference's rasterization; its test
  oracle adapts the GPL-3.0-or-later graphics routine by Mason Watmough, Jason
  Marcum, and Ben Rose.
  The firmware boot test reads the pinned `TClogo.bin`, `thumbyLogo.bin`, and
  `font5x7.bin` assets to verify startup and menu frames, and references
  `main.py` and `menu.py` for their placement; it does not copy these assets
  into Thumbulator. Their individual distribution terms still require
  verification.
  The native input adapter follows the public pressed-state API in
  [`thumbyButton.py`](../deps/thumby-code-editor/CoreThumbyFiles/lib/thumbyButton.py).
  The native tone callback follows the nonblocking `play` interface in
  [`thumbyAudio.py`](../deps/thumby-code-editor/CoreThumbyFiles/lib/thumbyAudio.py).
  **License:** repository [GPL-3.0 license file](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/master/LICENSE);
  some API files specify GPL-3.0-or-later, while the bundled
  [rp2040js](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/master/rp2040js/LICENSE)
  is MIT. Check each file, firmware image, and asset separately before reuse.
- [TinyCircuits' MicroPython fork](https://github.com/TinyCircuits/micropython)
  provides the targeted runtime and is included as the
  [`deps/micropython`](../deps/micropython) submodule. Its pinned revision
  `04d97bf4e61a9cb288d8337d3305067b7b668556` is on the `thumby-1.19.1`
  branch. The Code Editor's `ThumbyFirmware.uf2` contains the build string
  `MicroPython v1.18-624-gef54c1377 on 2025-03-07`, which refers to an older
  short revision; it does not establish that the pinned source exactly matches
  that firmware build. The firmware and source revisions remain distinct records;
  configuration, local changes, toolchain, and dependencies still need
  verification. Its
  [upstream MicroPython project](https://github.com/micropython/micropython)
  is also a useful reference. The optional native development build uses the
  fork's [`ports/unix`](../deps/micropython/ports/unix) directly; it does not
  copy its implementation into project source files. The native runtime also
  references the fork's [embedding example](../deps/micropython/examples/embedding/README.md)
  and Unix port initialization. The execution poll uses MicroPython's
  [`MICROPY_VM_HOOK_LOOP`](../deps/micropython/py/mpconfig.h) extension point.
  Native execution, Viper pointer semantics, and inline assembly are not
  supplied by the host runtime.
  The Tetracheilostoma runtime's [`machine_compat.c`](../src/tetracheilostoma/runtime/machine_compat.c)
  provides original host-side `Pin` and inert `SPI` compatibility classes;
  they do not access RP2040 hardware or copy a peripheral implementation.
  The isolated checkpoint experiment adapts the yield-state handling in
  [`py/vm.c`](../deps/micropython/py/vm.c); its
  [probe header](../tests/tetracheilostoma/checkpoint_vm/usermods/probe/probe.h) retains the
  upstream copyright and MIT notice. It is not part of the production runtime.
  The native variant also enables the fork's existing optional
  [`random` helpers](../deps/micropython/extmod/modurandom.c); no random
  implementation is copied. The fork's
  [`framebuf` module](../deps/micropython/extmod/modframebuf.c) was evaluated
  but is disabled because it does not validate backing buffer sizes.
  **License:** primarily [MIT](../deps/micropython/LICENSE), with listed
  exceptions and third-party components under other terms.
- [Thumby grayscale library](https://github.com/Timendus/thumby-grayscale)
  is a compatibility reference, not included. Tetracheilostoma preloads an
  original [`grayscale_compat.c`](../src/tetracheilostoma/runtime/grayscale_compat.c)
  adapter that maps the standard two-plane drawing API to its 2bpp framebuffer;
  no library implementation is copied. This adapter skips RP2040 timing and
  thread behavior. The library's
  [`thumbyGrayscale.py`](https://github.com/Timendus/thumby-grayscale/blob/main/lib/thumbyGrayscale.py)
  uses a second-core thread, timed display updates, and contrast modulation to
  produce four shades on the monochrome OLED. Running it through hardware
  emulation will require multicore execution and appropriate display and timing
  behavior; a native compatibility approach remains to be determined. The
  library also uses out-of-specification short multiplex settings when parking
  the display row counter; the experimental profile approximates an offscreen
  parked display as black but does not model its scan timing. Other short
  multiplex mappings remain unsupported. The library pads queued commands
  with `0x3e`; the experimental profile treats that undocumented byte as a
  no-op in horizontal addressing mode. No code was copied. The
  library requires MicroPython 1.19.1 or later. Its README cautions that the
  flickering effect may be unsuitable for people with epilepsy.
  **License:** the library file states GPL-3.0-or-later; the repository
  includes the [GPL-3.0 license text](https://github.com/Timendus/thumby-grayscale/blob/main/LICENSE).
  Check other files and assets separately before distribution.
- [littlefs](https://github.com/littlefs-project/littlefs) documents and
  implements a flash filesystem relevant to MicroPython images. The firmware
  core links the pinned fork's `lib/littlefs/lfs2.c` and `lfs2_util.c`; its
  storage layout and mount parameters follow the pinned RP2040 port and VFS.
  This supports the pinned image, not arbitrary firmware filesystems.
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
  provide potential compatibility examples. **License:** no repository-wide
  license was found; games and assets may have different rights holders and
  terms. Check each game and obtain permission where needed before reuse or
  distribution.

The libretro header is vendored and the TinyCircuits MicroPython fork and
Code Editor are Git submodules. Initialize them with `git submodule update
--init`; additional nested dependencies may be needed for a particular build.
These sources do not grant permission to redistribute their contents beyond
their applicable licenses.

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
- The native build embeds GPL-3.0-or-later Thumby API code and a test adapts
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
