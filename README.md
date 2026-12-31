# Thumbulator and Tetracheilostoma

Thumbulator is a Thumby hardware emulator. Tetracheilostoma is a
native MicroPython compatibility core. Both target the same set of games,
through different execution environments.

## Dependencies

Initialize the required submodules after cloning:

```sh
git submodule update --init
```

These are the TinyCircuits MicroPython fork and the Thumby Code Editor,
which provides firmware, API references and test assets. See
[docs/SOURCES.md](docs/SOURCES.md) for versions and licensing details,
[docs/IMPLEMENTATION.md](docs/IMPLEMENTATION.md) for architecture and
limitations, and [docs/GAME_COMPATIBILITY.md](docs/GAME_COMPATIBILITY.md) for
game compatibility across both cores. See
[docs/PERFORMANCE.md](docs/PERFORMANCE.md) for the Thumbulator H700
performance results and optimization log.

Core versions come from `thumbulator_version.txt` and
`tetracheilostoma_version.txt`. CMake uses these values for project/libretro
metadata and generates the platform-specific `.info` files.

The `src/` and `tests/` trees each group shared code, Thumbulator and
Tetracheilostoma under corresponding `shared/`, `thumbulator/` and
`tetracheilostoma/` directories.

## Building and testing

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The default build includes the hardware model and its tests, but not either
libretro core. The boot test uses the Code Editor's boot ROM and firmware.
With explicit test assumptions, an in-process trace boots to the menu, starts
TinyBlocks through its `Start` action, reaches the game title and enters the
score HUD; this does not demonstrate full gameplay or broad compatibility.

### Thumbulator

```sh
cmake -S . -B build/firmware -DTHUMBULATOR_BUILD_LIBRETRO=ON
cmake --build build/firmware
ctest --test-dir build/firmware --output-on-failure
```

The Thumbulator core loads a complete UF2 flash image or a single `.py`
game and requires a 16 KiB `bootrom.bin` in `<system>/thumby/` (it checks the
system folder itself as a fallback). For `.py` content, also place the pinned
Code Editor's complete `ThumbyFirmware.uf2` in that directory. The core stages
the game into an in-memory copy of its flash and launches it through the
firmware. On Unix, supported game modules and assets are staged when the
selected game lives in a same-named
directory. The optional `Use Python content directory` setting supports
entrypoints with different names; see [implementation notes](docs/IMPLEMENTATION.md)
for formats and limitations.
Frontends can persist the pinned firmware's filesystem using libretro save
RAM for Python or pinned UF2 content. Other UF2 images do not expose save RAM.
No firmware or ROM fallback is embedded.

The core stops on unavailable hardware inputs unless the loaded ROM and firmware
match the pinned Code Editor images. That pinned-image profile supplies known
compatibility assumptions automatically. A synthetic Python game renders under
that profile; a local 1nvader test reaches its title and responds to the start
button, and Fifteen reaches its puzzle grid and moves a tile with sound. PWM
audio approximates the GP28 buzzer; timing and game compatibility remain
incomplete. The `Audio Model` option selects per-slice `LLE` sampling or a
64-sample-cached `HLE` renderer; switching it requires content reload.
The `CPU Backend` option defaults to `JIT`. The guest-time scheduler translates
eligible straight-line one-cycle instructions and interprets other instructions.
Both processors run automatically with approximate scheduling; multicore timing
and peripherals remain incomplete.

### Draft beta releases

The repository includes separate manual GitHub Actions workflows for Thumbulator
and Tetracheilostoma. Each builds ARM64 and ARMHF libretro cores and a
deterministic core-specific package:

```text
Actions -> Build Thumbulator draft release -> Run workflow
Actions -> Build Tetracheilostoma draft release -> Run workflow
```

