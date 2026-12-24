// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

#include <string.h>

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
    memset(chip->peripherals.gpio_irq_edges, 0, sizeof(chip->peripherals.gpio_irq_edges));
    memset(chip->peripherals.gpio_irq_enable, 0, sizeof(chip->peripherals.gpio_irq_enable));
    memset(chip->peripherals.gpio_irq_force, 0, sizeof(chip->peripherals.gpio_irq_force));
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
    uint32_t changed;
    unsigned pin;
    if (chip == NULL || (levels & ~UINT32_C(0x3fffffff)) != 0) {
        return RP2040_INVALID_ARGUMENT;
    }
    if (chip->peripherals.gpio_inputs_configured) {
        changed = chip->peripherals.gpio_input_levels ^ levels;
        for (pin = 0; pin < 30; ++pin) {
            uint32_t pin_mask = UINT32_C(1) << pin;
            unsigned word = pin / 8;
            unsigned shift = (pin % 8) * 4;
            uint32_t events = 0;
            if ((changed & pin_mask) != 0) {
                events = (levels & pin_mask) ? 8u : 4u;
                chip->peripherals.gpio_irq_edges[word] |= events << shift;
            }
        }
    }
    chip->peripherals.gpio_input_levels = levels;
    chip->peripherals.gpio_inputs_configured = true;
    rp2040_gpio_irq_update(chip);
    return RP2040_OK;
}

static uint32_t gpio_irq_raw(const rp2040 *chip, unsigned word)
{
    uint32_t raw = chip->peripherals.gpio_irq_edges[word];
    unsigned pin;
    for (pin = word * 8; pin < word * 8 + 8 && pin < 30; ++pin) {
        unsigned shift = (pin % 8) * 4;
        bool high = (chip->peripherals.gpio_input_levels & (UINT32_C(1) << pin)) != 0;
        unsigned in_override = (chip->peripherals.gpio_ctrl[pin] >> 16) & 3u;
        unsigned irq_override = (chip->peripherals.gpio_ctrl[pin] >> 28) & 3u;
        if (in_override == 1) high = !high;
        else if (in_override >= 2) high = in_override == 3;
        if (irq_override == 1) high = !high;
        else if (irq_override >= 2) high = irq_override == 3;
        raw |= (high ? 2u : 1u) << shift;
    }
    return raw;
}

void rp2040_gpio_irq_update(rp2040 *chip)
{
    unsigned core, word;
    for (core = 0; core < 2; ++core) {
        rp2040_cpu *cpu = core == 0 ? &chip->cpu : &chip->core1;
        bool active = false;
        if (core == 1 && !chip->experimental_multicore) continue;
        for (word = 0; word < 4; ++word) {
            uint32_t status = (gpio_irq_raw(chip, word) & chip->peripherals.gpio_irq_enable[core][word]) |
                              chip->peripherals.gpio_irq_force[core][word];
            active |= status != 0;
        }
        if (active) cpu->interrupt_pending |= UINT32_C(1) << 13;
    }
}

rp2040_status rp2040_gpio_irq_read(rp2040 *chip, uint32_t address, uint32_t *value)
{
    uint32_t offset = address & UINT32_C(0xfff);
    unsigned word, core, kind;
    if ((chip->peripherals.reset_control & RP2040_RESET_IO_BANK0) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    if (offset >= 0xf0 && offset <= 0xfc) {
        word = (offset - 0xf0) / 4;
        *value = gpio_irq_raw(chip, word);
        return RP2040_OK;
    }
    if (offset < 0x100 || offset > 0x15c) return RP2040_UNMAPPED_READ;
    if (offset < 0x110) { core = 0; kind = 0; }
    else if (offset < 0x120) { core = 0; kind = 1; }
    else if (offset < 0x130) { core = 0; kind = 2; }
    else if (offset < 0x140) { core = 1; kind = 0; }
    else if (offset < 0x150) { core = 1; kind = 1; }
    else { core = 1; kind = 2; }
    word = (offset & 0x0fu) / 4;
    if (kind == 0) *value = chip->peripherals.gpio_irq_enable[core][word];
    else if (kind == 1) *value = chip->peripherals.gpio_irq_force[core][word];
    else *value = (gpio_irq_raw(chip, word) & chip->peripherals.gpio_irq_enable[core][word]) |
                  chip->peripherals.gpio_irq_force[core][word];
    return RP2040_OK;
}

rp2040_status rp2040_gpio_irq_write(rp2040 *chip, uint32_t address, uint32_t value)
{
    uint32_t offset = address & UINT32_C(0xfff);
    unsigned word, core, kind;
    uint32_t *reg;
    if ((chip->peripherals.reset_control & RP2040_RESET_IO_BANK0) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    if (offset >= 0xf0 && offset <= 0xfc) {
        word = (offset - 0xf0) / 4;
        chip->peripherals.gpio_irq_edges[word] &= ~value;
        rp2040_gpio_irq_update(chip);
        return RP2040_OK;
    }
    if (offset < 0x100 || offset > 0x14c) return RP2040_UNMAPPED_WRITE;
    if (offset < 0x110) { core = 0; kind = 0; }
    else if (offset < 0x120) { core = 0; kind = 1; }
    else if (offset < 0x130) return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    else if (offset < 0x140) { core = 1; kind = 0; }
    else { core = 1; kind = 1; }
    word = (offset & 0x0fu) / 4;
    reg = kind == 0 ? &chip->peripherals.gpio_irq_enable[core][word] :
                      &chip->peripherals.gpio_irq_force[core][word];
    *reg = rp2040_atomic_write_value(*reg, value, address);
    rp2040_gpio_irq_update(chip);
    return RP2040_OK;
}
