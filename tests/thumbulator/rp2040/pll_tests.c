// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040.h"

#include <stdint.h>
#include <stdio.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(void)
{
    uint8_t rom[RP2040_BOOTROM_SIZE] = { 0 };
    rp2040 chip;
    uint32_t value;

    rom[0] = 0;
    rom[1] = 0;
    rom[2] = 0;
    rom[3] = 0x20;
    rom[4] = 1;
    rom[5] = 1;
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_PLL_SYS | RP2040_RESET_PLL_USB) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PLL_SYS_BASE + 8, 125) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PLL_SYS_BASE, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_write32(&chip, RP2040_PLL_SYS_BASE + 0x3004, 0x21) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PLL_SYS_BASE, &value) == RP2040_OK &&
          value == UINT32_C(0x80000001));
    CHECK(rp2040_write32(&chip, RP2040_PLL_SYS_BASE + 8, 15) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PLL_SYS_BASE, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_PLL_SYS) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PLL_SYS_BASE, &value) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_PLL_SYS) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PLL_SYS_BASE, &value) == RP2040_OK && value == 1);
    return 0;
}