Leave the release tag blank to use `thumbulator-v<version>` or
`tetracheilostoma-v<version>` from the corresponding version file. A custom tag
such as `thumbulator-v0.1.0-beta` or `tetracheilostoma-v0.1.0-beta` is also
accepted. Each workflow validates the tag against its core-specific version file,
allowing an optional prerelease suffix,
checks ARM/aarch64 architecture and glibc floors, and creates or replaces a
core-specific draft GitHub release.

Each release includes `<core_name>_libretro.zip`, which expands to:

- `cores/<core_name>_libretro.so` for ARMHF
- `cores64/<core_name>_libretro.so` for ARM64
- `info/<core_name>_libretro.info`
- `licenses/LICENSE.md`
- `licenses/SOURCES.md`
- `licenses/MICROPYTHON-MIT.txt`
- `licenses/RE1.5-BSD-3-Clause.txt`
- `licenses/THIRD_PARTY_NOTICES.txt`
- `licenses/TOMTHUMB-BSD-3-Clause.txt`
- `licenses/UZLIB-LICENSE.txt`

The Tetracheilostoma release also attaches
`tetracheilostoma_source.tar.gz`, containing the project source, the pinned
MicroPython source and the Code Editor sprite source used by that build. Its
manifest records the project and submodule revisions and notes the optional
MicroPython submodules omitted for disabled features. The Thumbulator
workflow does not currently attach a separate source archive.

Draft beta assets are not a cross-architecture save-state compatibility
contract. Release candidates should verify the pinned boot ROM, UF2 firmware,
game compatibility matrix and license notices before publication.

### Controls

Both cores expose Thumby's directional buttons and A/B to libretro frontends.
Use the frontend's control-remapping menu to change their bindings; by default
they correspond to the same libretro joypad buttons on port 1. Remap settings
are managed by the frontend. Hold R2 to fast-forward at the frontend's configured
speed; this requires frontend support for libretro fast-forward overrides and
fast-forward state queries. An already-active frontend fast-forward is left on.

### Tetracheilostoma

Build the Tetracheilostoma core on a Unix host, independently of the
hardware model:

```sh
cmake -S . -B build/native -DTHUMBULATOR_BUILD_HARDWARE=OFF \
  -DTETRACHEILOSTOMA_BUILD_RUNTIME=ON -DTETRACHEILOSTOMA_BUILD_LIBRETRO=ON
cmake --build build/native --target tetracheilostoma_libretro
```

To build and run the native test suite, including the worker resume checks:

```sh
cmake -S . -B build/native -DTHUMBULATOR_BUILD_HARDWARE=OFF \
  -DTETRACHEILOSTOMA_BUILD_RUNTIME=ON -DTETRACHEILOSTOMA_BUILD_LIBRETRO=ON \
  -DBUILD_TESTING=ON
cmake --build build/native
ctest --test-dir build/native --output-on-failure
```

This builds the pinned MicroPython fork's Unix port and its core and worker.
The `Mask Emulator Module` core option is enabled by default. Disable it to
expose the editor-emulator marker; changes take effect on reset or reload. The
marker's editor-specific breakpoint functions are not implemented.
`Empty Custom Font Fallback` is enabled by default. It substitutes a canonical
same-sized font when a custom font file is empty; disable it to preserve the
empty font. Changes take effect on reset or reload.
Put optional 5x7, 3x5 and 8x8 font overrides in `<system>/thumby/`;
the system folder itself is checked as a fallback. Non-Linux builds also need
the worker executable in `<system>/thumby/`, with the system folder checked
as a fallback. Set `TETRACHEILOSTOMA_BUILD_LIBRETRO=OFF` to build only
the native development runtime. See
[IMPLEMENTATION.md](docs/IMPLEMENTATION.md) for setup and limitations. Run only
trusted code: the runtime is not sandboxed. The build requires GNU Make and
Python 3; optional Unix-port dependencies are disabled.

## License

Original work in both cores is licensed under the GNU General Public License,
version 3 or (at your option) any later version (GPL-3.0-or-later). See
[LICENSE.md](LICENSE.md). Third-party components retain their own licenses.
