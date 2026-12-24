// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "input.h"
#include "button_state.h"
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static unsigned pressed;
static unsigned calls;
static bool invalid_query, descriptors_valid, controller_valid;
static bool fastforwarding, query_supported = true, override_supported = true;
static unsigned override_calls;
static struct retro_fastforwarding_override last_override;

static bool RETRO_CALLCONV environment(unsigned command, void *data)
{
    static const unsigned ids[] = {
        RETRO_DEVICE_ID_JOYPAD_A, RETRO_DEVICE_ID_JOYPAD_B,
        RETRO_DEVICE_ID_JOYPAD_UP, RETRO_DEVICE_ID_JOYPAD_DOWN,
        RETRO_DEVICE_ID_JOYPAD_LEFT, RETRO_DEVICE_ID_JOYPAD_RIGHT, RETRO_DEVICE_ID_JOYPAD_R2
    };
    static const char *names[] = { "A", "B", "Up", "Down", "Left", "Right", "Hold Fast Forward" };
    size_t i;
    if (command == RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS) {
        const struct retro_input_descriptor *descriptors = data;
        descriptors_valid = true;
        for (i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i) {
            if (descriptors[i].port != 0 || descriptors[i].device != RETRO_DEVICE_JOYPAD ||
                descriptors[i].index != 0 || descriptors[i].id != ids[i] ||
                descriptors[i].description == NULL || strcmp(descriptors[i].description, names[i]) != 0) {
                descriptors_valid = false;
                return true;
            }
        }
        descriptors_valid = descriptors[i].description == NULL;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_CONTROLLER_INFO) {
        const struct retro_controller_info *ports = data;
        controller_valid = ports[0].num_types == 1 && ports[0].types != NULL &&
            ports[0].types[0].id == RETRO_DEVICE_JOYPAD &&
            strcmp(ports[0].types[0].desc, "Thumby") == 0 &&
            ports[1].types == NULL && ports[1].num_types == 0;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_GET_FASTFORWARDING) {
        if (!query_supported) return false;
        *(bool *)data = fastforwarding;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_FASTFORWARDING_OVERRIDE) {
        if (!override_supported) return false;
        last_override = *(const struct retro_fastforwarding_override *)data;
        fastforwarding = last_override.fastforward;
        ++override_calls;
        return true;
    }
    return false;
}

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
    thumbulator_libretro_fastforward ff = { 0 };
    thumbulator_libretro_publish_input_descriptors(NULL);
    thumbulator_libretro_publish_controller_info(NULL);
    thumbulator_libretro_publish_input_descriptors(environment);
    thumbulator_libretro_publish_controller_info(environment);
    CHECK(descriptors_valid && controller_valid);
    CHECK(!thumbulator_libretro_fastforward_update(NULL, environment, true));
    CHECK(thumbulator_libretro_fastforward_update(&ff, environment, false));
    CHECK(override_calls == 0);
    CHECK(thumbulator_libretro_fastforward_update(&ff, environment, true));
    CHECK(override_calls == 1 && fastforwarding && ff.active &&
          last_override.ratio < 0 && last_override.notification && !last_override.inhibit_toggle);
    CHECK(thumbulator_libretro_fastforward_update(&ff, environment, true) && override_calls == 1);
    override_supported = false;
    CHECK(!thumbulator_libretro_fastforward_update(&ff, environment, false) && ff.active);
    override_supported = true;
    CHECK(thumbulator_libretro_fastforward_update(&ff, environment, false));
    CHECK(override_calls == 2 && !fastforwarding && !ff.active);
    fastforwarding = true;
    CHECK(thumbulator_libretro_fastforward_update(&ff, environment, true) && !ff.active);
    CHECK(thumbulator_libretro_fastforward_update(&ff, environment, false));
    CHECK(override_calls == 2 && fastforwarding);
    fastforwarding = false;
    query_supported = false;
    CHECK(!thumbulator_libretro_fastforward_update(&ff, environment, true) && !ff.active);
    CHECK(thumbulator_libretro_fastforward_update(&ff, environment, false));
    query_supported = true;
    override_supported = false;
    CHECK(!thumbulator_libretro_fastforward_update(&ff, environment, true) && !ff.active);
    CHECK(thumbulator_libretro_fastforward_update(&ff, environment, false));
    override_supported = true;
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
