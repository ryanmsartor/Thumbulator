// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

static void pend_timer_irqs(rp2040_cpu *cpu, uint32_t active)
{
    if (cpu->active_exception >= 16 && cpu->active_exception < 48)
        active &= ~(UINT32_C(1) << (cpu->active_exception - 16));
    rp2040_pend_interrupts(cpu, active);
}

void rp2040_timer_update_irq(rp2040 *chip)
{
    uint32_t active = rp2040_timer_active_irqs(chip);
    if (active == 0) return;
    pend_timer_irqs(&chip->cpu, active);
    if (rp2040_other_core_running(chip)) pend_timer_irqs(&chip->core1, active);
}

void rp2040_timer_refresh_deadline(rp2040 *chip)
{
    uint32_t start = (uint32_t)chip->peripherals.timer_time;
    uint64_t nearest = UINT64_C(1) << 32;
    unsigned i;
    chip->peripherals.timer_next_alarm = start;
    for (i = 0; i < 4; ++i) {
        uint32_t bit = 1u << i;
        uint64_t distance;
        if ((chip->peripherals.timer_armed & bit) == 0) continue;
        distance = (uint32_t)(chip->peripherals.timer_alarm[i] - start);
        if (distance == 0) distance = UINT64_C(1) << 32;
        if (distance < nearest) {
            nearest = distance;
            chip->peripherals.timer_next_alarm = chip->peripherals.timer_alarm[i];
        }
    }
}

void rp2040_timer_advance(rp2040 *chip, uint64_t ticks)
{
    uint32_t start = (uint32_t)chip->peripherals.timer_time;
    unsigned i;
    bool expires = rp2040_timer_alarm_near(chip, ticks);
    if (expires) {
        for (i = 0; i < 4; ++i) {
            uint32_t bit = 1u << i;
            uint64_t distance;
            if ((chip->peripherals.timer_armed & bit) == 0) continue;
            distance = (uint32_t)(chip->peripherals.timer_alarm[i] - start);
            if (distance == 0) distance = UINT64_C(1) << 32;
            if (ticks >= distance) {
                chip->peripherals.timer_armed &= ~bit;
                chip->peripherals.timer_interrupt_raw |= bit;
            }
        }
    }
    chip->peripherals.timer_time += ticks;
    if (expires) rp2040_timer_refresh_deadline(chip);
    rp2040_timer_update_irq(chip);
}

rp2040_status rp2040_timer_read(rp2040 *chip, uint32_t address, uint32_t *value)
{
    uint32_t offset = address - RP2040_TIMER_BASE;
    if ((chip->peripherals.reset_control & RP2040_RESET_TIMER) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    }
    if (offset >= 0x10 && offset <= 0x1c) {
        *value = chip->peripherals.timer_alarm[(offset - 0x10) / 4];
    } else if (offset == 0x20) {
        *value = chip->peripherals.timer_armed;
    } else if (offset == 0x34) {
        *value = chip->peripherals.timer_interrupt_raw;
    } else {
        *value = rp2040_timer_active_irqs(chip);
    }
    return RP2040_OK;
}

rp2040_status rp2040_timer_write(rp2040 *chip, uint32_t address, uint32_t value)
{
    uint32_t offset = address - RP2040_TIMER_BASE;
    if ((chip->peripherals.reset_control & RP2040_RESET_TIMER) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    }
    if (offset >= 0x10 && offset <= 0x1c) {
        unsigned alarm = (offset - 0x10) / 4;
        if (value == (uint32_t)chip->peripherals.timer_time) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        }
        chip->peripherals.timer_alarm[alarm] = value;
        chip->peripherals.timer_armed |= 1u << alarm;
        rp2040_timer_refresh_deadline(chip);
    } else if (offset == 0x20) {
        chip->peripherals.timer_armed &= ~(value & 15u);
        rp2040_timer_refresh_deadline(chip);
    } else {
        chip->peripherals.timer_interrupt_raw &= ~(value & 15u);
    }
    rp2040_timer_update_irq(chip);
    return RP2040_OK;
}
