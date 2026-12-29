// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "machine.h"
#include "rp2040_internal.h"

static void thumby_machine_refresh_clock_cache(thumby_machine *machine)
{
    unsigned i;
    if (machine->clock_cache_valid &&
        machine->clock_cache_revision == machine->chip.clock_revision)
        return;
    machine->clock_cycles_per_step =
        rp2040_clock_cycles_per_step(&machine->chip, RP2040_CLOCK_SYS);
    for (i = 0; i < 2; ++i) {
        machine->clock_cache_ctrl[i] = machine->chip.peripherals.clock_ctrl[i];
        machine->clock_cache_div[i] = machine->chip.peripherals.clock_div[i];
        machine->clock_cache_selected[i] = machine->chip.peripherals.clock_selected[i];
        machine->clock_cache_selected_configured[i] =
            machine->chip.peripherals.clock_selected_configured[i];
    }
    machine->clock_cache_valid = true;
    machine->clock_cache_revision = machine->chip.clock_revision;
}

thumby_machine_status thumby_machine_init(thumby_machine *machine,
                                         const uint8_t *bootrom, size_t bootrom_size,
                                         const uint8_t *flash, size_t flash_size)
{
    if (machine == NULL) return THUMBY_MACHINE_INVALID_ARGUMENT;
    machine->initialized = false;
    if (bootrom == NULL || bootrom_size != RP2040_BOOTROM_SIZE || flash == NULL || flash_size != RP2040_FLASH_SIZE)
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    machine->display_status = THUMBY_DISPLAY_OK;
    machine->clock_status = RP2040_OK;
    machine->gpio_configured = false;
    machine->core1_pending = false;
    machine->core0_waiting = false;
    machine->fault_core = 0;
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
    machine->performance = (thumby_machine_performance){ 0 };
#endif
    machine->clock_cycles_per_step = 0;
    machine->clock_cache_valid = false;
    machine->clock_cache_revision = 0;
    machine->cpu_status = rp2040_init(&machine->chip, bootrom, bootrom_size);
    if (machine->cpu_status != RP2040_OK) return THUMBY_MACHINE_CPU_ERROR;
    machine->cpu_status = rp2040_attach_flash(&machine->chip, flash, flash_size);
    if (machine->cpu_status != RP2040_OK) return THUMBY_MACHINE_CPU_ERROR;
    machine->display_status = thumby_display_init(&machine->display);
    if (machine->display_status != THUMBY_DISPLAY_OK) return THUMBY_MACHINE_DISPLAY_ERROR;
    machine->initialized = true;
    if (thumby_machine_configure_board(machine) != THUMBY_MACHINE_OK) {
        machine->initialized = false;
        return THUMBY_MACHINE_CPU_ERROR;
    }
    return THUMBY_MACHINE_OK;
}

thumby_machine_status thumby_machine_set_buttons(thumby_machine *machine, uint32_t buttons,
                                                uint32_t other_gpio_levels)
{
    uint32_t levels;
    if (machine == NULL || !machine->initialized ||
        !thumby_button_gpio_levels(buttons, other_gpio_levels, &levels))
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    machine->cpu_status = rp2040_set_gpio_inputs(&machine->chip, levels);
    if (machine->cpu_status != RP2040_OK) return THUMBY_MACHINE_CPU_ERROR;
    machine->gpio_levels = levels;
    machine->gpio_configured = true;
    return THUMBY_MACHINE_OK;
}

#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
void thumby_machine_reset_performance(thumby_machine *machine)
{
    if (machine != NULL) machine->performance = (thumby_machine_performance){ 0 };
}

thumby_machine_performance thumby_machine_get_performance(const thumby_machine *machine)
{
    return machine != NULL ? machine->performance : (thumby_machine_performance){ 0 };
}
#endif

thumby_machine_status thumby_machine_configure_board(thumby_machine *machine)
{
    if (machine == NULL || !machine->initialized)
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    if (rp2040_set_experimental_multicore(&machine->chip, true) != RP2040_OK)
        return THUMBY_MACHINE_CPU_ERROR;
    if (rp2040_write32(&machine->chip, RP2040_PSM_BASE + 0x2004,
                       0x10000u) != RP2040_OK)
        return THUMBY_MACHINE_CPU_ERROR;
    if (rp2040_set_qspi_inputs(&machine->chip, 0x3e) != RP2040_OK)
        return THUMBY_MACHINE_CPU_ERROR;
    return THUMBY_MACHINE_OK;
}

