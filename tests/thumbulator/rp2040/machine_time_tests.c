// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "machine.h"
#include "machine_time_internal.h"
#include "jit.h"
#include "rp2040_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } \
} while (0)

static uint8_t rom[RP2040_BOOTROM_SIZE];
static uint8_t flash[RP2040_FLASH_SIZE];
static thumby_machine machine;

static int test_exception_return_modes(void)
{
    rom[3] = 0x20;
    rom[4] = 1;
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    machine.chip.cpu.vector_table_offset = RP2040_SRAM_BASE;
    machine.chip.cpu.registers[13] = RP2040_SRAM_BASE + 0x1000;
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 16u * 4u,
                         RP2040_SRAM_BASE + 0x201) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 17u * 4u,
                         RP2040_SRAM_BASE + 0x301) == RP2040_OK);
    CHECK(rp2040_enter_exception(&machine.chip, 17, RP2040_SRAM_BASE + 0x100) == RP2040_OK);
    CHECK(machine.chip.cpu.registers[14] == UINT32_C(0xfffffff9));
    CHECK(rp2040_enter_exception(&machine.chip, 16, RP2040_SRAM_BASE + 0x300) == RP2040_OK);
    CHECK(machine.chip.cpu.registers[14] == UINT32_C(0xfffffff1));
    return 0;
}

static int test_timer_interrupt_boundary(void)
{
    thumby_machine_time time = { 0 };
    uint64_t cycles;
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_TIMER | RP2040_RESET_PLL_SYS) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 8, 120) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 12, 0x65000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 4, 0) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x40, 0x3000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x3c, 1) == RP2040_OK);
    CHECK(rp2040_clock_frequency_hz(&machine.chip, RP2040_CLOCK_SYS) == 1000000);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0x30013001)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0xbf003001)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x140, RP2040_SRAM_BASE + 0x201) == RP2040_OK);
    machine.chip.cpu.vector_table_offset = RP2040_SRAM_BASE + 0x100;
    machine.chip.cpu.registers[13] = RP2040_SRAM_BASE + 0x1000;
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
    machine.chip.cpu.interrupt_enabled = 1;
    CHECK(rp2040_write32(&machine.chip, RP2040_TIMER_BASE + 0x10, 2) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_TIMER_BASE + 0x38, 1) == RP2040_OK);
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 2, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(cycles == 2 && machine.chip.cpu.registers[0] == 2 &&
          machine.chip.cpu.active_exception == 0 && (machine.chip.cpu.interrupt_pending & 1u));
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.cpu.active_exception == 16 && machine.chip.cpu.registers[0] == 2 &&
          machine.chip.cpu.registers[14] == UINT32_C(0xfffffff9));
    return 0;
}

/* At 48 MHz, an alarm can become pending while a multi-cycle instruction
 * still has clocks remaining. Neither core may treat that stall as time that
 * can be skipped by the peripherals. */
static int test_alarm_during_stall(void)
{
    thumby_machine_time time = { 0 }, budget_time = { 0 }, saved_time, expected_time;
    uint64_t elapsed, budget_cycles;
    uint32_t stacked_pc;
    uint8_t *initial, *saved, *expected, *actual;
    size_t size;
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_set_flash_writable(&machine.chip, flash, sizeof(flash)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_TIMER | RP2040_RESET_PLL_SYS) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 8, 120) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 12, 0x65000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 4, 0) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x3c, 1) == RP2040_OK);
    CHECK(rp2040_clock_frequency_hz(&machine.chip, RP2040_CLOCK_SYS) == 48000000);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0xbf00b403)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x140, RP2040_SRAM_BASE + 0x201) == RP2040_OK);
    machine.chip.cpu.vector_table_offset = RP2040_SRAM_BASE + 0x100;
    machine.chip.cpu.registers[13] = RP2040_SRAM_BASE + 0x1000;
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
    machine.chip.cpu.interrupt_enabled = 1;
    CHECK(rp2040_write32(&machine.chip, RP2040_TIMER_BASE + 0x10, 1) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_TIMER_BASE + 0x38, 1) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_RTC) == RP2040_OK);
    CHECK(rp2040_set_rtc_calendar(&machine.chip, 0x00202401, 0x01020304) == RP2040_OK);
    CHECK(rp2040_set_rtc_active(&machine.chip, true) == RP2040_OK);
    machine.chip.peripherals.rtc_clkdiv_m1 = 0;
    machine.chip.peripherals.rtc_source_ticks = 0;
    machine.chip.peripherals.rtc_source_remainder = 999999;
    time.fractional.fraction = UINT32_MAX;
    budget_time.fractional.fraction = UINT32_MAX;
    size = thumby_machine_save_size(&machine);
    initial = malloc(size); saved = malloc(size); expected = malloc(size); actual = malloc(size);
    CHECK(initial && saved && expected && actual &&
          thumby_machine_save(&machine, initial, size) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_step_time(&machine, &time, 0, &elapsed) == THUMBY_MACHINE_OK);
    CHECK(elapsed == 1 && time.core_stall[0] == 2 &&
          (machine.chip.cpu.interrupt_pending & 1u) && machine.chip.cpu.active_exception == 0 &&
          (machine.chip.peripherals.rtc_calendar[1] & 0x3fu) == 5u);
    saved_time = time;
    CHECK(thumby_machine_save(&machine, saved, size) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_load(&machine, initial, size) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &budget_time, 1, 0, &budget_cycles) == THUMBY_MACHINE_OK);
    CHECK(budget_cycles == 1 && thumby_machine_save(&machine, actual, size) == THUMBY_MACHINE_OK);
    CHECK(memcmp(saved, actual, size) == 0 && budget_time.core_stall[0] == saved_time.core_stall[0] &&
          budget_time.fractional.fraction == saved_time.fractional.fraction);
    CHECK(thumby_machine_load(&machine, saved, size) == THUMBY_MACHINE_OK);
    time = saved_time;
    CHECK(thumby_machine_step_time(&machine, &time, 0, &elapsed) == THUMBY_MACHINE_OK);
    CHECK(time.core_stall[0] == 1 && machine.chip.cpu.active_exception == 0);
    CHECK(thumby_machine_step_time(&machine, &time, 0, &elapsed) == THUMBY_MACHINE_OK);
    CHECK(time.core_stall[0] == 0 && machine.chip.cpu.active_exception == 0);
    CHECK(thumby_machine_step_time(&machine, &time, 0, &elapsed) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.cpu.active_exception == 16 && machine.chip.cpu.registers[14] == UINT32_C(0xfffffff9));
    CHECK(rp2040_read32(&machine.chip, machine.chip.cpu.registers[13] + 24, &stacked_pc) == RP2040_OK);
    CHECK(stacked_pc == RP2040_SRAM_BASE + 2);
    expected_time = time;
    CHECK(thumby_machine_save(&machine, expected, size) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_load(&machine, saved, size) == THUMBY_MACHINE_OK);
    time = saved_time;
    for (unsigned i = 0; i < 3; ++i)
        CHECK(thumby_machine_step_time(&machine, &time, 0, &elapsed) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_save(&machine, actual, size) == THUMBY_MACHINE_OK);
    CHECK(memcmp(expected, actual, size) == 0 &&
          time.fractional.fraction == expected_time.fractional.fraction &&
          time.core_stall[0] == expected_time.core_stall[0]);
    free(initial); free(saved); free(expected); free(actual);
    return 0;
}

