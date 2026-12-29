// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "machine.h"
#include "clock_time.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static int test_fractional_time(void)
{
    thumby_clock_time time = { 0 };
    uint64_t elapsed = 99, total = 0;
    CHECK(!thumby_clock_time_advance(NULL, 1, 48000000, &elapsed));
    CHECK(!thumby_clock_time_advance(&time, 1, 0, &elapsed));
    CHECK(!thumby_clock_time_advance(&time, 1, 48000000, NULL));
    CHECK(elapsed == 99 && time.fraction == 0);
    CHECK(thumby_clock_time_advance(&time, 24, 48000000, &elapsed));
    CHECK(elapsed == 0 && time.fraction == UINT32_C(0x80000000));
    CHECK(thumby_clock_time_advance(&time, 140, 280000000, &elapsed));
    CHECK(elapsed == 1 && time.fraction == 0);
    for (unsigned i = 0; i < 48000; ++i) {
        CHECK(thumby_clock_time_advance(&time, 1000, 48000000, &elapsed));
        total += elapsed;
    }
    CHECK(total >= 999999 && total <= 1000000);
    time.fraction = 123;
    elapsed = 99;
    CHECK(!thumby_clock_time_advance(&time, UINT64_MAX, 1, &elapsed));
    CHECK(time.fraction == 123 && elapsed == 99);
    return 0;
}

static int test_independent_clocks(thumby_machine *machine)
{
    rp2040 *chip = &machine->chip;
    thumby_machine_timing elapsed = { 0, 10, 2 };
    uint64_t before;
    CHECK(thumby_machine_advance_clocks(NULL, &elapsed) == THUMBY_MACHINE_INVALID_ARGUMENT);
    CHECK(thumby_machine_advance_clocks(machine, NULL) == THUMBY_MACHINE_INVALID_ARGUMENT);
    CHECK(rp2040_write32(chip, RP2040_RESETS_BASE + 0x3000,
                         RP2040_RESET_TIMER | RP2040_RESET_PWM) == RP2040_OK);
    {
        const thumby_machine_timing zero = { 0, 0, 0 };
        chip->peripherals.timer_interrupt_raw = 1;
        chip->peripherals.timer_interrupt_enable = 1;
        chip->cpu.interrupt_pending &= ~1u;
        CHECK(thumby_machine_advance_clocks(machine, &zero) == THUMBY_MACHINE_OK);
        CHECK((chip->cpu.interrupt_pending & 1u) != 0);
        chip->peripherals.timer_interrupt_raw = 0;
        chip->peripherals.timer_interrupt_enable = 0;
        chip->cpu.interrupt_pending &= ~1u;
        chip->rtc_defer = false;
        chip->rtc_deferred_microseconds = 1;
        CHECK(thumby_machine_advance_clocks(machine, &zero) == THUMBY_MACHINE_OK);
        CHECK(chip->rtc_deferred_microseconds == 0);
    }
    CHECK(rp2040_write32(chip, RP2040_PWM_BASE + 4, 0x10) == RP2040_OK);
    CHECK(rp2040_write32(chip, RP2040_PWM_BASE, 1) == RP2040_OK);
    before = chip->peripherals.timer_time;
    CHECK(thumby_machine_advance_clocks(machine, &elapsed) == THUMBY_MACHINE_OK);
    CHECK(chip->peripherals.timer_time == before + 2);
    CHECK(chip->peripherals.pwm[0].counter == 10);
    elapsed.system_cycles = 24;
    elapsed.timer_microseconds = 0;
    CHECK(thumby_machine_advance_clocks(machine, &elapsed) == THUMBY_MACHINE_OK);
    CHECK(chip->peripherals.timer_time == before + 2);
    CHECK(chip->peripherals.pwm[0].counter == 34);
    CHECK(rp2040_write32(chip, RP2040_PWM_BASE, 0) == RP2040_OK);
    return 0;
}

