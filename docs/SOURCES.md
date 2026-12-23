# Implementation sources

These resources concern the original monochrome Thumby, not Thumby Color.
License descriptions below apply to the linked material, not automatically to
other files in the same project. Check individual notices and dependencies
before copying, adapting, or distributing code, firmware, or assets.

## Libretro

- [Canonical libretro.h](https://github.com/libretro/libretro-common/blob/0dba3604873f41c37cd166dfb700a335743cc343/include/libretro.h)
  defines the frontend/core API. The unmodified copy in
  [`deps/libretro.h`](../deps/libretro.h) is from libretro-common commit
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
- [rp2040js](https://github.com/wokwi/rp2040js) is an existing RP2040 emulator
  useful for understanding implementation approaches and testing.
  **License:** [MIT](https://github.com/wokwi/rp2040js/blob/main/LICENSE).

## Firmware, content, and compatibility

- [Thumby Code Editor](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor)
  contains an emulator, firmware images, and
  [Thumby API files](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/tree/master/CoreThumbyFiles/lib),
  including the modified SSD1306 display driver. These are useful references for
  peripheral behavior and compatibility.
  **License:** repository [GPL-3.0 license file](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/master/LICENSE);
  some API files specify GPL-3.0-or-later, while the bundled
  [rp2040js](https://github.com/TinyCircuits/TinyCircuits-Thumby-Code-Editor/blob/master/rp2040js/LICENSE)
  is MIT. Check each file, firmware image, and asset separately before reuse.
- [MicroPython](https://github.com/micropython/micropython), particularly its
  [RP2 port](https://github.com/micropython/micropython/tree/master/ports/rp2),
  is a reference for the runtime used by Thumby games.
  **License:** primarily [MIT](https://github.com/micropython/micropython/blob/master/LICENSE),
  with listed exceptions and third-party components under other terms.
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

Only the libretro header is imported here; the other links are references, not
bundled dependencies or permission to redistribute their contents.