static thumby_machine_status run_one_clock_at_a_time(thumby_machine *m,
    thumby_machine_time *time, uint64_t microseconds, uint64_t *cycles);

/* Both CPUs run before DMA advances; a DMA IRQ can therefore arrive while a
 * multi-cycle instruction is still stalled, with the other core independent. */
static int test_dma_multicore_boundary(void)
{
    thumby_machine_time time = { 0 };
    uint64_t elapsed;
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_set_flash_writable(&machine.chip, flash, sizeof(flash)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_DMA | RP2040_RESET_SPI1) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PSM_BASE + 0x3004, 0x10000) == RP2040_OK);
    /* Core 0 begins a three-cycle PUSH; core 1 keeps issuing one-cycle adds. */
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0xbf00b403)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x20, UINT32_C(0x31013101)) == RP2040_OK);
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
    machine.chip.core1.registers[15] = RP2040_SRAM_BASE + 0x20;
    machine.chip.cpu.registers[13] = RP2040_SRAM_BASE + 0x1000;
    machine.chip.cpu.vector_table_offset = RP2040_SRAM_BASE + 0x100;
    machine.chip.cpu.interrupt_enabled = 1u << 11;
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x16c,
                         RP2040_SRAM_BASE + 0x201) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SPI1_BASE, 7) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SPI1_BASE + 0x10, 2) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SPI1_BASE + 4, 2) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SPI1_BASE + 0x24, 2) == RP2040_OK);
    machine.chip.sram[0x80] = 0xa5;
    CHECK(rp2040_write32(&machine.chip, RP2040_DMA_BASE, RP2040_SRAM_BASE + 0x80) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_DMA_BASE + 4, RP2040_SPI1_BASE + 8) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_DMA_BASE + 8, 1) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_DMA_BASE + 0x10, 0x90011) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_DMA_BASE + 0x404, 1) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_DMA_BASE + 0x430, 1) == RP2040_OK);
    {
        size_t size = thumby_machine_save_size(&machine);
        uint8_t *initial = malloc(size), *expected = malloc(size), *actual = malloc(size);
        thumby_machine_time expected_time;
        uint64_t expected_cycles, actual_cycles;
        CHECK(initial && expected && actual);
        CHECK(thumby_machine_save(&machine, initial, size) == THUMBY_MACHINE_OK);
        CHECK(run_one_clock_at_a_time(&machine, &time, 1, &expected_cycles) == THUMBY_MACHINE_OK);
        expected_time = time;
        CHECK(thumby_machine_save(&machine, expected, size) == THUMBY_MACHINE_OK);
        CHECK(thumby_machine_load(&machine, initial, size) == THUMBY_MACHINE_OK);
        time = (thumby_machine_time){ 0 };
        CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &actual_cycles) == THUMBY_MACHINE_OK);
        CHECK(thumby_machine_save(&machine, actual, size) == THUMBY_MACHINE_OK);
        CHECK(expected_cycles == actual_cycles && memcmp(expected, actual, size) == 0 &&
              time.fractional.fraction == expected_time.fractional.fraction &&
              time.ahead_microseconds == expected_time.ahead_microseconds &&
              time.core_stall[0] == expected_time.core_stall[0] &&
              time.core_stall[1] == expected_time.core_stall[1]);
        CHECK(thumby_machine_load(&machine, initial, size) == THUMBY_MACHINE_OK);
        time = (thumby_machine_time){ 0 };
        free(initial); free(expected); free(actual);
    }
    CHECK(thumby_machine_step_time(&machine, &time, 0, &elapsed) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.cpu.registers[15] == RP2040_SRAM_BASE + 2 &&
          machine.chip.cpu.registers[13] == RP2040_SRAM_BASE + 0xff8 &&
          time.core_stall[0] == 2 && machine.chip.cpu.active_exception == 0 &&
          machine.chip.core1.registers[1] == 1);
    CHECK(machine.chip.peripherals.dma[0].transfer_count == 0 &&
          machine.chip.peripherals.spi[1].tx_count == 1);
    CHECK((machine.chip.cpu.interrupt_pending & (1u << 11)) &&
          (machine.chip.core1.interrupt_pending & (1u << 11)));
    CHECK(thumby_machine_step_time(&machine, &time, 0, &elapsed) == THUMBY_MACHINE_OK);
    CHECK(time.core_stall[0] == 1 && machine.chip.cpu.active_exception == 0 &&
          machine.chip.core1.registers[1] == 2);
    machine.chip.core1.vector_table_offset = RP2040_SRAM_BASE + 0x100;
    machine.chip.cpu.registers[13] = RP2040_SRAM_BASE + 0x1000;
    machine.chip.core1.registers[13] = RP2040_SRAM_BASE + 0x2000;
    machine.chip.core1.interrupt_enabled = 1u << 11;
    CHECK(thumby_machine_step_time(&machine, &time, 0, &elapsed) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.cpu.active_exception == 0 && machine.chip.core1.active_exception == 27 &&
          time.core_stall[0] == 0);
    CHECK(thumby_machine_step_time(&machine, &time, 0, &elapsed) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.cpu.active_exception == 27 && machine.chip.core1.active_exception == 27 &&
          machine.chip.cpu.registers[14] == UINT32_C(0xfffffff9) &&
          machine.chip.core1.registers[14] == UINT32_C(0xfffffff9));
    return 0;
}

