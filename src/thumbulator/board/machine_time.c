// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "machine_time_internal.h"
#include "rp2040_internal.h"
#include "cpu_timing.h"

#include <stddef.h>

uint32_t thumby_machine_next_audio_sample_us(thumby_machine_time *time)
{
    uint32_t interval;
    if (time == NULL) return 0;
    time->audio_sample_phase += 1000000u;
    interval = time->audio_sample_phase / 48000u;
    time->audio_sample_phase %= 48000u;
    return interval;
}

/* A missing direct instruction view falls back to the one-cycle model. */
static bool read_opcode(const rp2040 *chip, uint32_t pc, uint16_t *opcode)
{
    const uint8_t *bytes;
    if (pc < RP2040_BOOTROM_SIZE - 1) bytes = &chip->bootrom[pc];
    else if (pc >= RP2040_SRAM_BASE && pc - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 2)
        bytes = &chip->sram[pc - RP2040_SRAM_BASE];
    else if (pc >= RP2040_XIP_BASE && pc - RP2040_XIP_BASE <= RP2040_FLASH_SIZE - 2 &&
             chip->flash.image != NULL && chip->flash.xip_read_ready)
        bytes = &chip->flash.image[pc - RP2040_XIP_BASE];
    else return false;
    *opcode = (uint16_t)(bytes[0] | (uint16_t)bytes[1] << 8);
    return true;
}

/* Inlining keeps the budget scheduler's one-clock fallback compact. */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((always_inline))
#endif
static inline thumby_machine_status step_clock(thumby_machine *machine,
                                         thumby_machine_time *time, uint16_t spi_input)
{
    rp2040 *chip = &machine->chip;
    if (machine->gpio_configured &&
        (!chip->peripherals.gpio_inputs_configured || chip->peripherals.gpio_input_levels != machine->gpio_levels)) {
        machine->cpu_status = rp2040_set_gpio_inputs(chip, machine->gpio_levels);
        if (machine->cpu_status != RP2040_OK) return THUMBY_MACHINE_CPU_ERROR;
    }
    if (time->core_stall[0] != 0) {
        --time->core_stall[0];
    } else {
        unsigned cost = 1;
        unsigned active_exception = chip->cpu.active_exception;
        machine->fault_core = 0;
        machine->cpu_status = rp2040_step_timed(chip, &cost);
        if (machine->cpu_status != RP2040_OK && machine->cpu_status != RP2040_WAITING_EVENT)
            return THUMBY_MACHINE_CPU_ERROR;
        machine->core0_waiting = machine->cpu_status == RP2040_WAITING_EVENT;
        if (machine->cpu_status == RP2040_OK && chip->cpu.active_exception == active_exception)
            time->core_stall[0] = (uint8_t)(cost - 1);
    }
    /* Core 0 can start or stop core 1 on this very clock. */
    if (!rp2040_core1_running(chip)) {
        time->core_stall[1] = 0;
    } else if (time->core_stall[1] != 0) {
        --time->core_stall[1];
    } else {
        uint16_t opcode;
        unsigned cost = read_opcode(chip, chip->core1.registers[15], &opcode) ?
                        rp2040_instruction_cycles(opcode, &chip->core1) : 1;
        unsigned active_exception = chip->core1.active_exception;
        machine->fault_core = 1;
        machine->cpu_status = rp2040_step_core1(chip);
        if (machine->cpu_status != RP2040_OK && machine->cpu_status != RP2040_WAITING_EVENT)
            return THUMBY_MACHINE_CPU_ERROR;
        if (machine->cpu_status == RP2040_OK && chip->core1.active_exception == active_exception)
            time->core_stall[1] = (uint8_t)(cost - 1);
    }
    if (chip->peripherals.spi[0].tx_count != 0) {
        machine->display_status = thumby_display_poll(&machine->display, chip, spi_input);
        if (machine->display_status != THUMBY_DISPLAY_OK) return THUMBY_MACHINE_DISPLAY_ERROR;
    } else {
        machine->display_status = THUMBY_DISPLAY_OK;
    }
    return THUMBY_MACHINE_OK;
}

