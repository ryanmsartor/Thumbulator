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
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_RTC) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RTC_BASE + 4, 0x00202401) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RTC_BASE + 8, 0x01020304) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RTC_BASE + 0x0c, UINT32_C(0x11)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x0c, &value) == RP2040_OK &&
          value == UINT32_C(0x3));
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x18, &value) == RP2040_OK &&
          value == UINT32_C(0x00202401));
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x1c, &value) == RP2040_OK &&
          value == UINT32_C(0x01020304));
    /* Fractional source ticks must accumulate identically across batching. */
    {
        static rp2040 batched;
        batched = chip;
        for (unsigned i = 0; i < 1000; ++i)
            CHECK(rp2040_advance_time(&chip, 17) == RP2040_OK);
        CHECK(rp2040_advance_time(&batched, 17000) == RP2040_OK);
        CHECK(chip.peripherals.rtc_source_ticks == batched.peripherals.rtc_source_ticks);
        CHECK(chip.peripherals.rtc_source_remainder == batched.peripherals.rtc_source_remainder);
        CHECK(chip.peripherals.rtc_calendar[0] == batched.peripherals.rtc_calendar[0]);
        CHECK(chip.peripherals.rtc_calendar[1] == batched.peripherals.rtc_calendar[1]);
    }
    {
        const uint64_t elapsed[] = { 1, 17, 999999, 1000000, 1000001 };
        static rp2040 initial;
        initial = chip;
        initial.peripherals.rtc_clkdiv_m1 = 65535;
        for (unsigned i = 0; i < sizeof(elapsed) / sizeof(elapsed[0]); ++i) {
            chip = initial;
            chip.peripherals.rtc_source_ticks = 0;
            chip.peripherals.rtc_source_remainder = 123456;
            uint64_t scaled = elapsed[i] * UINT64_C(46875) + 123456;
            CHECK(rp2040_advance_time(&chip, elapsed[i]) == RP2040_OK);
            CHECK(chip.peripherals.rtc_source_ticks == scaled / 1000000);
            CHECK(chip.peripherals.rtc_source_remainder == scaled % 1000000);
        }
    }
    CHECK(rp2040_write32(&chip, RP2040_RTC_BASE + 0x0c, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x0c, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x0c, &value) == RP2040_PERIPHERAL_IN_RESET);
    return 0;
}
