# Thumbulator and Tetracheilostoma

Thumbulator is a Thumby hardware emulator. Tetracheilostoma is an experimental
native MicroPython compatibility core.

## Dependencies

Initialize the required submodules after cloning:

```sh
git submodule update --init
```

These are the TinyCircuits MicroPython fork and the Thumby Code Editor
repository containing the Thumby MicroPython library. See
[docs/SOURCES.md](docs/SOURCES.md) for version and licensing details.
The planned accuracy modes and current model limitations are described in
[docs/IMPLEMENTATION.md](docs/IMPLEMENTATION.md).

## Building and testing

```sh
cmake -S . -B build
cmake --build build
ctest --test-dir build --output-on-failure
```

The boot ROM test uses `deps/thumby-code-editor/bootrom.bin` and the complete
`deps/thumby-code-editor/ThumbyFirmware.uf2` image. Under experimental test
assumptions, the RP2040 model reaches the TinyBlocks title screen. Thumbulator
is not yet a playable libretro core. An experimental, strict libretro build is
available with `-DTHUMBULATOR_LIBRETRO_EXPERIMENTAL=ON`. It loads a complete
UF2 and requires a 16 KiB `bootrom.bin` in the frontend system directory; it stops
on unmodeled hardware inputs instead of automatically applying the test's
boot assumptions.

For the experimental Tetracheilostoma core on a Unix host, independently of
the hardware model:

```sh
cmake -S . -B build/native -DTHUMBULATOR_BUILD_HARDWARE=OFF \
  -DTHUMBULATOR_NATIVE_DEV=ON -DTHUMBULATOR_NATIVE_LIBRETRO_EXPERIMENTAL=ON
cmake --build build/native --target tetracheilostoma_libretro
```

This builds the pinned MicroPython fork's Unix port and an experimental core
and worker. Set `THUMBULATOR_NATIVE_LIBRETRO_EXPERIMENTAL=OFF` to build only
the native development runtime. See
[IMPLEMENTATION.md](docs/IMPLEMENTATION.md) for setup and limitations. Run only
trusted code: the runtime is not sandboxed. The build requires GNU Make and
Python 3; optional Unix-port dependencies are disabled.

## License

Thumbulator's original work is licensed under the GNU General Public License,
version 3 or (at your option) any later version (GPL-3.0-or-later). See
[LICENSE.md](LICENSE.md). Third-party components retain their own licenses.