/* Test-only unbatched driver: device and CPU timing share the production
 * single-clock primitive, while deadline and batching decisions do not. */
static thumby_machine_status run_one_clock_at_a_time(thumby_machine *m,
    thumby_machine_time *time, uint64_t microseconds, uint64_t *cycles)
{
    uint64_t remaining;
    *cycles = 0;
    if (time->ahead_microseconds >= microseconds) {
        time->ahead_microseconds -= microseconds;
        return THUMBY_MACHINE_OK;
    }
    remaining = microseconds - time->ahead_microseconds;
    time->ahead_microseconds = 0;
    while (remaining) {
        uint64_t elapsed;
        thumby_machine_status status = thumby_machine_step_time(m, time, 0, &elapsed);
        if (status != THUMBY_MACHINE_OK) return status;
        ++*cycles;
        if (elapsed >= remaining) {
            time->ahead_microseconds = elapsed - remaining;
            break;
        }
        remaining -= elapsed;
    }
    return THUMBY_MACHINE_OK;
}

/* Match the production 48 kHz audio cadence over three 60 Hz video frames.
 * Three frames should total exactly 50 ms, including the carried sample phase. */
static int test_audio_sample_scheduler_boundary(void)
{
    thumby_machine_time reference_time = {0}, budget_time = {0};
    uint64_t reference_cycles = 0, budget_cycles = 0, one_call_cycles;
    size_t size;
    uint8_t *initial, *reference, *budgeted;
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_set_flash_writable(&machine.chip, flash, sizeof(flash)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_TIMER | RP2040_RESET_PLL_SYS) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 8, 120) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 12, 0x65000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 4, 0) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x3c, 1) == RP2040_OK);
    CHECK(rp2040_clock_frequency_hz(&machine.chip, RP2040_CLOCK_SYS) == UINT64_C(48000000));
    /* MOVS r0,#1; ADDS r2,#1; B back to ADDS. */
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0x32013001)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0xe7fde7fd)) == RP2040_OK);
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
    size = thumby_machine_save_size(&machine);
    initial = malloc(size); reference = malloc(size); budgeted = malloc(size);
    CHECK(initial && reference && budgeted &&
          thumby_machine_save(&machine, initial, size) == THUMBY_MACHINE_OK);
    for (unsigned sample = 0; sample < 2400; ++sample) {
        uint32_t interval = thumby_machine_next_audio_sample_us(&reference_time);
        CHECK(interval == 20 || interval == 21);
        CHECK(run_one_clock_at_a_time(&machine, &reference_time, interval, &one_call_cycles) == THUMBY_MACHINE_OK);
        reference_cycles += one_call_cycles;
    }
    CHECK(reference_time.audio_sample_phase == 0 && machine.chip.peripherals.timer_time == 50000);
    CHECK(thumby_machine_save(&machine, reference, size) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_load(&machine, initial, size) == THUMBY_MACHINE_OK);
    for (unsigned sample = 0; sample < 2400; ++sample) {
        uint32_t interval = thumby_machine_next_audio_sample_us(&budget_time);
        CHECK(interval == 20 || interval == 21);
        CHECK(thumby_machine_run_for_us_budgeted(&machine, &budget_time, interval, 0,
                                                  &one_call_cycles) == THUMBY_MACHINE_OK);
        budget_cycles += one_call_cycles;
    }
    CHECK(budget_time.audio_sample_phase == 0 && machine.chip.peripherals.timer_time == 50000);
    CHECK(thumby_machine_save(&machine, budgeted, size) == THUMBY_MACHINE_OK);
    CHECK(reference_cycles == budget_cycles && memcmp(reference, budgeted, size) == 0 &&
          reference_time.fractional.fraction == budget_time.fractional.fraction &&
          reference_time.ahead_microseconds == budget_time.ahead_microseconds);
    free(initial); free(reference); free(budgeted);
    return 0;
}

static int run_case(bool multicore, bool jit, uint64_t *cycles_out, uint32_t *increments)
{
    thumby_machine_time time = {0};
    uint64_t cycles;
    rom[3] = 0x20;
    rom[4] = 1;
    rom[5] = 1;
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_set_jit_enabled(&machine.chip, jit) == RP2040_OK);
    CHECK(rp2040_set_flash_writable(&machine.chip, flash, sizeof(flash)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_TIMER) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0xe7fd3001)) == RP2040_OK);
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
    if (multicore) {
        CHECK(rp2040_write32(&machine.chip, RP2040_PSM_BASE + 0x3004, 0x10000) == RP2040_OK);
        machine.chip.core1.registers[15] = RP2040_SRAM_BASE;
    }
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 100, 0, &cycles) == THUMBY_MACHINE_OK);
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
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 10, 0, &cycles) == THUMBY_MACHINE_OK);
    /* The first interval can leave up to one 6.5 MHz cycle in the fraction. */
    CHECK(cycles >= 472 && cycles <= 481);
    CHECK(machine.chip.peripherals.timer_time == 110);
    {
        thumby_clock_time direct = saved_time.fractional;
        uint64_t elapsed, sum = 0;
        for (uint64_t i = 0; i < cycles; ++i) {
            CHECK(thumby_clock_time_advance(&direct, 1, 48000000, &elapsed));
            sum += elapsed;
        }
        CHECK(sum == 10 && direct.fraction == time.fractional.fraction);
    }
    uint64_t whole_cycles = cycles, split_cycles;
    uint32_t whole_r0 = machine.chip.cpu.registers[0];
    uint32_t whole_pc = machine.chip.cpu.registers[15];
    thumby_machine_time whole_time = time;
    CHECK(thumby_machine_load(&machine, saved, saved_size) == THUMBY_MACHINE_OK);
    free(saved);
    time = saved_time;
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 3, 0, &cycles) == THUMBY_MACHINE_OK);
    split_cycles = cycles;
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 7, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(split_cycles + cycles == whole_cycles && machine.chip.cpu.registers[0] == whole_r0 &&
          machine.chip.cpu.registers[15] == whole_pc && machine.chip.peripherals.timer_time == 110 &&
          time.fractional.fraction == whole_time.fractional.fraction &&
          time.ahead_microseconds == whole_time.ahead_microseconds &&
          time.core_stall[0] == whole_time.core_stall[0] &&
          time.core_stall[1] == whole_time.core_stall[1]);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x20, UINT32_C(0xbf30bf30)) == RP2040_OK);
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE + 0x20;
    if (multicore) machine.chip.core1.registers[15] = RP2040_SRAM_BASE + 0x20;
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 10, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.cpu.waiting_for_interrupt && machine.chip.peripherals.timer_time == 120);
    if (multicore) CHECK(machine.chip.core1.waiting_for_interrupt);
    rp2040_jit_destroy(&machine.chip);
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
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 10, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(rp2040_clock_frequency_hz(&machine.chip, RP2040_CLOCK_SYS) == UINT64_C(48000000));
    CHECK(cycles >= 472 && cycles <= 481 && machine.chip.peripherals.timer_time == 10);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x40, 0x10000) == RP2040_OK);
    time = (thumby_machine_time){0};
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(cycles == 1 && time.ahead_microseconds == 4 && machine.chip.peripherals.timer_time == 15);
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 4, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(cycles == 0 && time.ahead_microseconds == 0 && machine.chip.peripherals.timer_time == 15);
    return 0;
}

