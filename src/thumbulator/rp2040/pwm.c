// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

#include <string.h>

void rp2040_pwm_reset(rp2040 *chip)
{
    unsigned i;
    memset(chip->peripherals.pwm, 0, sizeof(chip->peripherals.pwm));
    for (i = 0; i < 8; ++i) {
        chip->peripherals.pwm[i].divider = 0x10;
        chip->peripherals.pwm[i].top = 0xffff;
        chip->peripherals.pwm[i].counter_known = true;
    }
}

rp2040_status rp2040_set_experimental_pwm_silent(rp2040 *chip, bool enabled)
{
    if (chip == NULL) return RP2040_INVALID_ARGUMENT;
    chip->experimental_pwm_silent = enabled;
    return RP2040_OK;
}

static uint32_t enabled_slices(const rp2040 *chip)
{
    uint32_t enabled = 0;
    unsigned i;
    for (i = 0; i < 8; ++i)
        enabled |= (chip->peripherals.pwm[i].control & 1u) << i;
    return enabled;
}

rp2040_status rp2040_pwm_read(rp2040 *chip, uint32_t address, uint32_t *value)
{
    uint32_t offset = address - RP2040_PWM_BASE;
    rp2040_pwm_slice *slice;
    if ((chip->peripherals.reset_control & RP2040_RESET_PWM) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    if (offset == 0xa0) {
        *value = enabled_slices(chip);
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
        next = rp2040_atomic_write_value(enabled_slices(chip), value, address) & 0xffu;
        for (i = 0; i < 8; ++i) {
            chip->peripherals.pwm[i].control =
                (chip->peripherals.pwm[i].control & ~1u) | ((next >> i) & 1u);
            if ((next & (1u << i)) != 0) chip->peripherals.pwm[i].counter_known = false;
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
    if (reg == &slice->control && (next & 0xf2u) != 0)
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    *reg = next;
    if (reg == &slice->control && (next & 1u) != 0) slice->counter_known = false;
    if (reg == &slice->counter) slice->counter_known = (slice->control & 1u) == 0;
    return RP2040_OK;
}
