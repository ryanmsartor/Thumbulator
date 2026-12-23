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