/* A guest clock write changes the cycle quantum while the timer continues
 * in wall time. Check that an alarm which expires after the write is handled
 * identically by the batched and one-clock-at-a-time drivers. */
static int test_alarm_across_guest_clock_change(void)
{
    thumby_machine_time time = {0}, expected_time;
    uint64_t expected_cycles, actual_cycles;
    uint32_t stacked_pc;
    size_t size;
    uint8_t *initial, *expected, *actual;
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_set_flash_writable(&machine.chip, flash, sizeof(flash)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_TIMER | RP2040_RESET_PLL_SYS) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 8, 120) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 12, 0x65000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 4, 0) == RP2040_OK);
    /* STR r0,[r1]; ADDS r2,#1; B to the ADDS. */
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0x32016008)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0x0000e7fd)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x140,
                         RP2040_SRAM_BASE + 0x201) == RP2040_OK);
    machine.chip.cpu.registers[0] = 1;
    machine.chip.cpu.registers[1] = RP2040_CLOCKS_BASE + 0x3c;
    machine.chip.cpu.registers[13] = RP2040_SRAM_BASE + 0x1000;
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
    machine.chip.cpu.vector_table_offset = RP2040_SRAM_BASE + 0x100;
    machine.chip.cpu.interrupt_enabled = 1u;
    CHECK(rp2040_write32(&machine.chip, RP2040_TIMER_BASE + 0x10, 2) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_TIMER_BASE + 0x38, 1) == RP2040_OK);
    size = thumby_machine_save_size(&machine);
    initial = malloc(size); expected = malloc(size); actual = malloc(size);
    CHECK(initial && expected && actual);
    CHECK(thumby_machine_save(&machine, initial, size) == THUMBY_MACHINE_OK);
    CHECK(run_one_clock_at_a_time(&machine, &time, 4, &expected_cycles) == THUMBY_MACHINE_OK);
    expected_time = time;
    CHECK(thumby_machine_save(&machine, expected, size) == THUMBY_MACHINE_OK);
    CHECK(rp2040_clock_frequency_hz(&machine.chip, RP2040_CLOCK_SYS) == UINT64_C(48000000) &&
          machine.chip.cpu.active_exception == 16 &&
          rp2040_read32(&machine.chip, machine.chip.cpu.registers[13] + 24, &stacked_pc) == RP2040_OK);
    CHECK(stacked_pc >= RP2040_SRAM_BASE + 2 && stacked_pc <= RP2040_SRAM_BASE + 8);
    CHECK(thumby_machine_load(&machine, initial, size) == THUMBY_MACHINE_OK);
    time = (thumby_machine_time){0};
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 4, 0, &actual_cycles) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_save(&machine, actual, size) == THUMBY_MACHINE_OK);
    CHECK(expected_cycles == actual_cycles && memcmp(expected, actual, size) == 0 &&
          time.fractional.fraction == expected_time.fractional.fraction &&
          time.ahead_microseconds == expected_time.ahead_microseconds &&
          time.core_stall[0] == expected_time.core_stall[0]);
    free(initial); free(expected); free(actual);
    return 0;
}

/* The clock write itself is a two-cycle store. Its remaining modeled clock
 * must use the newly selected SYS frequency after the instruction issues. */
static int test_clock_change_during_stall(void)
{
    thumby_machine_time reference_time = {0}, budget_time = {0};
    uint64_t reference_cycles, budget_cycles;
    size_t size;
    uint8_t *initial, *reference, *budgeted;
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_set_flash_writable(&machine.chip, flash, sizeof(flash)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_TIMER | RP2040_RESET_PLL_SYS) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 8, 120) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 12, 0x65000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 4, 0) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x40, 0x3000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x3c, 1) == RP2040_OK);
    CHECK(rp2040_clock_frequency_hz(&machine.chip, RP2040_CLOCK_SYS) == UINT64_C(1000000));
    /* STR r0,[r1]; ADDS r2,#1; B to the ADDS. */
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0x32016008)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0x0000e7fd)) == RP2040_OK);
    machine.chip.cpu.registers[0] = 0x100;
    machine.chip.cpu.registers[1] = RP2040_CLOCKS_BASE + 0x40;
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
    size = thumby_machine_save_size(&machine);
    initial = malloc(size); reference = malloc(size); budgeted = malloc(size);
    CHECK(initial && reference && budgeted);
    CHECK(thumby_machine_save(&machine, initial, size) == THUMBY_MACHINE_OK);
    CHECK(run_one_clock_at_a_time(&machine, &reference_time, 1, &reference_cycles) == THUMBY_MACHINE_OK);
    CHECK(reference_cycles == 1 && machine.chip.cpu.registers[15] == RP2040_SRAM_BASE + 2 &&
          rp2040_clock_frequency_hz(&machine.chip, RP2040_CLOCK_SYS) == UINT64_C(48000000) &&
          reference_time.core_stall[0] == 1);
    CHECK(run_one_clock_at_a_time(&machine, &reference_time, 1, &reference_cycles) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_save(&machine, reference, size) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_load(&machine, initial, size) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &budget_time, 1, 0, &budget_cycles) == THUMBY_MACHINE_OK);
    CHECK(budget_cycles == 1 && budget_time.core_stall[0] == 1 &&
          rp2040_clock_frequency_hz(&machine.chip, RP2040_CLOCK_SYS) == UINT64_C(48000000));
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &budget_time, 1, 0, &budget_cycles) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_save(&machine, budgeted, size) == THUMBY_MACHINE_OK);
    CHECK(reference_cycles == budget_cycles && memcmp(reference, budgeted, size) == 0 &&
          reference_time.fractional.fraction == budget_time.fractional.fraction &&
          reference_time.ahead_microseconds == budget_time.ahead_microseconds &&
          reference_time.core_stall[0] == budget_time.core_stall[0]);
    free(initial); free(reference); free(budgeted);
    return 0;
}

