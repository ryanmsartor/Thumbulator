// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

rp2040_status rp2040_set_experimental_gpio_irq_inactive(rp2040 *chip, bool enabled)
{
    if (chip == NULL) return RP2040_INVALID_ARGUMENT;
    chip->experimental_gpio_irq_inactive = enabled;
    return RP2040_OK;
}

rp2040_status rp2040_gpio_irq_inactive_write(rp2040 *chip, uint32_t address, uint32_t value)
{
    uint32_t offset = address & UINT32_C(0xfff);
    uint32_t alias = address & UINT32_C(0x3000);
    if ((chip->peripherals.reset_control & RP2040_RESET_IO_BANK0) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    if (offset >= 0xf0 && offset <= 0xfc && alias == 0) return RP2040_OK;
    if (offset >= 0x100 && offset <= 0x10c && (alias == 0x3000 || value == 0)) return RP2040_OK;
    return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
}

void rp2040_gpio_reset(rp2040 *chip)
{
    unsigned i;
    for (i = 0; i < 30; ++i) {
        chip->peripherals.gpio_ctrl[i] = 0x1f;
    }
    chip->peripherals.gpio_inputs_configured = false;
}

void rp2040_gpio_sio_write(rp2040 *chip, uint32_t address, uint32_t value)
{
    uint32_t *reg = address < RP2040_SIO_BASE + 0x20 ?
                    &chip->peripherals.gpio_sio_out : &chip->peripherals.gpio_sio_oe;
    uint32_t previous = *reg;
    value &= UINT32_C(0x3fffffff);
    switch (address & 0x0fu) {
    case 0: *reg = value; break;
    case 4: *reg |= value; break;
    case 8: *reg &= ~value; break;
    case 12: *reg ^= value; break;
    }
    if (*reg != previous) {
        chip->peripherals.gpio_inputs_configured = false;
    }
}

rp2040_status rp2040_gpio_sio_read_inputs(rp2040 *chip, uint32_t *value)
{
    uint32_t result = 0;
    unsigned pin;
    if ((chip->peripherals.reset_control & (RP2040_RESET_IO_BANK0 | RP2040_RESET_PADS_BANK0)) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, RP2040_SIO_BASE + 4);
    }
    for (pin = 0; pin < 30; ++pin) {
        unsigned override = (chip->peripherals.gpio_ctrl[pin] >> 16) & 3u;
        bool level = false;
        if (override < 2 && (chip->peripherals.pads_bank0[pin + 1] & 0x40u) != 0) {
            if (!chip->peripherals.gpio_inputs_configured) {
                return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, RP2040_SIO_BASE + 4);
            }
            level = (chip->peripherals.gpio_input_levels & (1u << pin)) != 0;
        }
        if (override == 1) {
            level = !level;
        } else if (override >= 2) {
            level = override == 3;
        }
        if (level) result |= 1u << pin;
    }
    *value = result;
    return RP2040_OK;
}

rp2040_status rp2040_set_gpio_inputs(rp2040 *chip, uint32_t levels)
{
    if (chip == NULL || (levels & ~UINT32_C(0x3fffffff)) != 0) {
        return RP2040_INVALID_ARGUMENT;
    }
    chip->peripherals.gpio_input_levels = levels;
    chip->peripherals.gpio_inputs_configured = true;
    return RP2040_OK;
}
