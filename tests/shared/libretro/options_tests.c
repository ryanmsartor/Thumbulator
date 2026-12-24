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
    CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_TERMINAL, 255) == 0x0080ff80);
    for (intensity = 0; intensity < 256; ++intensity) {
        uint32_t green = (intensity * 128u + 127u) / 255u;
        CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_DEFAULT, intensity) ==
              intensity * UINT32_C(0x00010101));
        CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_LIGHT, intensity) ==
              (255u - intensity) * UINT32_C(0x00010101));
        CHECK(thumbulator_libretro_palette_shade(THUMBULATOR_PALETTE_TERMINAL, intensity) ==
              ((green << 16) | (intensity << 8) | green));
    }
    return 0;
}
