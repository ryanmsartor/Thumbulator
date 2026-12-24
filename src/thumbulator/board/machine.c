// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "machine.h"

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
    machine->experimental_dma = false;
    machine->experimental_clock_mux = false;
    machine->core1_pending = false;
    machine->core0_waiting = false;
    machine->fault_core = 0;
    machine->cpu_status = rp2040_init(&machine->chip, bootrom, bootrom_size);
    if (machine->cpu_status != RP2040_OK) return THUMBY_MACHINE_CPU_ERROR;
    machine->cpu_status = rp2040_attach_flash(&machine->chip, flash, flash_size);
    if (machine->cpu_status != RP2040_OK) return THUMBY_MACHINE_CPU_ERROR;
    machine->display_status = thumby_display_init(&machine->display);
    if (machine->display_status != THUMBY_DISPLAY_OK) return THUMBY_MACHINE_DISPLAY_ERROR;
    machine->initialized = true;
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

thumby_machine_status thumby_machine_set_experimental_dma(thumby_machine *machine, bool enabled)
{
    if (machine == NULL || !machine->initialized) return THUMBY_MACHINE_INVALID_ARGUMENT;
    machine->experimental_dma = enabled;
    return THUMBY_MACHINE_OK;
}

thumby_machine_status thumby_machine_set_experimental_clock_mux(thumby_machine *machine, bool enabled)
{
    if (machine == NULL || !machine->initialized) return THUMBY_MACHINE_INVALID_ARGUMENT;
    machine->experimental_clock_mux = enabled;
    return THUMBY_MACHINE_OK;
}

thumby_machine_status thumby_machine_step(thumby_machine *machine, uint16_t spi_input)
{
    bool waiting;
    if (machine == NULL || !machine->initialized) return THUMBY_MACHINE_INVALID_ARGUMENT;
    if (machine->gpio_configured) {
        machine->cpu_status = rp2040_set_gpio_inputs(&machine->chip, machine->gpio_levels);
        if (machine->cpu_status != RP2040_OK) return THUMBY_MACHINE_CPU_ERROR;
    }
    if (!machine->core1_pending) {
        machine->fault_core = 0;
        machine->cpu_status = rp2040_step(&machine->chip);
        machine->core0_waiting = machine->cpu_status == RP2040_WAITING_EVENT;
        if (machine->cpu_status != RP2040_OK && !machine->core0_waiting) return THUMBY_MACHINE_CPU_ERROR;
        machine->core1_pending = machine->chip.experimental_multicore;
    }
    if (machine->core1_pending) {
        machine->fault_core = 1;
        machine->cpu_status = rp2040_step_core1(&machine->chip);
        if (machine->cpu_status != RP2040_OK && machine->cpu_status != RP2040_WAITING_EVENT)
            return THUMBY_MACHINE_CPU_ERROR;
        machine->core1_pending = false;
        waiting = machine->core0_waiting && machine->cpu_status == RP2040_WAITING_EVENT;
    } else
        waiting = machine->core0_waiting;
    machine->display_status = thumby_display_poll(&machine->display, &machine->chip, spi_input);
    if (machine->display_status != THUMBY_DISPLAY_OK) return THUMBY_MACHINE_DISPLAY_ERROR;
    return waiting ? THUMBY_MACHINE_WAITING : THUMBY_MACHINE_OK;
}

thumby_machine_status thumby_machine_advance(thumby_machine *machine, const thumby_machine_timing *timing)
{
    unsigned clock;
    if (machine == NULL || !machine->initialized || timing == NULL) return THUMBY_MACHINE_INVALID_ARGUMENT;
    machine->clock_status = rp2040_advance_ssi(&machine->chip, timing->ssi_cycles);
    if (machine->clock_status != RP2040_OK) return THUMBY_MACHINE_CLOCK_ERROR;
    machine->clock_status = rp2040_advance_divider(&machine->chip, timing->system_cycles);
    if (machine->clock_status != RP2040_OK) return THUMBY_MACHINE_CLOCK_ERROR;
    if (machine->chip.peripherals.pwm_enabled != 0) {
        machine->clock_status = rp2040_advance_pwm(&machine->chip, timing->system_cycles);
        if (machine->clock_status != RP2040_OK) return THUMBY_MACHINE_CLOCK_ERROR;
    }
    machine->clock_status = rp2040_advance_time(&machine->chip, timing->timer_microseconds);
    if (machine->clock_status != RP2040_OK) return THUMBY_MACHINE_CLOCK_ERROR;
    if (machine->experimental_dma) {
        machine->clock_status = rp2040_dma_advance_spi_approx(&machine->chip, timing->system_cycles);
        if (machine->clock_status != RP2040_OK) return THUMBY_MACHINE_CLOCK_ERROR;
    }
    if (machine->experimental_clock_mux && timing->system_cycles != 0) {
        for (clock = RP2040_CLOCK_REF; clock <= RP2040_CLOCK_SYS; ++clock) {
            uint32_t mask = clock == RP2040_CLOCK_REF ? 3u : 1u;
            uint32_t source = machine->chip.peripherals.clock_ctrl[clock] & mask;
            if (machine->chip.peripherals.clock_selected_configured[clock]) continue;
            if (clock == RP2040_CLOCK_REF && source == 3) {
                machine->clock_status = RP2040_UNSUPPORTED_PERIPHERAL;
                return THUMBY_MACHINE_CLOCK_ERROR;
            }
            machine->clock_status = rp2040_set_clock_selected(&machine->chip, (rp2040_clock)clock, 1u << source);
            if (machine->clock_status != RP2040_OK) return THUMBY_MACHINE_CLOCK_ERROR;
        }
    }
    return machine->clock_status == RP2040_OK ? THUMBY_MACHINE_OK : THUMBY_MACHINE_CLOCK_ERROR;
}

thumby_machine_status thumby_machine_run(thumby_machine *machine, size_t budget,
                                         uint16_t spi_input, const thumby_machine_timing *timing,
                                         size_t *completed)
{
    size_t i;
    if (machine == NULL || !machine->initialized || timing == NULL || completed == NULL)
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    *completed = 0;
    for (i = 0; i < budget; ++i) {
        thumby_machine_status status = thumby_machine_step(machine, spi_input);
        if (status == THUMBY_MACHINE_OK ||
            (status == THUMBY_MACHINE_DISPLAY_ERROR &&
             !(machine->core0_waiting && machine->cpu_status == RP2040_WAITING_EVENT))) ++*completed;
        if (status != THUMBY_MACHINE_OK) return status;
        status = thumby_machine_advance(machine, timing);
        if (status != THUMBY_MACHINE_OK) return status;
    }
    return THUMBY_MACHINE_OK;
}
