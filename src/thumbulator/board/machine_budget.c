// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "machine.h"
#include "machine_time_internal.h"
#include "rp2040_internal.h"
#include "jit.h"

/* Free-running PWM with no pending latch changes is associative across a
 * cycle batch. Other modes remain on the per-cycle path. */
static bool budget_pwm_safe(const rp2040_peripherals *p)
{
    if (!p->pwm_enabled) return true;
    for (unsigned i = 0; i < 8; ++i) {
        const rp2040_pwm_slice *slice;
        if (!(p->pwm_enabled & (1u << i))) continue;
        slice = &p->pwm[i];
        if ((slice->control & 0x32u) || !slice->counter_known ||
            slice->active_top != slice->top || slice->active_compare != slice->compare ||
            slice->counter > slice->active_top) return false;
    }
    return true;
}

/* No device or second core may observe an intermediate instruction. */
static bool budget_idle(const thumby_machine *machine)
{
    const rp2040 *chip = &machine->chip;
    const rp2040_peripherals *p = &chip->peripherals;
    uint32_t pc = chip->cpu.registers[15];
    bool direct = !(pc & 1u) && (pc < RP2040_BOOTROM_SIZE - 1 ||
                  (pc >= RP2040_SRAM_BASE && pc - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 2) ||
                  (pc >= RP2040_XIP_BASE && pc - RP2040_XIP_BASE <= RP2040_FLASH_SIZE - 2 &&
                   chip->flash.xip_read_ready && chip->flash.image != NULL));
    return direct && !rp2040_core1_running(chip) &&
           !chip->cpu.waiting_for_event && !chip->cpu.waiting_for_interrupt &&
           !(chip->cpu.interrupt_pending & chip->cpu.interrupt_enabled) &&
           !p->gpio_irq_active[0] && !rp2040_timer_active_irqs(chip) &&
           !rp2040_dma_active_irqs(chip, 0) && !rp2040_dma_active_irqs(chip, 1) &&
           !p->spi[0].tx_count && !p->ssi.tx_active && !p->ssi.tx_count && !p->ssi.rx_count &&
           !p->divider.cycles_remaining && !p->divider.dirty && budget_pwm_safe(p) && !p->dma_active &&
           (chip->rtc_defer || !chip->rtc_deferred_microseconds) &&
           (!p->rtc_active || !p->rtc_calendar_configured ||
            p->rtc_source_ticks < (uint64_t)p->rtc_clkdiv_m1 + 1u) &&
           (!machine->gpio_configured ||
            (p->gpio_inputs_configured && p->gpio_input_levels == machine->gpio_levels));
}