/* With no whole microsecond elapsed, only active cycle-driven peripherals,
 * timer IRQ repending, or deferred RTC flushing can change clock state. */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((always_inline))
#endif
static inline bool clocks_need_zero_time_advance(const rp2040 *chip)
{
    const rp2040_peripherals *p = &chip->peripherals;
    unsigned active = (unsigned)p->ssi.tx_active | (unsigned)(p->ssi.tx_count != 0) |
                      (unsigned)(p->ssi.rx_count != 0) |
                      (unsigned)(p->divider.cycles_remaining != 0) |
                      (unsigned)p->divider.dirty | (unsigned)(p->pwm_enabled != 0) |
                      (unsigned)(p->dma_active != 0);
    return active != 0 ||
           (rp2040_core1_running(chip) &&
            (chip->core1_divider.cycles_remaining || chip->core1_divider.dirty)) ||
           rp2040_timer_active_irqs(chip) != 0 ||
           (!chip->rtc_defer && chip->rtc_deferred_microseconds != 0) ||
           (chip->rtc_defer && chip->rtc_deferred_microseconds >= UINT64_C(1000000));
}

#if defined(__GNUC__) || defined(__clang__)
__attribute__((always_inline))
#endif
static inline thumby_machine_status advance_one_clock(thumby_machine *machine, thumby_machine_time *time,
                                                       uint16_t spi_input, uint64_t quantum, uint64_t *elapsed)
{
    uint64_t fraction;
    thumby_machine_timing clocks = { 1, 1, 0 };
    thumby_machine_status status = step_clock(machine, time, spi_input);
    if (status != THUMBY_MACHINE_OK) return status;
    fraction = (uint64_t)time->fractional.fraction + (uint32_t)quantum;
    clocks.timer_microseconds = (quantum >> 32) + (fraction >> 32);
    time->fractional.fraction = (uint32_t)fraction;
    if (clocks.timer_microseconds || clocks_need_zero_time_advance(&machine->chip)) {
        status = thumby_machine_advance_clocks(machine, &clocks);
        if (status != THUMBY_MACHINE_OK) return status;
    } else machine->clock_status = RP2040_OK;
    *elapsed = clocks.timer_microseconds;
    return THUMBY_MACHINE_OK;
}

thumby_machine_status thumby_machine_step_time(thumby_machine *machine, thumby_machine_time *time,
                                               uint16_t spi_input, uint64_t *elapsed)
{
    uint64_t hz;
    if (!machine || !machine->initialized || !time || !elapsed) return THUMBY_MACHINE_INVALID_ARGUMENT;
    hz = rp2040_clock_frequency_hz(&machine->chip, RP2040_CLOCK_SYS);
    if (!hz || hz > UINT32_MAX) {
        machine->clock_status = RP2040_INPUT_UNAVAILABLE;
        return THUMBY_MACHINE_CLOCK_ERROR;
    }
    return advance_one_clock(machine, time, spi_input, (UINT64_C(1000000) << 32) / hz, elapsed);
}

thumby_machine_status thumby_machine_step_time_cached(thumby_machine *machine, thumby_machine_time *time,
                                                      uint16_t spi_input, uint64_t *elapsed,
                                                      uint64_t *revision, uint64_t *quantum, bool *valid)
{
    if (!machine || !machine->initialized || !time || !elapsed || !revision || !quantum || !valid)
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    /* The current clock uses the pre-instruction frequency. A guest write
     * changes the revision during that clock and is observed on the next. */
    if (!*valid || *revision != machine->chip.clock_revision) {
        uint64_t hz = rp2040_clock_frequency_hz(&machine->chip, RP2040_CLOCK_SYS);
        if (!hz || hz > UINT32_MAX) {
            *valid = false;
            machine->clock_status = RP2040_INPUT_UNAVAILABLE;
            return THUMBY_MACHINE_CLOCK_ERROR;
        }
        *quantum = (UINT64_C(1000000) << 32) / hz;
        *revision = machine->chip.clock_revision;
        *valid = true;
    }
    return advance_one_clock(machine, time, spi_input, *quantum, elapsed);
}
