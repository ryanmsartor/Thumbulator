# Implementation sources

These resources concern the original monochrome Thumby, not Thumby Color.
License descriptions below apply to the linked material, not automatically to
other files in the same project. Check individual notices and dependencies
before copying, adapting, or distributing code, firmware, or assets.

## What is required?

The target is an accuracy-first libretro core for the original Thumby, using
the MicroPython runtime used by Thumby. The exact runtime version and build,
execution strategy, firmware distribution policy, and project license have not
been chosen yet. The categories below distinguish a required capability from
a required copy of someone else's code.

| Source | Status for this target | Reason |
| --- | --- | --- |
| Canonical libretro.h | **In use** | Libretro API/ABI compatibility is mandatory; this particular header is not the only possible way to implement it, but the project has already imported it. Retain its MIT notice when distributing it or substantial portions. |
| Developing libretro cores | Optional reference | Helpful for implementing the mandatory interface; no documentation code needs to be included. |
| Skeletor | Optional reference | An example, not a required core; copying requires resolving its license. |
| Thumby specifications and API documentation | Optional reference | Accurate device and game-visible behavior is required for compatibility, but this particular documentation is not a dependency. |
| Thumby hardware design | Optional reference | Useful to model wiring and hardware revisions; no design files need to be distributed. |
| RP2040 datasheet | Optional reference, subject to terms | Hardware-level emulation requires accurate CPU and peripheral behavior, not necessarily this particular document. Its stated use restriction requires review for emulator work. |
| Pico SDK | Optional reference | Useful for registers and test programs; neither the SDK nor its code is intrinsically required by the core. |
| rp2040js | Optional reference | An existing emulator, not a dependency; it could inform or supply code if its license is observed. |
| Thumby Code Editor and API | Conditional | Existing Thumby MicroPython games need equivalent runtime and Thumby API behavior. The original API/firmware is one route, not the only route; distributing or adapting it requires checking each component's terms. |
| MicroPython | **Required** | Use the MicroPython runtime used by Thumby for accuracy rather than substituting a different Python implementation. Identify and verify the appropriate Thumby firmware version, source revision, configuration, and dependencies before selecting a build or image. |
| littlefs | Conditional | Filesystem compatibility is needed if supporting images that use littlefs; linking this implementation is not mandatory. A game-level approach could use a different storage implementation. |
| Thumby C/C++ library | Optional reference | Helpful for native software compatibility; not needed in the core unless incorporated. |
| Thumby games | Optional test content | Representative programs are needed to verify compatibility, but no particular game or repository is mandatory. Do not redistribute games without the applicable permission. |

For example, a hardware-emulation route may run user-supplied firmware and
filesystem images; a higher-level route may implement game-facing APIs using
MicroPython on the host. Both need compatible behavior, but they have different
dependencies, fidelity, and licensing implications. A user-supplied image
does not itself establish that its contents may be redistributed.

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
  provides the required runtime used by Thumby games. The precise upstream
  revision, Thumby-specific modifications, build configuration, and firmware
  image still need to be identified and verified.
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

Only the libretro header is imported here; MicroPython is a planned dependency
but is not yet bundled. The links do not grant permission to redistribute
their contents beyond their applicable licenses.

## Candidate licenses for Thumbulator

The project [license file](../LICENSE.md) is currently empty: no license for
Thumbulator's original code has been selected. The following are candidates,
not a legal opinion or a determination that every future dependency is
compatible. They all permit distribution alongside the existing MIT-licensed
header when its notice is preserved.

| License for original code | Tradeoff |
| --- | --- |
| [MIT](https://opensource.org/license/mit) | Permissive and simple; downstream users may distribute proprietary modifications. Preserve copyright and permission notices. |
| [BSD-3-Clause](https://opensource.org/license/bsd-3-clause) | Permissive, with notice requirements and a no-endorsement clause; proprietary modifications are permitted. |
| [Apache-2.0](https://www.apache.org/licenses/LICENSE-2.0) | Permissive, with an explicit contributor patent license and additional notice and change-marking requirements. |
| [GPL-3.0-only or GPL-3.0-or-later](https://spdx.org/licenses/GPL-3.0-or-later.html) | Strong copyleft for covered distributed works, including corresponding-source obligations. The “or later” option also permits use under later GPL versions. |

How a candidate works with third-party material depends on what is actually
copied, linked, modified, or distributed:

- The imported MIT header, primarily MIT-licensed MicroPython, MIT-licensed
  rp2040js code, and BSD-3-Clause SDK or littlefs code can generally be
  incorporated into an MIT-, BSD-3-Clause-, Apache-2.0-, or GPL-3.0-licensed
  project, preserving the applicable notices and other conditions. Verify the
  exact MicroPython build and its non-MIT components separately. A project's
  own license does not erase the licenses on those files.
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

Before selecting a license, identify the required MicroPython build and its
dependencies, decide whether to reuse or distribute the original Thumby
API/firmware, and assess the exact files and their licenses. Seek qualified
legal advice where needed, especially for combined works or the datasheet's
stated restrictions.
