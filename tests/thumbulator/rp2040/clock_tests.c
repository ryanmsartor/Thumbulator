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
    CHECK(rp2040_clock_frequency_hz(&chip, RP2040_CLOCK_SYS) == 0);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_PLL_SYS | RP2040_RESET_PLL_USB) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PLL_SYS_BASE + 8, 125) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PLL_SYS_BASE + 12, 0x62000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PLL_SYS_BASE + 4, 0) == RP2040_OK);
    CHECK(rp2040_clock_frequency_hz(&chip, RP2040_CLOCK_SYS) == UINT64_C(125000000));
    {
        uint64_t revision = chip.clock_revision;
        CHECK(rp2040_write32(&chip, RP2040_PLL_SYS_BASE + 8, 120) == RP2040_OK);
        CHECK(rp2040_write32(&chip, RP2040_PLL_SYS_BASE + 12, 0x65000) == RP2040_OK);
        CHECK(chip.clock_revision != revision);
        CHECK(rp2040_clock_frequency_hz(&chip, RP2040_CLOCK_SYS) == UINT64_C(48000000));
        CHECK(rp2040_write32(&chip, RP2040_PLL_SYS_BASE + 8, 140) == RP2040_OK);
        CHECK(rp2040_write32(&chip, RP2040_PLL_SYS_BASE + 12, 0x61000) == RP2040_OK);
        CHECK(rp2040_clock_frequency_hz(&chip, RP2040_CLOCK_SYS) == UINT64_C(280000000));
        CHECK(rp2040_write32(&chip, RP2040_PLL_SYS_BASE + 4, 0x08) == RP2040_OK);
        CHECK(rp2040_clock_frequency_hz(&chip, RP2040_CLOCK_SYS) == 0);
    }
    CHECK(rp2040_write32(&chip, RP2040_PLL_USB_BASE + 8, 40) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PLL_USB_BASE + 12, 0x52000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PLL_USB_BASE + 4, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x3c, 0x21) == RP2040_OK);
    CHECK(rp2040_clock_frequency_hz(&chip, RP2040_CLOCK_SYS) == UINT64_C(48000000));
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x40, 0x200) == RP2040_OK);
    CHECK(rp2040_clock_frequency_hz(&chip, RP2040_CLOCK_SYS) == UINT64_C(24000000));
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x40, 0x100) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x30, 1) == RP2040_OK);
    CHECK(rp2040_clock_frequency_hz(&chip, RP2040_CLOCK_REF) == UINT64_C(48000000));
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_PLL_USB) == RP2040_OK);
    CHECK(rp2040_clock_frequency_hz(&chip, RP2040_CLOCK_SYS) == 0);
    CHECK(rp2040_write32(&chip, RP2040_CLOCKS_BASE + 0x3c, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x44, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x38, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_read32(&chip, RP2040_CLOCKS_BASE + 0x44, &value) == RP2040_OK && value == 1);
    return 0;
}
