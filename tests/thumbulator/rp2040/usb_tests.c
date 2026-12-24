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

    rom[0] = 0;
    rom[1] = 0;
    rom[2] = 0;
    rom[3] = 0x20;
    rom[4] = 1;
    rom[5] = 1;
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(chip.usb_disconnected);
    CHECK(rp2040_set_usb_disconnected(&chip, false) == RP2040_OK);
    CHECK(!chip.usb_disconnected);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(chip.usb_disconnected);
    return 0;
}
