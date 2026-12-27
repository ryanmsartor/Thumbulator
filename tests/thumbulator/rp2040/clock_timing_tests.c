// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "machine.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static int test_alarm_deadline(thumby_machine *machine)
{
    rp2040 *chip = &machine->chip;
    size_t size = thumby_machine_save_size(machine);
    void *state = malloc(size);
    CHECK(state != NULL);
    CHECK(rp2040_write32(chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_TIMER) == RP2040_OK);
    /* Rewriting the counter changes the order of the armed alarms. */
    CHECK(rp2040_write32(chip, RP2040_TIMER_BASE + 0x10, 10) == RP2040_OK);
    CHECK(rp2040_write32(chip, RP2040_TIMER_BASE + 0x14, 20) == RP2040_OK);
    CHECK(rp2040_write32(chip, RP2040_TIMER_BASE + 4, 15) == RP2040_OK);
    CHECK(rp2040_write32(chip, RP2040_TIMER_BASE, 0) == RP2040_OK);
    CHECK(thumby_machine_save(machine, state, size) == THUMBY_MACHINE_OK);
    CHECK(rp2040_write32(chip, RP2040_TIMER_BASE + 0x20, 3) == RP2040_OK);
    CHECK(thumby_machine_load(machine, state, size) == THUMBY_MACHINE_OK);
    free(state);
    CHECK(rp2040_advance_time(chip, 5) == RP2040_OK);
    CHECK(chip->peripherals.timer_armed == 1);
    CHECK(rp2040_advance_time(chip, UINT64_C(0x100000000)) == RP2040_OK);
    CHECK(chip->peripherals.timer_armed == 0);
    return 0;
}

int main(void)
{
    uint8_t rom[RP2040_BOOTROM_SIZE] = { 0 };
    static uint8_t flash[RP2040_FLASH_SIZE] = { 0 };
    static thumby_machine machine;
    const thumby_machine_timing timing = { 1, 1, 1 };

    rom[0] = 0;
    rom[1] = 0;
    rom[2] = 0;
    rom[3] = 0x20;
    rom[4] = 1;
    rom[5] = 1;
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_set_flash_writable(&machine.chip, flash, sizeof(flash)) == RP2040_OK);
    CHECK(rp2040_clock_cycles_per_step(&machine.chip, RP2040_CLOCK_SYS) == 0);
    CHECK(thumby_machine_advance(&machine, &timing) == THUMBY_MACHINE_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x30, 2) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x3c, 1) == RP2040_OK);
    CHECK(rp2040_clock_cycles_per_step(&machine.chip, RP2040_CLOCK_SYS) == 1);
    CHECK(thumby_machine_advance(&machine, &timing) == THUMBY_MACHINE_OK);
    CHECK(machine.clock_cache_valid && machine.clock_cache_revision ==
          machine.chip.clock_revision &&
          machine.clock_cycles_per_step == 1);
    return test_alarm_deadline(&machine);
}