thumby_machine_status thumby_machine_configure_pinned_editor(thumby_machine *machine)
{
    if (machine == NULL || !machine->initialized)
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    if (thumby_machine_configure_board(machine) != THUMBY_MACHINE_OK)
        return THUMBY_MACHINE_CPU_ERROR;
    if (machine->chip.flash.writable_image == NULL ||
        rp2040_set_experimental_editor_flash_program(&machine->chip,
                                                     machine->chip.flash.writable_image,
                                                     RP2040_FLASH_SIZE) != RP2040_OK ||
        thumby_display_set_experimental_ssd1315_iref(&machine->display, true) != THUMBY_DISPLAY_OK ||
        thumby_display_set_experimental_short_multiplex(&machine->display, true) != THUMBY_DISPLAY_OK ||
        thumby_display_set_experimental_grayscale_nop(&machine->display, true) != THUMBY_DISPLAY_OK)
        return THUMBY_MACHINE_CPU_ERROR;
    return THUMBY_MACHINE_OK;
}


static inline thumby_machine_status step_initialized(thumby_machine *machine, uint16_t spi_input,
                                                     size_t limit, size_t *steps)
{
    bool waiting;
    /* SIO and pad changes invalidate the inputs. Otherwise the CPU already
     * re-pends active GPIO IRQs without scanning the pin configuration. */
    if (machine->gpio_configured &&
        (!machine->chip.peripherals.gpio_inputs_configured ||
         machine->chip.peripherals.gpio_input_levels != machine->gpio_levels)) {
        machine->cpu_status = rp2040_set_gpio_inputs(&machine->chip, machine->gpio_levels);
        if (machine->cpu_status != RP2040_OK) return THUMBY_MACHINE_CPU_ERROR;
    }
    if (!machine->core1_pending) {
        machine->fault_core = 0;
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
        ++machine->performance.cpu_steps;
#endif
        machine->cpu_status = rp2040_step_batch(&machine->chip, limit, steps);
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
        if (machine->cpu_status == RP2040_OK) {
            ++machine->performance.cpu_instructions;
            uint16_t opcode = machine->chip.fault_instruction;
            if ((opcode & 0xf800u) == 0xe000u ||
                (opcode & 0xf000u) == 0xd000u ||
                (opcode & 0xf800u) == 0xf000u)
                ++machine->performance.opcode_branch;
            else if ((opcode & 0xf800u) == 0x4800u ||
                     (opcode & 0xf800u) == 0x6800u ||
                     (opcode & 0xf800u) == 0x6000u ||
                     (opcode & 0xfe00u) == 0x5000u ||
                     (opcode & 0xfe00u) == 0x5800u ||
                     (opcode & 0xfe00u) == 0x5200u ||
                     (opcode & 0xfe00u) == 0x5a00u ||
                     (opcode & 0xfe00u) == 0x5400u ||
                     (opcode & 0xfe00u) == 0x5c00u ||
                     (opcode & 0xfe00u) == 0x5600u ||
                     (opcode & 0xf800u) == 0x7800u ||
                     (opcode & 0xf800u) == 0x7000u ||
                     (opcode & 0xf800u) == 0x9000u ||
                     (opcode & 0xf800u) == 0x9800u ||
                     (opcode & 0xf800u) == 0x8000u ||
                     (opcode & 0xf800u) == 0x8800u ||
                     (opcode & 0xf800u) == 0xc000u ||
                     (opcode & 0xf800u) == 0xc800u)
                ++machine->performance.opcode_memory;
            else if ((opcode & 0xfe00u) == 0x1800u ||
                     (opcode & 0xfe00u) == 0x1a00u ||
                     (opcode & 0xfe00u) == 0x1c00u ||
                     (opcode & 0xfe00u) == 0x1e00u ||
                     (opcode & 0xfe00u) == 0x2800u ||
                     (opcode & 0xfe00u) == 0x3000u ||
                     (opcode & 0xfe00u) == 0x3800u ||
                     (opcode & 0xf800u) == 0x2000u ||
                     (opcode & 0xf800u) == 0x2800u ||
                     (opcode & 0xf800u) == 0x3000u ||
                     (opcode & 0xf800u) == 0x3800u ||
                     (opcode & 0xf800u) == 0xa000u ||
                     (opcode & 0xf800u) == 0xa800u)
                ++machine->performance.opcode_arithmetic;
            else if ((opcode & 0xf800u) == 0x0000u ||
                     (opcode & 0xf800u) == 0x0800u ||
                     (opcode & 0xf800u) == 0x1000u ||
                     (opcode & 0xffc0u) == 0x4080u ||
                     (opcode & 0xffc0u) == 0x40c0u ||
                     (opcode & 0xffc0u) == 0x4100u ||
                     (opcode & 0xffc0u) == 0x41c0u)
                ++machine->performance.opcode_shift;
            else if ((opcode & 0xffc0u) >= 0x4000u &&
                     (opcode & 0xffc0u) <= 0x43c0u)
                ++machine->performance.opcode_logic;
            else if ((opcode & 0xff00u) == 0xb000u ||
                     (opcode & 0xfe00u) == 0xb400u ||
                     (opcode & 0xfe00u) == 0xbc00u ||
                     (opcode & 0xff00u) == 0xbf00u ||
                     (opcode & 0xff00u) == 0xdf00u ||
                     (opcode & 0xff00u) == 0xf3bfu ||
                     (opcode & 0xfff0u) == 0xf380u ||
                     (opcode & 0xf800u) == 0xf000u)
                ++machine->performance.opcode_special;
            else
                ++machine->performance.opcode_unknown;
        }
#endif
        machine->core0_waiting = machine->cpu_status == RP2040_WAITING_EVENT;
        if (machine->cpu_status != RP2040_OK && !machine->core0_waiting) return THUMBY_MACHINE_CPU_ERROR;
        machine->core1_pending =
            machine->chip.experimental_multicore &&
            (machine->chip.peripherals.psm_force_off & 0x10000u) == 0;
    }
    if (machine->core1_pending) {
        machine->fault_core = 1;
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
        ++machine->performance.core1_steps;
#endif
        machine->cpu_status = rp2040_step_core1(&machine->chip);
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
        if (machine->cpu_status == RP2040_OK)
            ++machine->performance.core1_instructions;
#endif
        if (machine->cpu_status != RP2040_OK && machine->cpu_status != RP2040_WAITING_EVENT)
            return THUMBY_MACHINE_CPU_ERROR;
        machine->core1_pending = false;
        waiting = machine->core0_waiting && machine->cpu_status == RP2040_WAITING_EVENT;
    } else
        waiting = machine->core0_waiting;
 #ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
    if (waiting) ++machine->performance.waiting_steps;
#endif
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
    ++machine->performance.display_polls;
#endif
    if (machine->chip.peripherals.spi[0].tx_count == 0) {
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
        ++machine->performance.display_poll_idle;
#endif
        machine->display_status = THUMBY_DISPLAY_OK;
    } else {
        machine->display_status = thumby_display_poll(&machine->display, &machine->chip, spi_input);
        if (machine->display_status != THUMBY_DISPLAY_OK) return THUMBY_MACHINE_DISPLAY_ERROR;
    }
    return waiting ? THUMBY_MACHINE_WAITING : THUMBY_MACHINE_OK;
}

