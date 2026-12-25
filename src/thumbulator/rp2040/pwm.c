// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

#include <string.h>

void rp2040_pwm_reset(rp2040 *chip)
{
    unsigned i;
    memset(chip->peripherals.pwm, 0, sizeof(chip->peripherals.pwm));
    chip->peripherals.pwm_enabled = 0;
    for (i = 0; i < 8; ++i) {
        chip->peripherals.pwm[i].divider = 0x10;
        chip->peripherals.pwm[i].top = 0xffff;
        chip->peripherals.pwm[i].active_top = 0xffff;
        chip->peripherals.pwm[i].counter_known = true;
        chip->peripherals.pwm[i].counting_down = false;
    }
}

static void set_control(rp2040 *chip, unsigned index, uint32_t value)
{
    rp2040_pwm_slice *slice = &chip->peripherals.pwm[index];
    bool was_enabled = (slice->control & 1u) != 0;
    slice->control = value;
    chip->peripherals.pwm_enabled =
        (chip->peripherals.pwm_enabled & ~(1u << index)) | ((value & 1u) << index);
    if ((value & 1u) == 0 && was_enabled) slice->active_top = slice->top;
    if ((value & 1u) != 0 && (slice->divider >> 4) == 0)
        slice->counter_known = false;
    if ((value & 2u) == 0) slice->counting_down = false;
}

rp2040_status rp2040_advance_pwm(rp2040 *chip, uint64_t cycles)
{
    unsigned i;
    if (chip == NULL) return RP2040_INVALID_ARGUMENT;
    if ((chip->peripherals.reset_control & RP2040_RESET_PWM) != 0)
        return RP2040_OK;
    for (i = 0; i < 8; ++i) {
        rp2040_pwm_slice *slice = &chip->peripherals.pwm[i];
        uint64_t ticks, remainder, until_wrap;
        uint32_t divisor;
        if ((slice->control & 1u) == 0 || !slice->counter_known) continue;
        divisor = slice->divider >> 4;
        if (divisor == 0) {
            slice->counter_known = false;
            continue;
        }
        divisor = slice->divider;
        ticks = (cycles / divisor) * 16;
        remainder = (cycles % divisor) * 16 + slice->clock_remainder;
        ticks += remainder / divisor;
        slice->clock_remainder = (uint32_t)(remainder % divisor);
        if ((slice->control & 2u) != 0) {
            uint64_t period = (uint64_t)slice->active_top * 2u;
            uint64_t position = slice->counting_down ?
                                (uint64_t)slice->active_top + (uint64_t)slice->active_top - slice->counter :
                                (uint64_t)slice->counter;
            uint64_t next = position + ticks;
            if (period != 0) next %= period;
            if (next >= slice->active_top) {
                slice->counting_down = true;
                slice->counter = (uint32_t)(period - next);
            } else {
                slice->counting_down = false;
                slice->counter = (uint32_t)next;
            }
        } else {
            until_wrap = slice->counter <= slice->active_top ?
                         slice->active_top - slice->counter + 1u : 0x10000u - slice->counter;
            if (ticks >= until_wrap) {
                ticks -= until_wrap;
                slice->active_top = slice->top;
                slice->counter = (uint32_t)(ticks % (slice->active_top + 1u));
            } else {
                slice->counter += (uint32_t)ticks;
            }
        }
    }
    return RP2040_OK;
}

rp2040_status rp2040_pwm_read(rp2040 *chip, uint32_t address, uint32_t *value)
{
    uint32_t offset = address - RP2040_PWM_BASE;
    rp2040_pwm_slice *slice;
    if ((chip->peripherals.reset_control & RP2040_RESET_PWM) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    if (offset == 0xa0) {
        *value = chip->peripherals.pwm_enabled;
        return RP2040_OK;
    }
    slice = &chip->peripherals.pwm[offset / 0x14];
    switch (offset % 0x14) {
    case 0: *value = slice->control; break;
    case 4: *value = slice->divider; break;
    case 8:
        if (!slice->counter_known)
            return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
        *value = slice->counter;
        break;
    case 12: *value = slice->compare; break;
    default: *value = slice->top; break;
    }
    return RP2040_OK;
}

rp2040_status rp2040_pwm_write(rp2040 *chip, uint32_t address, uint32_t value)
{
    uint32_t offset = address & 0xfffu;
    uint32_t next, mask;
    uint32_t *reg;
    rp2040_pwm_slice *slice;
    unsigned i;
    if ((chip->peripherals.reset_control & RP2040_RESET_PWM) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    if (offset == 0xa0) {
        next = rp2040_atomic_write_value(chip->peripherals.pwm_enabled, value, address) & 0xffu;
        for (i = 0; i < 8; ++i) {
            set_control(chip, i,
                        (chip->peripherals.pwm[i].control & ~1u) | ((next >> i) & 1u));
        }
        return RP2040_OK;
    }
    slice = &chip->peripherals.pwm[offset / 0x14];
    switch (offset % 0x14) {
    case 0: reg = &slice->control; mask = 0xff; break;
    case 4: reg = &slice->divider; mask = 0xfff; break;
    case 8: reg = &slice->counter; mask = 0xffff; break;
    case 12: reg = &slice->compare; mask = UINT32_MAX; break;
    default: reg = &slice->top; mask = 0xffff; break;
    }
    if (reg == &slice->counter && !slice->counter_known && (address & 0x3000u) != 0)
        return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
    next = rp2040_atomic_write_value(*reg, value, address) & mask;
    if (reg == &slice->control && (next & ~UINT32_C(0x4f)) != 0)
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    if (reg == &slice->control) {
        set_control(chip, offset / 0x14, next);
    } else {
        *reg = next;
        if (reg == &slice->divider) {
            slice->clock_remainder = 0;
            if ((slice->control & 1u) != 0 && (next >> 4) == 0)
                slice->counter_known = false;
        } else if (reg == &slice->counter) {
            slice->counter_known = (slice->control & 1u) == 0 || (slice->divider >> 4) != 0;
        } else if (reg == &slice->top && (slice->control & 1u) == 0) {
            slice->active_top = next;
        }
    }
    return RP2040_OK;
}
