// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040.h"
#include "machine.h"

#include <stdint.h>
#include <stdio.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static rp2040_status unused_read(void *context, uint32_t address, uint32_t *value)
{
    (void)context; (void)address; (void)value;
    return RP2040_UNMAPPED_READ;
}

static int board_run_test(bool jit)
{
    static thumby_machine immediate, deferred;
    static uint8_t rom[RP2040_BOOTROM_SIZE], flash[RP2040_FLASH_SIZE];
    thumby_machine_timing timing = { 0, 0, 300000 };
    size_t count_a, count_b;
    rom[3] = 0x20; rom[4] = 1; rom[5] = 1;
    /* NOP x4; LDR r2, [r0]; STR r1, [r3]; undefined. */
    for (unsigned i = 0; i < 4; ++i) { rom[0x100 + 2 * i] = 0; rom[0x101 + 2 * i] = 0xbf; }
    rom[0x108] = 0x02; rom[0x109] = 0x68;
    rom[0x10a] = 0x19; rom[0x10b] = 0x60;
    rom[0x10c] = 0x00; rom[0x10d] = 0xde;
    for (unsigned i = 0; i < 4; ++i) { rom[0x110 + 2 * i] = 0; rom[0x111 + 2 * i] = 0xbf; }
    rom[0x118] = 0; rom[0x119] = 0xde;
    CHECK(thumby_machine_init(&immediate, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_init(&deferred, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    thumby_machine *machines[] = { &immediate, &deferred };
    for (unsigned i = 0; i < 2; ++i) {
        rp2040 *chip = &machines[i]->chip;
        CHECK(rp2040_write32(chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_RTC) == RP2040_OK);
        CHECK(rp2040_write32(chip, RP2040_RTC_BASE, 46874) == RP2040_OK);
        CHECK(rp2040_set_rtc_calendar(chip, 0x00202401, 0x01020304) == RP2040_OK);
        CHECK(rp2040_set_rtc_active(chip, true) == RP2040_OK);
        rp2040_status jit_status = rp2040_set_jit_enabled(chip, jit);
        if (jit && jit_status == RP2040_UNSUPPORTED_BACKEND) return 0;
        CHECK(jit_status == RP2040_OK);
        chip->cpu.registers[0] = RP2040_RTC_BASE + 0x1c;
        chip->cpu.registers[1] = 0;
        chip->cpu.registers[3] = RP2040_RTC_BASE + 0x0c;
    }
    CHECK(rp2040_set_reserved_handlers(&immediate.chip, unused_read, NULL, NULL) == RP2040_OK);
    CHECK(thumby_machine_run(&immediate, 6, 0, &timing, &count_a) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_run(&deferred, 6, 0, &timing, &count_b) == THUMBY_MACHINE_OK);
    CHECK(count_a == count_b && count_a == 6);
    CHECK(immediate.chip.cpu.registers[2] == deferred.chip.cpu.registers[2]);
    CHECK(immediate.chip.peripherals.rtc_calendar[1] == deferred.chip.peripherals.rtc_calendar[1]);
    CHECK(immediate.chip.peripherals.rtc_source_ticks == deferred.chip.peripherals.rtc_source_ticks);
    CHECK(immediate.chip.peripherals.rtc_source_remainder == deferred.chip.peripherals.rtc_source_remainder);
    CHECK(!deferred.chip.rtc_defer && deferred.chip.rtc_deferred_microseconds == 0);
    /* An error after successful steps must flush their pending RTC time. */
    for (unsigned i = 0; i < 2; ++i) {
        rp2040 *chip = &machines[i]->chip;
        CHECK(rp2040_set_rtc_active(chip, true) == RP2040_OK);
        chip->cpu.registers[15] = 0x110;
    }
    CHECK(thumby_machine_run(&immediate, 10, 0, &timing, &count_a) == THUMBY_MACHINE_CPU_ERROR);
    CHECK(thumby_machine_run(&deferred, 10, 0, &timing, &count_b) == THUMBY_MACHINE_CPU_ERROR);
    CHECK(count_a == count_b && count_a == 4);
    CHECK(immediate.chip.peripherals.rtc_calendar[1] == deferred.chip.peripherals.rtc_calendar[1]);
    CHECK(immediate.chip.peripherals.rtc_source_ticks == deferred.chip.peripherals.rtc_source_ticks);
    CHECK(immediate.chip.peripherals.rtc_source_remainder == deferred.chip.peripherals.rtc_source_remainder);
    CHECK(!deferred.chip.rtc_defer && deferred.chip.rtc_deferred_microseconds == 0);
    rp2040_jit_destroy(&immediate.chip);
    rp2040_jit_destroy(&deferred.chip);
    return 0;
}

int main(void)
{
    uint8_t rom[RP2040_BOOTROM_SIZE] = { 0 };
    rp2040 chip;
    uint32_t value;

    CHECK(board_run_test(false) == 0);
    CHECK(board_run_test(true) == 0);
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
    /* Deferred time must be visible at reads and before configuration changes. */
    {
        static rp2040 immediate, deferred;
        immediate = chip;
        deferred = chip;
        deferred.rtc_defer = true;
        for (unsigned i = 0; i < 1000; ++i) {
            CHECK(rp2040_advance_time(&immediate, 17) == RP2040_OK);
            CHECK(rp2040_advance_time(&deferred, 17) == RP2040_OK);
        }
        CHECK(deferred.rtc_deferred_microseconds == 17000);
        CHECK(rp2040_read32(&deferred, RP2040_RTC_BASE + 0x1c, &value) == RP2040_OK);
        CHECK(deferred.rtc_deferred_microseconds == 0);
        CHECK(deferred.peripherals.rtc_source_ticks == immediate.peripherals.rtc_source_ticks);
        CHECK(deferred.peripherals.rtc_source_remainder == immediate.peripherals.rtc_source_remainder);
        CHECK(deferred.peripherals.rtc_calendar[1] == immediate.peripherals.rtc_calendar[1]);
        CHECK(rp2040_advance_time(&immediate, 999999) == RP2040_OK);
        CHECK(rp2040_advance_time(&deferred, 999999) == RP2040_OK);
        CHECK(rp2040_set_rtc_active(&immediate, false) == RP2040_OK);
        CHECK(rp2040_set_rtc_active(&deferred, false) == RP2040_OK);
        CHECK(deferred.peripherals.rtc_source_ticks == immediate.peripherals.rtc_source_ticks);
        CHECK(deferred.peripherals.rtc_source_remainder == immediate.peripherals.rtc_source_remainder);
        CHECK(deferred.peripherals.rtc_calendar[1] == immediate.peripherals.rtc_calendar[1]);
        CHECK(rp2040_set_rtc_active(&immediate, true) == RP2040_OK);
        CHECK(rp2040_set_rtc_active(&deferred, true) == RP2040_OK);
        CHECK(rp2040_advance_time(&immediate, 12345) == RP2040_OK);
        CHECK(rp2040_advance_time(&deferred, 12345) == RP2040_OK);
        CHECK(rp2040_write32(&immediate, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_RTC) == RP2040_OK);
        CHECK(rp2040_write32(&deferred, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_RTC) == RP2040_OK);
        CHECK(deferred.rtc_deferred_microseconds == 0);
        CHECK(deferred.peripherals.rtc_source_ticks == immediate.peripherals.rtc_source_ticks);
        CHECK(deferred.peripherals.rtc_source_remainder == immediate.peripherals.rtc_source_remainder);
    }
    CHECK(rp2040_write32(&chip, RP2040_RTC_BASE + 0x0c, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x0c, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_RTC_BASE + 0x0c, &value) == RP2040_PERIPHERAL_IN_RESET);
    return 0;
}
