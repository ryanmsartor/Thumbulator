// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "machine.h"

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
    uint8_t flash[RP2040_FLASH_SIZE] = { 0 };
    thumby_machine machine;
    const thumby_machine_timing timing = { 1, 1, 1 };

    rom[0] = 0;
    rom[1] = 0;
    rom[2] = 0;
    rom[3] = 0x20;
    rom[4] = 1;
    rom[5] = 1;
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_clock_cycles_per_step(&machine.chip, RP2040_CLOCK_SYS) == 0);
    CHECK(thumby_machine_advance(&machine, &timing) == THUMBY_MACHINE_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x30, 2) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x3c, 1) == RP2040_OK);
    CHECK(rp2040_clock_cycles_per_step(&machine.chip, RP2040_CLOCK_SYS) == 1);
    CHECK(thumby_machine_advance(&machine, &timing) == THUMBY_MACHINE_OK);
    CHECK(machine.clock_cache_valid && machine.clock_cache_revision ==
          machine.chip.clock_revision &&
          machine.clock_cycles_per_step == 1);
    return 0;
}
