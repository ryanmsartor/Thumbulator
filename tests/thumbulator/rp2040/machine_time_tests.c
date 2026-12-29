// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "machine.h"

#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition) do { \
    if (!(condition)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } \
} while (0)

static uint8_t rom[RP2040_BOOTROM_SIZE];
static uint8_t flash[RP2040_FLASH_SIZE];
static thumby_machine machine;

static int run_case(bool multicore, uint64_t *cycles_out, uint32_t *increments)
{
    thumby_machine_time time = {0};
    uint64_t cycles;
    rom[3] = 0x20;
    rom[4] = 1;
    rom[5] = 1;
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_set_flash_writable(&machine.chip, flash, sizeof(flash)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_TIMER) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0xe7fd3001)) == RP2040_OK);
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
    if (multicore) {
        CHECK(rp2040_write32(&machine.chip, RP2040_PSM_BASE + 0x3004, 0x10000) == RP2040_OK);
        machine.chip.core1.registers[15] = RP2040_SRAM_BASE;
    }
    CHECK(thumby_machine_run_for_us(&machine, &time, 100, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(cycles >= 650 && cycles <= 651);
    CHECK(machine.chip.peripherals.timer_time == 100);
    if (multicore) CHECK(machine.chip.core1.registers[0] == machine.chip.cpu.registers[0]);
    *cycles_out = cycles;
    *increments = machine.chip.cpu.registers[0];
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_PLL_SYS) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 8, 120) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 12, 0x65000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 4, 0) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x3c, 1) == RP2040_OK);
    size_t saved_size = thumby_machine_save_size(&machine);
    uint8_t *saved = malloc(saved_size);
    thumby_machine_time saved_time = time;
    CHECK(saved != NULL && thumby_machine_save(&machine, saved, saved_size) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_run_for_us(&machine, &time, 10, 0, &cycles) == THUMBY_MACHINE_OK);
    /* The first interval can leave up to one 6.5 MHz cycle in the fraction. */
    CHECK(cycles >= 472 && cycles <= 481);
    CHECK(machine.chip.peripherals.timer_time == 110);
    uint64_t whole_cycles = cycles, split_cycles;
    uint32_t whole_r0 = machine.chip.cpu.registers[0];
    uint32_t whole_pc = machine.chip.cpu.registers[15];
    thumby_machine_time whole_time = time;
    CHECK(thumby_machine_load(&machine, saved, saved_size) == THUMBY_MACHINE_OK);
    free(saved);
    time = saved_time;
    CHECK(thumby_machine_run_for_us(&machine, &time, 3, 0, &cycles) == THUMBY_MACHINE_OK);
    split_cycles = cycles;
    CHECK(thumby_machine_run_for_us(&machine, &time, 7, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(split_cycles + cycles == whole_cycles && machine.chip.cpu.registers[0] == whole_r0 &&
          machine.chip.cpu.registers[15] == whole_pc && machine.chip.peripherals.timer_time == 110 &&
          time.fractional.fraction == whole_time.fractional.fraction &&
          time.ahead_microseconds == whole_time.ahead_microseconds);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x20, UINT32_C(0xbf30bf30)) == RP2040_OK);
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE + 0x20;
    if (multicore) machine.chip.core1.registers[15] = RP2040_SRAM_BASE + 0x20;
    CHECK(thumby_machine_run_for_us(&machine, &time, 10, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.cpu.waiting_for_interrupt && machine.chip.peripherals.timer_time == 120);
    if (multicore) CHECK(machine.chip.core1.waiting_for_interrupt);
    return 0;
}

static int test_guest_clock_change(void)
{
    thumby_machine_time time = {0};
    uint64_t cycles;
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_TIMER | RP2040_RESET_PLL_SYS) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 8, 120) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 12, 0x65000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 4, 0) == RP2040_OK);
    /* STR r0,[r1]; ADDS r2,#1; B to the ADDS. */
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0x32016008)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0x0000e7fd)) == RP2040_OK);
    machine.chip.cpu.registers[0] = 1;
    machine.chip.cpu.registers[1] = RP2040_CLOCKS_BASE + 0x3c;
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
    CHECK(thumby_machine_run_for_us(&machine, &time, 10, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(rp2040_clock_frequency_hz(&machine.chip, RP2040_CLOCK_SYS) == UINT64_C(48000000));
    CHECK(cycles >= 472 && cycles <= 481 && machine.chip.peripherals.timer_time == 10);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x40, 0x10000) == RP2040_OK);
    time = (thumby_machine_time){0};
    CHECK(thumby_machine_run_for_us(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(cycles == 1 && time.ahead_microseconds == 4 && machine.chip.peripherals.timer_time == 15);
    CHECK(thumby_machine_run_for_us(&machine, &time, 4, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(cycles == 0 && time.ahead_microseconds == 0 && machine.chip.peripherals.timer_time == 15);
    return 0;
}

int main(void)
{
    uint64_t single_cycles, dual_cycles;
    uint32_t single_increments, dual_increments;
    CHECK(run_case(false, &single_cycles, &single_increments) == 0);
    CHECK(run_case(true, &dual_cycles, &dual_increments) == 0);
    CHECK(single_cycles == dual_cycles && single_increments == dual_increments);
    CHECK(test_guest_clock_change() == 0);
    return 0;
}