static thumby_machine_status budget_fallback_one_microsecond(
    thumby_machine *machine, thumby_machine_time *time, uint16_t spi_input,
    uint64_t *cycles, uint64_t *revision, uint64_t *quantum, bool *clock_cached)
{
    uint64_t remaining = 1;
    *cycles = 0;
    while (remaining) {
        uint64_t elapsed;
        thumby_machine_status status = thumby_machine_step_time_cached(
            machine, time, spi_input, &elapsed, revision, quantum, clock_cached);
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

thumby_machine_status thumby_machine_run_for_us_budgeted(thumby_machine *machine,
                                                         thumby_machine_time *time,
                                                         uint64_t microseconds, uint16_t spi_input,
                                                         uint64_t *cycles)
{
    uint64_t remaining, cached_revision = 0, quantum = 0;
    bool clock_cached = false;
    if (!machine || !machine->initialized || !time || !cycles) return THUMBY_MACHINE_INVALID_ARGUMENT;
    *cycles = 0;
    if (time->ahead_microseconds >= microseconds) {
        time->ahead_microseconds -= microseconds;
        return THUMBY_MACHINE_OK;
    }
    remaining = microseconds - time->ahead_microseconds;
    time->ahead_microseconds = 0;
    while (remaining) {
        /* Keep the interval bounded even when there is no timer deadline. */
        uint64_t budget = 256, ticks, consumed = 0;
        if (time->ahead_microseconds) {
            uint64_t ahead = time->ahead_microseconds < remaining ? time->ahead_microseconds : remaining;
            time->ahead_microseconds -= ahead;
            remaining -= ahead;
            continue;
        }
        if (!budget_idle(machine)) goto fallback;
        if (!clock_cached || cached_revision != machine->chip.clock_revision) {
            uint64_t hz = rp2040_clock_frequency_hz(&machine->chip, RP2040_CLOCK_SYS);
            if (!hz || hz > UINT32_MAX) goto fallback;
            quantum = (UINT64_C(1000000) << 32) / hz;
            cached_revision = machine->chip.clock_revision;
            clock_cached = true;
        }
        if (!quantum || quantum >= (UINT64_C(1) << 32)) goto fallback;
        if (remaining <= 256) {
            uint64_t available = ((remaining << 32) - 1u - time->fractional.fraction) / quantum;
            if (budget > available) budget = available;
        }
        if (!budget) goto fallback;
        ticks = ((uint64_t)time->fractional.fraction + budget * quantum) >> 32;
        if (rp2040_timer_alarm_near(&machine->chip, ticks) ||
            (machine->chip.rtc_defer && machine->chip.rtc_deferred_microseconds >= UINT64_C(1000000) - ticks))
            goto fallback;
        {
            unsigned stall = 0;
            rp2040_status status = RP2040_OK;
            if (time->core_stall[0]) {
                consumed = time->core_stall[0] < budget ? time->core_stall[0] : budget;
                time->core_stall[0] -= (uint8_t)consumed;
            }
            if (consumed < budget) {
                uint64_t executed = 0;
                size_t jit_cycles = 0;
                if (rp2040_jit_try_cycle_block(&machine->chip,
                                               (size_t)(budget - consumed), &jit_cycles))
                    executed = jit_cycles;
                else
                    status = rp2040_step_budgeted(&machine->chip, (size_t)(budget - consumed), &executed, &stall);
                consumed += executed;
                if (executed) {
                    time->core_stall[0] = (uint8_t)stall;
                    machine->fault_core = 0;
                    machine->cpu_status = RP2040_OK;
                    machine->core0_waiting = false;
                }
            }
            if (status != RP2040_OK) {
                machine->fault_core = 0;
                machine->cpu_status = status;
                return THUMBY_MACHINE_CPU_ERROR;
            }
        }
        if (!consumed) {
            uint64_t elapsed;
            thumby_machine_status status = thumby_machine_step_time(machine, time, spi_input, &elapsed);
            if (status != THUMBY_MACHINE_OK) return status;
            ++*cycles;
            if (elapsed >= remaining) {
                time->ahead_microseconds = elapsed - remaining;
                remaining = 0;
            } else remaining -= elapsed;
            continue;
        }
        {
            uint64_t fraction = (uint64_t)time->fractional.fraction + consumed * quantum;
            thumby_machine_timing clocks = { consumed, consumed, fraction >> 32 };
            thumby_machine_status status;
            time->fractional.fraction = (uint32_t)fraction;
            time->core_stall[1] = 0;
            machine->display_status = THUMBY_DISPLAY_OK;
            if (clocks.timer_microseconds || machine->chip.peripherals.pwm_enabled) {
                status = thumby_machine_advance_clocks(machine, &clocks);
                if (status != THUMBY_MACHINE_OK) return status;
            } else machine->clock_status = RP2040_OK;
            *cycles += consumed;
            remaining -= clocks.timer_microseconds;
        }
        continue;
    fallback:
        {
            uint64_t used;
            thumby_machine_status status = budget_fallback_one_microsecond(
                machine, time, spi_input, &used, &cached_revision, &quantum, &clock_cached);
            *cycles += used;
            if (status != THUMBY_MACHINE_OK) return status;
            --remaining;
        }
    }
    return THUMBY_MACHINE_OK;
}
