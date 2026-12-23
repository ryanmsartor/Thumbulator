// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "thumby_buttons.h"
#include <stddef.h>

bool thumby_button_gpio_levels(uint32_t buttons, uint32_t other_levels, uint32_t *levels)
{
    static const struct { uint32_t button, pin; } mapping[] = {
        { THUMBULATOR_BUTTON_A, 27 }, { THUMBULATOR_BUTTON_B, 24 },
        { THUMBULATOR_BUTTON_UP, 4 }, { THUMBULATOR_BUTTON_DOWN, 6 },
        { THUMBULATOR_BUTTON_LEFT, 3 }, { THUMBULATOR_BUTTON_RIGHT, 5 }
    };
    size_t i;
    if (levels == NULL || (buttons & ~THUMBULATOR_BUTTON_ALL) != 0 ||
        (other_levels & ~UINT32_C(0x3fffffff)) != 0) return false;
    for (i = 0; i < sizeof(mapping) / sizeof(mapping[0]); ++i) {
        uint32_t bit = UINT32_C(1) << mapping[i].pin;
        if ((buttons & mapping[i].button) != 0) other_levels &= ~bit;
        else other_levels |= bit;
    }
    *levels = other_levels;
    return true;
}
