// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "machine.h"
#include "rp2040_internal.h"

#include <stddef.h>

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

static bool branch_condition(const rp2040_cpu *cpu, unsigned condition)
{
    bool result;
    switch (condition >> 1) {
    case 0: result = cpu->zero; break;
    case 1: result = cpu->carry; break;
    case 2: result = cpu->negative; break;
    case 3: result = cpu->overflow; break;
    case 4: result = cpu->carry && !cpu->zero; break;
    case 5: result = cpu->negative == cpu->overflow; break;
    case 6: result = !cpu->zero && cpu->negative == cpu->overflow; break;
    default: return false;
    }
    return (condition & 1u) ? !result : result;
}

static unsigned instruction_cycles(uint16_t opcode, const rp2040_cpu *cpu)
{
    unsigned count = 0;
    uint32_t address;
    /* Low-register arithmetic, shifts and moves all take one cycle. */
    if (opcode < 0x4400u) return 1;
    if ((opcode & 0xf800u) == 0xe000u) return 2;
    if ((opcode & 0xf000u) == 0xd000u && ((opcode >> 8) & 15u) < 14u)
        return branch_condition(cpu, (opcode >> 8) & 15u) ? 2 : 1;
    if ((opcode & 0xf800u) == 0xf000u) return 3; /* BL */
    if ((opcode & 0xff07u) == 0x4700u) return 2; /* BX / BLX */
    if (((opcode & 0xff00u) == 0x4400u || (opcode & 0xff00u) == 0x4600u) &&
        ((opcode & 7u) | ((opcode >> 4) & 8u)) == 15u) return 2;
    if ((opcode & 0xf000u) == 0xc000u || (opcode & 0xfe00u) == 0xb400u ||
        (opcode & 0xfe00u) == 0xbc00u) {
        unsigned registers = opcode & 0xffu;
        while (registers != 0) { registers &= registers - 1; ++count; }
        if ((opcode & 0xf000u) != 0xc000u && (opcode & 0x100u) != 0) ++count;
        return count + (((opcode & 0xff00u) == 0xbd00u) ? 3u : 1u);
    }
    if (opcode == 0xbf20u || opcode == 0xbf30u) return 2;
    if (opcode == 0xf3efu || opcode == 0xf3bfu || (opcode & 0xfff0u) == 0xf380u) return 3;
    if ((opcode & 0xf800u) == 0x4800u)
        address = ((cpu->registers[15] + 4u) & ~3u) + (opcode & 0xffu) * 4u;
    else if ((opcode & 0xf000u) == 0x5000u)
        address = cpu->registers[(opcode >> 3) & 7u] + cpu->registers[(opcode >> 6) & 7u];
    else if ((opcode & 0xe000u) == 0x6000u)
        address = cpu->registers[(opcode >> 3) & 7u] +
                  (((opcode >> 6) & 31u) << ((opcode & 0x1000u) ? 0 : 2));
    else if ((opcode & 0xf000u) == 0x8000u)
        address = cpu->registers[(opcode >> 3) & 7u] + (((opcode >> 6) & 31u) << 1);
    else if ((opcode & 0xf000u) == 0x9000u)
        address = cpu->registers[13] + ((opcode & 0xffu) << 2);
    else return 1;
    /* RP2040 SIO is on the single-cycle I/O port; other modeled accesses
     * use the zero-wait-state AHB timing. Bus contention is not modeled. */
    return address >= RP2040_SIO_BASE && address < RP2040_SIO_BASE + 0x1000u ? 1 : 2;
}

static thumby_machine_status step_clock(thumby_machine *machine,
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
        uint16_t opcode;
        unsigned cost = read_opcode(chip, chip->cpu.registers[15], &opcode) ?
                        instruction_cycles(opcode, &chip->cpu) : 1;
        unsigned active_exception = chip->cpu.active_exception;
        machine->fault_core = 0;
        machine->cpu_status = rp2040_step(chip);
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
                        instruction_cycles(opcode, &chip->core1) : 1;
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
        uint64_t elapsed, fraction;
        thumby_machine_status status;
        thumby_machine_timing clocks = { 1, 1, 0 };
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
        status = step_clock(machine, time, spi_input);
        if (status != THUMBY_MACHINE_OK) return status;
        fraction = (uint64_t)time->fractional.fraction + (uint32_t)microseconds_per_cycle;
        elapsed = (microseconds_per_cycle >> 32) + (fraction >> 32);
        time->fractional.fraction = (uint32_t)fraction;
        clocks.timer_microseconds = elapsed;
        if (elapsed != 0 || clocks_need_zero_time_advance(&machine->chip)) {
            status = thumby_machine_advance_clocks(machine, &clocks);
            if (status != THUMBY_MACHINE_OK) return status;
        } else {
            machine->clock_status = RP2040_OK;
        }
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