static int test_core_instruction_timing(void)
{
    thumby_machine_time time = {0};
    uint64_t cycles;
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_set_flash_writable(&machine.chip, flash, sizeof(flash)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_TIMER | RP2040_RESET_PLL_SYS) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 8, 120) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 12, 0x65000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 4, 0) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x40, 0x3000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x3c, 1) == RP2040_OK);
    CHECK(rp2040_clock_frequency_hz(&machine.chip, RP2040_CLOCK_SYS) == 1000000);
    CHECK(rp2040_write32(&machine.chip, RP2040_PSM_BASE + 0x3004, 0x10000) == RP2040_OK);
    /* Core 0: ADD, taken B to the next instruction, ADD. */
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0xe7ff3001)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0xe7fe3001)) == RP2040_OK);
    /* Core 1: three consecutive ADDs followed by a self-branch. */
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x20, UINT32_C(0x31013101)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x24, UINT32_C(0xe7fe3101)) == RP2040_OK);
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
    machine.chip.core1.registers[15] = RP2040_SRAM_BASE + 0x20;
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK && cycles == 1);
    CHECK(machine.chip.cpu.registers[0] == 1 && machine.chip.core1.registers[1] == 1);
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(time.core_stall[0] == 1 && machine.chip.core1.registers[1] == 2);
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.cpu.registers[0] == 1 && time.core_stall[0] == 0 && machine.chip.core1.registers[1] == 3);
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.cpu.registers[0] == 2);
    /* PUSH {r0,r1} occupies three cycles; the other core remains runnable. */
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x40, UINT32_C(0xbf00b403)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x60, UINT32_C(0x32013201)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x64, UINT32_C(0xbf003201)) == RP2040_OK);
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE + 0x40;
    machine.chip.cpu.registers[13] = RP2040_SRAM_BASE + 0x1000;
    machine.chip.core1.registers[15] = RP2040_SRAM_BASE + 0x60;
    time.core_stall[0] = time.core_stall[1] = 0;
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(time.core_stall[0] == 2 && machine.chip.cpu.registers[13] == RP2040_SRAM_BASE + 0xff8);
    size_t saved_size = thumby_machine_save_size(&machine);
    uint8_t *saved = malloc(saved_size);
    thumby_machine_time saved_time = time;
    CHECK(saved != NULL && thumby_machine_save(&machine, saved, saved_size) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 2, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(time.core_stall[0] == 0 && machine.chip.cpu.registers[15] == RP2040_SRAM_BASE + 0x42 &&
          machine.chip.core1.registers[2] == 3);
    CHECK(thumby_machine_load(&machine, saved, saved_size) == THUMBY_MACHINE_OK);
    free(saved);
    time = saved_time;
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 2, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(time.core_stall[0] == 0 && machine.chip.cpu.registers[13] == RP2040_SRAM_BASE + 0xff8 &&
          machine.chip.cpu.registers[15] == RP2040_SRAM_BASE + 0x42 && machine.chip.core1.registers[2] == 3);
    /* Single-cycle SIO and two-cycle SRAM stores have different timing. */
    CHECK(rp2040_write32(&machine.chip, RP2040_PSM_BASE + 0x2004, 0x10000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x80, UINT32_C(0xbf006008)) == RP2040_OK);
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE + 0x80;
    machine.chip.cpu.registers[1] = RP2040_SRAM_BASE + 0xc0;
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(time.core_stall[0] == 1);
    time.core_stall[0] = 0;
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE + 0x80;
    machine.chip.cpu.registers[1] = RP2040_SIO_BASE + 0x10;
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(time.core_stall[0] == 0);
    /* A taken conditional branch costs two cycles even when its target is
     * the same address as fallthrough. */
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x90, UINT32_C(0xbf00d0ff)) == RP2040_OK);
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE + 0x90;
    machine.chip.cpu.zero = true;
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(time.core_stall[0] == 1);
    time.core_stall[0] = 0;
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE + 0x90;
    machine.chip.cpu.zero = false;
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(time.core_stall[0] == 0);
    /* BL takes three cycles, STM with two registers takes three, and POP
     * including PC and one general register takes five. */
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0xa0, UINT32_C(0xf800f000)) == RP2040_OK);
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE + 0xa0;
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(time.core_stall[0] == 2);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0xa4, UINT32_C(0xbf00c105)) == RP2040_OK);
    time.core_stall[0] = 0;
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE + 0xa4;
    machine.chip.cpu.registers[1] = RP2040_SRAM_BASE + 0x100;
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(time.core_stall[0] == 2);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0xa8, UINT32_C(0xbf00bd01)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x104, RP2040_SRAM_BASE + 1) == RP2040_OK);
    time.core_stall[0] = 0;
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE + 0xa8;
    machine.chip.cpu.registers[13] = RP2040_SRAM_BASE + 0x100;
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(time.core_stall[0] == 4 && machine.chip.cpu.registers[15] == RP2040_SRAM_BASE);
    /* Sub-microsecond cycles must still advance active PWM. */
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x40, 0x100) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_PWM) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PWM_BASE + 4, 0x10) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PWM_BASE, 1) == RP2040_OK);
    time = (thumby_machine_time){0};
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK);
    CHECK(cycles >= 48 && cycles <= 49 && machine.chip.peripherals.pwm[0].counter == cycles);
    return 0;
}

