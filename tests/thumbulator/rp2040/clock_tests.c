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
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x38, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x44, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_clock_frequency_hz(&chip, RP2040_CLOCK_REF) == UINT64_C(6500000));
    CHECK(rp2040_clock_frequency_hz(&chip, RP2040_CLOCK_SYS) == UINT64_C(6500000));
    CHECK(rp2040_clock_cycles_per_step(&chip, RP2040_CLOCK_SYS) == 0);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x30, 2) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x38, &value) == RP2040_OK && value == 4);
    CHECK(rp2040_clock_frequency_hz(&chip, RP2040_CLOCK_REF) == UINT64_C(12000000));
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x3c, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x44, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_clock_frequency_hz(&chip, RP2040_CLOCK_SYS) == UINT64_C(125000000));
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x3c, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x44, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x38, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x44, &value) == RP2040_OK && value == 1);
    return 0;
}
