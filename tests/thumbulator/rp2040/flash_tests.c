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
    uint8_t flash[RP2040_FLASH_SIZE];
    rp2040 chip;

    rom[0] = 0;
    rom[1] = 0;
    rom[2] = 0;
    rom[3] = 0x20;
    rom[4] = 1;
    rom[5] = 1;
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_attach_flash(&chip, flash, sizeof(flash)) == RP2040_OK);
    CHECK(chip.flash.status1_configured && chip.flash.status1 == 0);
    CHECK(chip.flash.status2_configured && chip.flash.status2 == 2);
    CHECK(chip.flash.unique_id_configured);
    for (unsigned i = 0; i < sizeof(chip.flash.unique_id); ++i)
        CHECK(chip.flash.unique_id[i] == i);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(chip.flash.status1_configured && chip.flash.status1 == 0);
    CHECK(chip.flash.status2_configured && chip.flash.status2 == 2);
    return 0;
}