thumby_machine_status thumby_machine_step(thumby_machine *machine, uint16_t spi_input)
{
    if (machine == NULL || !machine->initialized) return THUMBY_MACHINE_INVALID_ARGUMENT;
    size_t steps;
    return step_initialized(machine, spi_input, 1, &steps);
}

thumby_machine_status thumby_machine_advance_clocks(thumby_machine *machine,
                                                    const thumby_machine_timing *timing)
{
    if (machine == NULL || !machine->initialized || timing == NULL) return THUMBY_MACHINE_INVALID_ARGUMENT;
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
    ++machine->performance.clock_advances;
#endif
    rp2040_ssi_state *ssi = &machine->chip.peripherals.ssi;
    if (ssi->tx_active || ssi->tx_count != 0 || ssi->rx_count != 0) {
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
        ++machine->performance.ssi_advances;
#endif
        machine->clock_status = rp2040_advance_ssi(&machine->chip, timing->ssi_cycles);
        if (machine->clock_status != RP2040_OK) return THUMBY_MACHINE_CLOCK_ERROR;
    }
    if (machine->chip.peripherals.divider.cycles_remaining != 0 ||
        machine->chip.peripherals.divider.dirty ||
        (machine->chip.experimental_multicore &&
         (machine->chip.peripherals.psm_force_off & 0x10000u) == 0 &&
         (machine->chip.core1_divider.cycles_remaining != 0 ||
          machine->chip.core1_divider.dirty))) {
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
        ++machine->performance.divider_advances;
#endif
        machine->clock_status = rp2040_advance_divider(&machine->chip, timing->system_cycles);
        if (machine->clock_status != RP2040_OK) return THUMBY_MACHINE_CLOCK_ERROR;
    }
    if (machine->chip.peripherals.pwm_enabled != 0) {
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
        ++machine->performance.pwm_advances;
        ++machine->performance.pwm_samples;
#endif
        machine->clock_status = rp2040_advance_pwm(&machine->chip, timing->system_cycles);
        if (machine->clock_status != RP2040_OK) return THUMBY_MACHINE_CLOCK_ERROR;
    }
    if (timing->timer_microseconds != 0 || rp2040_timer_active_irqs(&machine->chip) != 0 ||
        (!machine->chip.rtc_defer && machine->chip.rtc_deferred_microseconds != 0) ||
        (machine->chip.rtc_defer && machine->chip.rtc_deferred_microseconds >= UINT64_C(1000000))) {
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
        ++machine->performance.timer_advances;
#endif
        machine->clock_status = rp2040_advance_time(&machine->chip, timing->timer_microseconds);
        if (machine->clock_status != RP2040_OK) return THUMBY_MACHINE_CLOCK_ERROR;
    } else {
        machine->clock_status = RP2040_OK;
    }
    if (machine->chip.peripherals.dma_active != 0) {
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
        ++machine->performance.dma_advances;
#endif
        machine->clock_status = rp2040_dma_advance_spi_approx(&machine->chip, timing->system_cycles);
        if (machine->clock_status != RP2040_OK) return THUMBY_MACHINE_CLOCK_ERROR;
    }
    return machine->clock_status == RP2040_OK ? THUMBY_MACHINE_OK : THUMBY_MACHINE_CLOCK_ERROR;
}

