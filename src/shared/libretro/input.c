// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "input.h"
#include "button_state.h"

void thumbulator_libretro_publish_input_descriptors(retro_environment_t environment)
{
    static struct retro_input_descriptor descriptors[] = {
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A, "A" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B, "B" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP, "Up" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN, "Down" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT, "Left" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "Right" },
        { 0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2, "Hold Fast Forward" },
        { 0, 0, 0, 0, NULL }
    };
    if (environment != NULL) environment(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, descriptors);
}

void thumbulator_libretro_publish_controller_info(retro_environment_t environment)
{
    static const struct retro_controller_description types[] = {
        { "Thumby", RETRO_DEVICE_JOYPAD }
    };
    static struct retro_controller_info ports[] = {
        { types, 1 },
        { NULL, 0 }
    };
    if (environment != NULL) environment(RETRO_ENVIRONMENT_SET_CONTROLLER_INFO, ports);
}

bool thumbulator_libretro_fastforward_update(thumbulator_libretro_fastforward *state,
                                            retro_environment_t environment, bool held)
{
    struct retro_fastforwarding_override override = { -1.0f, false, true, false };
    bool fastforwarding = false;
    if (state == NULL) return false;
    if (!held) {
        state->held = false;
        if (!state->active) return true;
        if (environment == NULL || !environment(RETRO_ENVIRONMENT_SET_FASTFORWARDING_OVERRIDE, &override))
            return false;
        state->active = false;
        return true;
    }
    if (state->held) return true;
    state->held = true;
    if (state->active) return true;
    if (environment == NULL || !environment(RETRO_ENVIRONMENT_GET_FASTFORWARDING, &fastforwarding))
        return false;
    if (fastforwarding) return true;
    override.fastforward = true;
    if (!environment(RETRO_ENVIRONMENT_SET_FASTFORWARDING_OVERRIDE, &override)) return false;
    state->active = true;
    return true;
}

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
