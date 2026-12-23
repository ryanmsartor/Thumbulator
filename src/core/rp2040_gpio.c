// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

void rp2040_gpio_reset(rp2040 *chip)
{
    unsigned i;
    for (i = 0; i < 30; ++i) {
        chip->peripherals.gpio_ctrl[i] = 0x1f;
    }
}

void rp2040_gpio_sio_write(rp2040 *chip, uint32_t address, uint32_t value)
{
    uint32_t *reg = address < RP2040_SIO_BASE + 0x20 ?
                    &chip->peripherals.gpio_sio_out : &chip->peripherals.gpio_sio_oe;
    value &= UINT32_C(0x3fffffff);
    switch (address & 0x0fu) {
    case 0: *reg = value; break;
    case 4: *reg |= value; break;
    case 8: *reg &= ~value; break;
    case 12: *reg ^= value; break;
    }
}