thumby_machine_status thumby_machine_advance(thumby_machine *machine, const thumby_machine_timing *timing)
{
    thumby_machine_timing scaled;
    uint64_t factor;
    if (machine == NULL || !machine->initialized || timing == NULL) return THUMBY_MACHINE_INVALID_ARGUMENT;
    thumby_machine_refresh_clock_cache(machine);
    factor = machine->clock_cycles_per_step;
    scaled.ssi_cycles = timing->ssi_cycles * factor;
    scaled.system_cycles = timing->system_cycles * factor;
    scaled.timer_microseconds = timing->timer_microseconds * factor;
    if (scaled.ssi_cycles == 0) scaled.ssi_cycles = timing->ssi_cycles;
    if (scaled.system_cycles == 0) scaled.system_cycles = timing->system_cycles;
    if (scaled.timer_microseconds == 0) scaled.timer_microseconds = timing->timer_microseconds;
    return thumby_machine_advance_clocks(machine, &scaled);
}

static thumby_machine_status advance_batch(thumby_machine *machine,
                                           const thumby_machine_timing *timing, size_t steps)
{
    const thumby_machine_timing batch = {
        timing->ssi_cycles * steps,
        timing->system_cycles * steps,
        timing->timer_microseconds * steps
    };
    return thumby_machine_advance(machine, &batch);
}

static inline bool peripherals_busy(const rp2040 *chip)
{
    const rp2040_peripherals *p = &chip->peripherals;
    return p->ssi.tx_active || p->ssi.tx_count || p->ssi.rx_count ||
           p->divider.cycles_remaining || p->divider.dirty ||
           p->pwm_enabled || p->dma_active ||
           (rp2040_core1_running(chip) &&
            (chip->core1_divider.cycles_remaining || chip->core1_divider.dirty));
}

