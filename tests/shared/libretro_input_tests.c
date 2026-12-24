// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "input.h"
#include "thumby_button_state.h"
#include <stdio.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static unsigned pressed;
static unsigned calls;
static bool invalid_query;

static int16_t RETRO_CALLCONV input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
    ++calls;
    if (port != 0 || device != RETRO_DEVICE_JOYPAD || index != 0 || id >= 32) {
        invalid_query = true;
        return 0;
    }
    return (pressed & (1u << id)) != 0;
}

int main(void)
{
    uint32_t buttons;
    CHECK(!thumbulator_libretro_buttons(NULL, &buttons));
    CHECK(!thumbulator_libretro_buttons(input_state, NULL));
    pressed = (1u << RETRO_DEVICE_ID_JOYPAD_A) | (1u << RETRO_DEVICE_ID_JOYPAD_LEFT) |
              (1u << RETRO_DEVICE_ID_JOYPAD_DOWN) | (1u << RETRO_DEVICE_ID_JOYPAD_START);
    CHECK(thumbulator_libretro_buttons(input_state, &buttons));
    CHECK(buttons == (THUMBULATOR_BUTTON_A | THUMBULATOR_BUTTON_LEFT | THUMBULATOR_BUTTON_DOWN));
    CHECK(calls == 6 && !invalid_query);
    pressed = (1u << RETRO_DEVICE_ID_JOYPAD_B) | (1u << RETRO_DEVICE_ID_JOYPAD_RIGHT) |
              (1u << RETRO_DEVICE_ID_JOYPAD_UP);
    CHECK(thumbulator_libretro_buttons(input_state, &buttons));
    CHECK(buttons == (THUMBULATOR_BUTTON_B | THUMBULATOR_BUTTON_RIGHT | THUMBULATOR_BUTTON_UP));
    return 0;
}
