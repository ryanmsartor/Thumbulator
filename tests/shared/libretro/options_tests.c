// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "options.h"
#include <stdio.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(void)
{
    unsigned intensity;
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_DEFAULT, 0) == 0);
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_DEFAULT, 255) == 0x00ffffff);
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_LIGHT, 0) == 0x00ffffff);
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_LIGHT, 255) == 0);
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_TERMINAL, 0) == 0);
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_TERMINAL, 255) == 0x0000ff00);
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_VIRTUAL, 255) == 0x00ff0000);
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_BLUE_RASPBERRY, 255) == 0x000000ff);
    for (intensity = 0; intensity < 256; ++intensity) {
        CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_DEFAULT, intensity) ==
              intensity * UINT32_C(0x00010101));
        CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_LIGHT, intensity) ==
              (255u - intensity) * UINT32_C(0x00010101));
        CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_TERMINAL, intensity) ==
              (intensity << 8));
        CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_VIRTUAL, intensity) ==
              (intensity << 16));
        CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_BLUE_RASPBERRY, intensity) ==
              intensity);
        CHECK(thumbulator_libretro_palette_lut(THUMBULATOR_PALETTE_DEFAULT, intensity) ==
              thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_DEFAULT, intensity));
        CHECK(thumbulator_libretro_palette_lut(THUMBULATOR_PALETTE_LIGHT, intensity) ==
              thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_LIGHT, intensity));
        CHECK(thumbulator_libretro_palette_lut(THUMBULATOR_PALETTE_TERMINAL, intensity) ==
              thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_TERMINAL, intensity));
        CHECK(thumbulator_libretro_palette_lut(THUMBULATOR_PALETTE_VIRTUAL, intensity) ==
              thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_VIRTUAL, intensity));
        CHECK(thumbulator_libretro_palette_lut(THUMBULATOR_PALETTE_BLUE_RASPBERRY, intensity) ==
              thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_BLUE_RASPBERRY, intensity));
    }
    return 0;
}
