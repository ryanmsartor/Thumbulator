// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "input.h"
#include "thumby_button_state.h"

bool thumbulator_libretro_buttons(retro_input_state_t input_state, uint32_t *buttons)
{
    static const struct { unsigned id; uint32_t mask; } mapping[] = {
        { RETRO_DEVICE_ID_JOYPAD_A, THUMBULATOR_BUTTON_A },
        { RETRO_DEVICE_ID_JOYPAD_B, THUMBULATOR_BUTTON_B },
        { RETRO_DEVICE_ID_JOYPAD_UP, THUMBULATOR_BUTTON_UP },
        { RETRO_DEVICE_ID_JOYPAD_DOWN, THUMBULATOR_BUTTON_DOWN },
        { RETRO_DEVICE_ID_JOYPAD_LEFT, THUMBULATOR_BUTTON_LEFT },
        { RETRO_DEVICE_ID_JOYPAD_RIGHT, THUMBULATOR_BUTTON_RIGHT }
    };
    size_t i;
    uint32_t value = 0;
    if (input_state == NULL || buttons == NULL) return false;
    for (i = 0; i < sizeof(mapping) / sizeof(mapping[0]); ++i)
        if (input_state(0, RETRO_DEVICE_JOYPAD, 0, mapping[i].id) != 0) value |= mapping[i].mask;
    *buttons = value;
    return true;
}