thumby_machine_status thumby_machine_run(thumby_machine *machine, size_t budget,
                                         uint16_t spi_input, const thumby_machine_timing *timing,
                                         size_t *completed)
{
    size_t i;
    size_t pending_steps = 0;
    thumby_machine_status result = THUMBY_MACHINE_OK;
    bool defer_rtc;
    enum { THUMBY_CLOCK_BATCH_STEPS = 64 };
    if (machine == NULL || !machine->initialized || timing == NULL || completed == NULL)
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    *completed = 0;
    /* External handlers can inspect chip state while the machine is running. */
    defer_rtc = !machine->chip.rtc_defer && !machine->chip.reserved_read &&
                !machine->chip.reserved_write;
    if (defer_rtc) machine->chip.rtc_defer = true;
    for (i = 0; i < budget; ++i) {
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
        ++machine->performance.retro_run_cpu_steps;
#endif
        size_t steps = 1, limit = 1;
#ifndef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
        /* Diagnostic builds count individual opcodes. The normal build can
         * stay in the CPU until a side effect or the next batch boundary. */
        const rp2040 *chip = &machine->chip;
        const rp2040_peripherals *p = &chip->peripherals;
        if (!machine->core1_pending && !rp2040_core1_running(chip) &&
            !p->spi[0].tx_count && !peripherals_busy(chip)) {
            limit = THUMBY_CLOCK_BATCH_STEPS - pending_steps;
            if (limit > budget - i) limit = budget - i;
            if (p->timer_armed && limit > 1) {
                thumby_machine_refresh_clock_cache(machine);
                uint64_t scale = machine->clock_cycles_per_step;
                if (!scale) scale = 1;
                uint64_t ticks = timing->timer_microseconds * (pending_steps + limit) * scale;
                if (rp2040_timer_alarm_near(chip, ticks)) limit = 1;
            }
        }
#endif
        thumby_machine_status status = step_initialized(machine, spi_input, limit, &steps);
        i += steps - 1;
        if (status == THUMBY_MACHINE_OK ||
            (status == THUMBY_MACHINE_DISPLAY_ERROR &&
             !(machine->core0_waiting && machine->cpu_status == RP2040_WAITING_EVENT))) *completed += steps;
        if (status != THUMBY_MACHINE_OK) { result = status; goto finish; }
        {
            /* A multi-instruction run already proved the entire interval idle. */
            bool clock_work_active = machine->chip.peripherals.rtc_active ||
                                     (steps == 1 && peripherals_busy(&machine->chip));
            if (steps == 1 && machine->chip.peripherals.timer_armed != 0) {
                thumby_machine_refresh_clock_cache(machine);
                uint64_t timer_ticks =
                    pending_steps * timing->timer_microseconds +
                    timing->timer_microseconds * machine->clock_cycles_per_step;
                clock_work_active |= rp2040_timer_alarm_near(&machine->chip, timer_ticks);
            }
            if (clock_work_active) {
                if (pending_steps != 0) {
                    status = advance_batch(machine, timing, pending_steps);
                    if (status != THUMBY_MACHINE_OK) { result = status; goto finish; }
                    pending_steps = 0;
                }
                /* Register-only runs cannot observe the RTC between steps.
                 * Advance its fractional clock by the full elapsed interval. */
                status = steps == 1 ? thumby_machine_advance(machine, timing) :
                                      advance_batch(machine, timing, steps);
                if (status != THUMBY_MACHINE_OK) { result = status; goto finish; }
            } else {
                pending_steps += steps;
                if (pending_steps >= THUMBY_CLOCK_BATCH_STEPS) {
                    status = advance_batch(machine, timing, pending_steps);
                    if (status != THUMBY_MACHINE_OK) { result = status; goto finish; }
                    pending_steps = 0;
                }
            }
        }
    }
    if (pending_steps != 0) {
        thumby_machine_status status = advance_batch(machine, timing, pending_steps);
        if (status != THUMBY_MACHINE_OK) { result = status; goto finish; }
    }
finish:
    if (defer_rtc) {
        rp2040_flush_deferred_rtc(&machine->chip);
        machine->chip.rtc_defer = false;
    }
    return result;
}