static int test_core1_transition(void)
{
    thumby_machine_time time = {0};
    uint64_t cycles;
    rom[4] = 1;
    rom[5] = 1;
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_PLL_SYS) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 8, 120) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 12, 0x65000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 4, 0) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x40, 0x3000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x3c, 1) == RP2040_OK);
    CHECK(rp2040_clock_frequency_hz(&machine.chip, RP2040_CLOCK_SYS) == 1000000);
    /* STR r0,[r1] starts core 1, whose first ADD runs on that clock. */
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0xbf006008)) == RP2040_OK);
    /* Releasing core 1 resets it to the boot ROM reset vector. */
    machine.chip.bootrom[0x100] = 0x01;
    machine.chip.bootrom[0x101] = 0x32;
    machine.chip.bootrom[0x102] = 0x01;
    machine.chip.bootrom[0x103] = 0x32;
    machine.chip.cpu.registers[0] = 0x10000;
    machine.chip.cpu.registers[1] = RP2040_PSM_BASE + 0x3004;
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK && cycles == 1);
    CHECK(machine.chip.core1.registers[2] == 1 && machine.chip.core1.registers[15] == 0x102);
    /* Stop core 1 on the next clock; it must not execute its second ADD. */
    time.core_stall[0] = 0;
    machine.chip.cpu.registers[1] = RP2040_PSM_BASE + 0x2004;
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
    CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 1, 0, &cycles) == THUMBY_MACHINE_OK && cycles == 1);
    CHECK(machine.chip.core1.registers[15] == 0x100 && machine.fault_core == 0 && time.core_stall[1] == 0);
    return 0;
}

static int test_budgeted_cpu_cycles(void)
{
    for (unsigned limit = 7; limit <= 9; limit += 2) {
        uint64_t cycles;
        unsigned stall;
        CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0x60183001)) == RP2040_OK);
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0x32016819)) == RP2040_OK);
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 8, UINT32_C(0xbf00e7fa)) == RP2040_OK);
        machine.chip.cpu.registers[3] = RP2040_SRAM_BASE + 0x100;
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_step_budgeted(&machine.chip, limit, &cycles, &stall) == RP2040_OK);
        CHECK(cycles == limit && machine.chip.cpu.registers[1] == 1 && machine.chip.cpu.registers[2] == 1);
        if (limit == 7) {
            CHECK(stall == 1 && machine.chip.cpu.registers[0] == 1 &&
                  machine.chip.cpu.registers[15] == RP2040_SRAM_BASE);
        } else {
            CHECK(stall == 0 && machine.chip.cpu.registers[0] == 2 &&
                  machine.chip.cpu.registers[15] == RP2040_SRAM_BASE + 2);
        }
    }
    return 0;
}

static int test_budgeted_replay(bool jit)
{
    thumby_machine_time time = {0};
    uint64_t first_cycles, replay_cycles;
    size_t size;
    uint8_t *initial, *first, *replay;
    rom[4] = rom[5] = 1;
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_set_jit_enabled(&machine.chip, jit) == RP2040_OK);
    CHECK(rp2040_set_flash_writable(&machine.chip, flash, sizeof(flash)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_TIMER | RP2040_RESET_PLL_SYS) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 8, 120) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 12, 0x65000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 4, 0) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x3c, 1) == RP2040_OK);
    /* ADD; store to SRAM; load from SRAM; compare; conditional branch; loop. */
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0x60183001)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0x29026819)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 8, UINT32_C(0xe7fad1fa)) == RP2040_OK);
    machine.chip.cpu.registers[3] = RP2040_SRAM_BASE + 0x100;
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
    CHECK(rp2040_write32(&machine.chip, RP2040_TIMER_BASE + 0x10, 10) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_TIMER_BASE + 0x38, 1) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_RTC) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RTC_BASE, 0) == RP2040_OK);
    CHECK(rp2040_set_rtc_calendar(&machine.chip, 0x00202401, 0x01020304) == RP2040_OK);
    CHECK(rp2040_set_rtc_active(&machine.chip, true) == RP2040_OK);
    size = thumby_machine_save_size(&machine);
    initial = malloc(size); first = malloc(size); replay = malloc(size);
    CHECK(initial && first && replay);
    for (unsigned i = 0; i < 25; ++i) {
        thumby_machine_time saved_time, expected_time;
        if (i == 3) {
            CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_PWM) == RP2040_OK);
            CHECK(rp2040_write32(&machine.chip, RP2040_PWM_BASE + 4, 0x13) == RP2040_OK);
            CHECK(rp2040_write32(&machine.chip, RP2040_PWM_BASE + 0x10, 7) == RP2040_OK);
            CHECK(rp2040_write32(&machine.chip, RP2040_PWM_BASE, 1) == RP2040_OK);
        }
        if (i == 4) CHECK(rp2040_write32(&machine.chip, RP2040_PWM_BASE + 0x10, 11) == RP2040_OK);
        if (i == 5) {
            CHECK(rp2040_write32(&machine.chip, RP2040_PWM_BASE, 0) == RP2040_OK);
            CHECK(rp2040_write32(&machine.chip, RP2040_TIMER_BASE + 0x34, 1) == RP2040_OK);
        }
        if (i == 7) CHECK(rp2040_write32(&machine.chip, RP2040_PSM_BASE + 0x3004, 0x10000) == RP2040_OK);
        if (i == 9) CHECK(rp2040_write32(&machine.chip, RP2040_PSM_BASE + 0x2004, 0x10000) == RP2040_OK);
        if (i == 10) {
            /* Loop through STM, LDM, PUSH, POP, BL, and a direct branch. */
            CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0x60183001)) == RP2040_OK);
            CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0xc4036819)) == RP2040_OK);
            CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 8, UINT32_C(0xb503cd03)) == RP2040_OK);
            CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 12, UINT32_C(0xf000bd03)) == RP2040_OK);
            CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 16, UINT32_C(0xe7f5f800)) == RP2040_OK);
            machine.chip.cpu.registers[4] = RP2040_SRAM_BASE + 0x2000;
            machine.chip.cpu.registers[5] = RP2040_SRAM_BASE + 0x2000;
            machine.chip.cpu.registers[13] = RP2040_SRAM_BASE + 0x1000;
            machine.chip.cpu.registers[14] = RP2040_SRAM_BASE + 0x0f;
            machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
            time.core_stall[0] = 0;
        }
        if (i == 12) {
            /* Guest code changes CLK_SYS; the budget must refresh immediately. */
            CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x400, UINT32_C(0xe7fe6008)) == RP2040_OK);
            machine.chip.cpu.registers[0] = 0;
            machine.chip.cpu.registers[1] = RP2040_CLOCKS_BASE + 0x3c;
            machine.chip.cpu.registers[15] = RP2040_SRAM_BASE + 0x400;
            time.core_stall[0] = 0;
        }
        if (i == 13) CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x40, 0x3000) == RP2040_OK);
        if (i == 11) {
            /* An SRAM store changes the next instruction before it is fetched. */
            CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x400, UINT32_C(0x21008008)) == RP2040_OK);
            CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x404, UINT32_C(0xbf00e7fe)) == RP2040_OK);
            machine.chip.cpu.registers[0] = 0x2207;
            machine.chip.cpu.registers[1] = RP2040_SRAM_BASE + 0x402;
            machine.chip.cpu.registers[15] = RP2040_SRAM_BASE + 0x400;
            time.core_stall[0] = 0;
        }
        if (i == 18) CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x40, 0x10000) == RP2040_OK);
        if (i == 20) {
            /* Three one-cycle operations form a native block when JIT is on. */
            CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x40, 0x100) == RP2040_OK);
            CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x800, UINT32_C(0x30013001)) == RP2040_OK);
            CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x804, UINT32_C(0xe7fb3001)) == RP2040_OK);
            machine.chip.cpu.registers[15] = RP2040_SRAM_BASE + 0x800;
            time.core_stall[0] = 0;
        }
        saved_time = time;
        CHECK(thumby_machine_save(&machine, initial, size) == THUMBY_MACHINE_OK);
        CHECK(run_one_clock_at_a_time(&machine, &time, 3, &first_cycles) == THUMBY_MACHINE_OK);
        expected_time = time;
        CHECK(thumby_machine_save(&machine, first, size) == THUMBY_MACHINE_OK);
        CHECK(thumby_machine_load(&machine, initial, size) == THUMBY_MACHINE_OK);
        time = saved_time;
        CHECK(thumby_machine_run_for_us_budgeted(&machine, &time, 3, 0, &replay_cycles) == THUMBY_MACHINE_OK);
        CHECK(thumby_machine_save(&machine, replay, size) == THUMBY_MACHINE_OK);
        CHECK(first_cycles == replay_cycles && memcmp(first, replay, size) == 0);
        CHECK(time.fractional.fraction == expected_time.fractional.fraction &&
              time.ahead_microseconds == expected_time.ahead_microseconds &&
              time.core_stall[0] == expected_time.core_stall[0] &&
              time.core_stall[1] == expected_time.core_stall[1] &&
              time.audio_sample_phase == expected_time.audio_sample_phase);
    }
    free(initial); free(first); free(replay);
    rp2040_jit_destroy(&machine.chip);
    return 0;
}

