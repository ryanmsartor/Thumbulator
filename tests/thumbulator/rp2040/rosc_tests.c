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
    {
        unsigned i;
        bool saw_zero = false, saw_one = false;
        for (i = 0; i < 64; ++i) {
            CHECK(rp2040_read32(&chip, RP2040_ROSC_BASE + 0x1c, &value) == RP2040_OK);
            saw_zero |= value == 0;
            saw_one |= value == 1;
        }
        CHECK(saw_zero && saw_one);
    }
    CHECK(rp2040_set_rosc_random_bit(&chip, true) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_ROSC_BASE + 0x1c, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_ROSC_BASE + 0x1c, &value) == RP2040_OK);
    return 0;
}