static int test_rtc_batch(thumby_machine *machine)
{
    const thumby_machine_timing timing = { 1, 2, 1 };
    rp2040 *chip = &machine->chip;
    size_t completed;
    CHECK(rp2040_write32(chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_RTC) == RP2040_OK);
    CHECK(rp2040_write32(chip, RP2040_RTC_BASE, 46874) == RP2040_OK);
    CHECK(rp2040_write32(chip, RP2040_RTC_BASE + 4, 0x00202401) == RP2040_OK);
    CHECK(rp2040_write32(chip, RP2040_RTC_BASE + 8, 0x01020304) == RP2040_OK);
    CHECK(rp2040_write32(chip, RP2040_RTC_BASE + 0x0c, 0x11) == RP2040_OK);
    CHECK(rp2040_advance_time(chip, 999990) == RP2040_OK);
    chip->cpu.registers[1] = RP2040_RTC_BASE + 0x1c;
    for (unsigned i = 0; i < 10; ++i) {
        chip->bootrom[0x100 + 2 * i] = 1;
        chip->bootrom[0x101 + 2 * i] = 0x30; /* ADDS r0, #1 */
    }
    chip->bootrom[0x114] = 0x0a;
    chip->bootrom[0x115] = 0x68; /* LDR r2, [r1] */
    CHECK(thumby_machine_run(machine, 11, 0, &timing, &completed) == THUMBY_MACHINE_OK);
    CHECK(completed == 11 && chip->cpu.registers[2] == 0x01020305);
    CHECK(chip->peripherals.rtc_source_ticks == 0 && chip->peripherals.rtc_source_remainder == 46875);
    CHECK(rp2040_write32(chip, RP2040_RTC_BASE + 0x0c, 0) == RP2040_OK);
    chip->cpu.registers[15] = 0x100;
    chip->cpu.registers[0] = 0;
    return 0;
}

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
    /* An armed alarm must interrupt a register-only loop before step 18. */
    const thumby_machine_timing timing = { 1, 2, 1 };
    size_t completed;
    chip->bootrom[0x100] = 1;
    chip->bootrom[0x101] = 0x30; /* ADDS r0, #1 */
    chip->bootrom[0x102] = 0xfd;
    chip->bootrom[0x103] = 0xe7; /* B 0x100 */
    CHECK(rp2040_write32(chip, RP2040_TIMER_BASE + 0x34, 3) == RP2040_OK);
    CHECK(rp2040_write32(chip, RP2040_TIMER_BASE + 0x10,
                         (uint32_t)chip->peripherals.timer_time + 17) == RP2040_OK);
    CHECK(rp2040_write32(chip, RP2040_TIMER_BASE + 0x38, 1) == RP2040_OK);
    CHECK(rp2040_write32(chip, RP2040_NVIC_ISER, 1) == RP2040_OK);
    CHECK(thumby_machine_run(machine, 64, 0, &timing, &completed) == THUMBY_MACHINE_CPU_ERROR);
    CHECK(machine->cpu_status == RP2040_UNSUPPORTED_EXCEPTION && completed == 17);
    CHECK(chip->cpu.registers[0] == 9);
    return 0;
}

int main(void)
{
    uint8_t rom[RP2040_BOOTROM_SIZE] = { 0 };
    static uint8_t flash[RP2040_FLASH_SIZE] = { 0 };
    static thumby_machine machine;
    const thumby_machine_timing timing = { 1, 1, 1 };
    CHECK(test_fractional_time() == 0);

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
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_PLL_SYS) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 8, 125) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 12, 0x62000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 4, 0) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_CLOCKS_BASE + 0x3c, 1) == RP2040_OK);
    CHECK(rp2040_clock_cycles_per_step(&machine.chip, RP2040_CLOCK_SYS) == 1);
    CHECK(thumby_machine_advance(&machine, &timing) == THUMBY_MACHINE_OK);
    CHECK(machine.clock_cache_valid && machine.clock_cache_revision ==
          machine.chip.clock_revision &&
          machine.clock_cycles_per_step == 1);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 8, 120) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 12, 0x65000) == RP2040_OK);
    CHECK(thumby_machine_advance(&machine, &timing) == THUMBY_MACHINE_OK);
    CHECK(machine.clock_cache_revision == machine.chip.clock_revision &&
          machine.clock_cycles_per_step == 0);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 8, 125) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PLL_SYS_BASE + 12, 0x62000) == RP2040_OK);
    CHECK(thumby_machine_advance(&machine, &timing) == THUMBY_MACHINE_OK);
    CHECK(test_independent_clocks(&machine) == 0);
    CHECK(test_rtc_batch(&machine) == 0);
    return test_alarm_deadline(&machine);
}