int main(void)
{
    uint64_t single_cycles, dual_cycles;
    uint32_t single_increments, dual_increments;
    CHECK(test_exception_return_modes() == 0);
    CHECK(test_timer_interrupt_boundary() == 0);
    CHECK(test_alarm_during_stall() == 0);
    CHECK(test_dma_multicore_boundary() == 0);
    /* BNE uses the budgeted interpreter's direct path for both outcomes and
     * both signs of displacement, preserving flags and branch timing. */
    {
        const uint16_t branches[] = { UINT16_C(0xd102), UINT16_C(0xd1fc) };
        const uint32_t targets[] = { RP2040_SRAM_BASE + 8, RP2040_SRAM_BASE - 4 };
        rom[3] = 0x20;
        rom[4] = 1;
        CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
        for (unsigned i = 0; i < 2; ++i) {
            for (unsigned taken = 0; taken < 2; ++taken) {
                uint64_t used = 0;
                unsigned stall = 0;
                CHECK(rp2040_write16(&machine.chip, RP2040_SRAM_BASE, branches[i]) == RP2040_OK);
                machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
                machine.chip.cpu.zero = !taken;
                machine.chip.cpu.negative = true;
                machine.chip.cpu.carry = true;
                machine.chip.cpu.overflow = true;
                CHECK(rp2040_step_budgeted(&machine.chip, taken ? 2 : 1, &used, &stall) == RP2040_OK);
                CHECK(used == (taken ? 2u : 1u) && stall == 0 &&
                      machine.chip.cpu.registers[15] == (taken ? targets[i] : RP2040_SRAM_BASE + 2) &&
                      machine.chip.cpu.zero == !taken && machine.chip.cpu.negative &&
                      machine.chip.cpu.carry && machine.chip.cpu.overflow);
            }
        }
    }
    if (rp2040_jit_host_supported()) {
        size_t cycles = 0;
        rom[3] = 0x20;
        rom[4] = 1;
        CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
        CHECK(rp2040_set_jit_enabled(&machine.chip, true) == RP2040_OK);
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0x30013001)) == RP2040_OK);
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0xe7fe3001)) == RP2040_OK);
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(!rp2040_jit_try_cycle_block(&machine.chip, 2, &cycles));
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 3, &cycles));
        CHECK(cycles == 3 && machine.chip.cpu.registers[0] == 3 &&
              machine.chip.cpu.registers[15] == RP2040_SRAM_BASE + 6);
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(!rp2040_jit_try_cycle_block(&machine.chip, 2, &cycles));
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0x46013001)) == RP2040_OK);
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0xe7fe3101)) == RP2040_OK);
        machine.chip.cpu.registers[0] = 10;
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 3, &cycles));
        CHECK(cycles == 3 && machine.chip.cpu.registers[0] == 11 &&
              machine.chip.cpu.registers[1] == 12 &&
              machine.chip.cpu.registers[15] == RP2040_SRAM_BASE + 6);
        /* The translated branch sees flags written inside the block. */
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0x21012001)) == RP2040_OK);
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0xd1002200)) == RP2040_OK);
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 5, &cycles));
        CHECK(cycles == 4 && machine.chip.cpu.registers[15] == RP2040_SRAM_BASE + 8);
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0xd1002201)) == RP2040_OK);
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 5, &cycles));
        CHECK(cycles == 5 && machine.chip.cpu.registers[15] == RP2040_SRAM_BASE + 10);
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(!rp2040_jit_try_cycle_block(&machine.chip, 4, &cycles));
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0xe7fb2201)) == RP2040_OK);
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 5, &cycles));
        CHECK(cycles == 5 && machine.chip.cpu.registers[15] == RP2040_SRAM_BASE);
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 10, &cycles));
        CHECK(cycles == 10 && machine.chip.cpu.registers[15] == RP2040_SRAM_BASE);
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 9, &cycles));
        CHECK(cycles == 5 && machine.chip.cpu.registers[15] == RP2040_SRAM_BASE);
        /* Follow a register block with an aligned SRAM load; a short budget
         * must leave the load for the scheduler, without changing its target. */
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0x21012001)) == RP2040_OK);
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x100, UINT32_C(0x12345678)) == RP2040_OK);
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0x68232201)) == RP2040_OK);
        machine.chip.cpu.registers[4] = RP2040_SRAM_BASE + 0x100;
        machine.chip.cpu.registers[3] = 0;
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 4, &cycles));
        CHECK(cycles == 3 && machine.chip.cpu.registers[3] == 0 &&
              machine.chip.cpu.registers[15] == RP2040_SRAM_BASE + 6);
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 5, &cycles));
        CHECK(cycles == 5 && machine.chip.cpu.registers[3] == UINT32_C(0x12345678) &&
              machine.chip.cpu.registers[15] == RP2040_SRAM_BASE + 8);
        machine.chip.cpu.registers[4] = RP2040_SIO_BASE;
        machine.chip.cpu.registers[3] = UINT32_C(0xabcdef01);
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 5, &cycles));
        CHECK(cycles == 3 && machine.chip.cpu.registers[3] == UINT32_C(0xabcdef01) &&
              machine.chip.cpu.registers[15] == RP2040_SRAM_BASE + 6);
        /* STR r3,[r4], then PUSH {r0,r1}: both write only after the full
         * transfer cost fits. */
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0x60232201)) == RP2040_OK);
        machine.chip.cpu.registers[4] = RP2040_SRAM_BASE + 0x100;
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 5, &cycles));
        CHECK(cycles == 5 && rp2040_read_le32(&machine.chip.sram[0x100]) == UINT32_C(0xabcdef01));
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0xb4032201)) == RP2040_OK);
        machine.chip.cpu.registers[13] = RP2040_SRAM_BASE + 0x120;
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 5, &cycles));
        CHECK(cycles == 3 && machine.chip.cpu.registers[13] == RP2040_SRAM_BASE + 0x120);
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 6, &cycles));
        CHECK(cycles == 6 && machine.chip.cpu.registers[13] == RP2040_SRAM_BASE + 0x118 &&
              rp2040_read_le32(&machine.chip.sram[0x118]) == 1 &&
              rp2040_read_le32(&machine.chip.sram[0x11c]) == 1);
        /* BX r4 requires two cycles and must reject non-Thumb targets. */
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0x47202201)) == RP2040_OK);
        machine.chip.cpu.registers[4] = RP2040_SRAM_BASE + 0x101;
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 4, &cycles));
        CHECK(cycles == 3 && machine.chip.cpu.registers[15] == RP2040_SRAM_BASE + 6);
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 5, &cycles));
        CHECK(cycles == 5 && machine.chip.cpu.registers[15] == RP2040_SRAM_BASE + 0x100);
        machine.chip.cpu.registers[4] = RP2040_SRAM_BASE + 0x100;
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 5, &cycles));
        CHECK(cycles == 3 && machine.chip.cpu.registers[15] == RP2040_SRAM_BASE + 6);
        machine.chip.cpu.active_exception = 11;
        machine.chip.cpu.registers[4] = UINT32_C(0xfffffff9);
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 5, &cycles));
        CHECK(cycles == 3 && machine.chip.cpu.registers[15] == RP2040_SRAM_BASE + 6 &&
              machine.chip.cpu.active_exception == 11);
        machine.chip.cpu.active_exception = 0;
        /* BL with zero displacement costs three cycles and sets LR. */
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0xf0002201)) == RP2040_OK);
        CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 8, UINT32_C(0x0000f800)) == RP2040_OK);
        machine.chip.cpu.registers[15] = RP2040_SRAM_BASE;
        CHECK(rp2040_jit_try_cycle_block(&machine.chip, 6, &cycles));
        CHECK(cycles == 6 && machine.chip.cpu.registers[15] == RP2040_SRAM_BASE + 10 &&
              machine.chip.cpu.registers[14] == RP2040_SRAM_BASE + 11);
        rp2040_jit_destroy(&machine.chip);
    }
    {
        thumby_machine_time sample_time = { 0 };
        uint64_t elapsed = 0;
        unsigned twenty_us = 0, twenty_one_us = 0;
        for (unsigned i = 0; i < 48000; ++i) {
            uint32_t interval = thumby_machine_next_audio_sample_us(&sample_time);
            CHECK(interval == 20 || interval == 21);
            elapsed += interval;
            twenty_us += interval == 20;
            twenty_one_us += interval == 21;
        }
        CHECK(elapsed == 1000000 && twenty_us == 8000 && twenty_one_us == 40000);
        CHECK(sample_time.audio_sample_phase == 0);
    }
    CHECK(run_case(false, false, &single_cycles, &single_increments) == 0);
    CHECK(run_case(true, false, &dual_cycles, &dual_increments) == 0);
    CHECK(single_cycles == dual_cycles && single_increments == dual_increments);
    if (rp2040_jit_host_supported()) {
        uint64_t jit_cycles;
        uint32_t jit_increments;
        CHECK(run_case(false, true, &jit_cycles, &jit_increments) == 0);
        CHECK(jit_cycles == single_cycles && jit_increments == single_increments);
        CHECK(run_case(true, true, &jit_cycles, &jit_increments) == 0);
        CHECK(jit_cycles == dual_cycles && jit_increments == dual_increments);
    }
    CHECK(test_guest_clock_change() == 0);
    CHECK(test_audio_sample_scheduler_boundary() == 0);
    CHECK(test_alarm_across_guest_clock_change() == 0);
    CHECK(test_clock_change_during_stall() == 0);
    CHECK(test_core_instruction_timing() == 0);
    CHECK(test_core1_transition() == 0);
    CHECK(test_budgeted_cpu_cycles() == 0);
    CHECK(test_budgeted_replay(false) == 0);
    if (rp2040_jit_host_supported()) CHECK(test_budgeted_replay(true) == 0);
    return 0;
}
