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

/* Inlining keeps the reference loop fast when the one-clock fallback also uses it. */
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
static bool clocks_need_zero_time_advance(const rp2040 *chip)
{
    const rp2040_peripherals *p = &chip->peripherals;
    return p->ssi.tx_active || p->ssi.tx_count || p->ssi.rx_count ||
           p->divider.cycles_remaining || p->divider.dirty || p->pwm_enabled || p->dma_active ||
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

thumby_machine_status thumby_machine_run_for_us(thumby_machine *machine,
                                                thumby_machine_time *time,
                                                uint64_t microseconds, uint16_t spi_input,
                                                uint64_t *cycles)
{
    uint64_t remaining, cached_revision = 0, microseconds_per_cycle = 0;
    bool clock_cached = false;
    if (machine == NULL || !machine->initialized || time == NULL || cycles == NULL)
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    *cycles = 0;
    if (time->ahead_microseconds >= microseconds) {
        time->ahead_microseconds -= microseconds;
        return THUMBY_MACHINE_OK;
    }
    remaining = microseconds - time->ahead_microseconds;
    time->ahead_microseconds = 0;
    while (remaining != 0) {
        uint64_t elapsed;
        thumby_machine_status status;
        if (!clock_cached || cached_revision != machine->chip.clock_revision) {
            uint64_t hz = rp2040_clock_frequency_hz(&machine->chip, RP2040_CLOCK_SYS);
            if (hz == 0 || hz > UINT32_MAX) {
                machine->clock_status = RP2040_INPUT_UNAVAILABLE;
                return THUMBY_MACHINE_CLOCK_ERROR;
            }
            microseconds_per_cycle = (UINT64_C(1000000) << 32) / hz;
            cached_revision = machine->chip.clock_revision;
            clock_cached = true;
        }
        status = advance_one_clock(machine, time, spi_input, microseconds_per_cycle, &elapsed);
        if (status != THUMBY_MACHINE_OK) return status;
        ++*cycles;
        if (elapsed >= remaining) {
            time->ahead_microseconds = elapsed - remaining;
            remaining = 0;
        } else {
            remaining -= elapsed;
        }
    }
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
