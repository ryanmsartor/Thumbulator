// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_LIBRETRO_INPUT_H
#define THUMBULATOR_LIBRETRO_INPUT_H

#include "libretro.h"
#include <stdbool.h>
#include <stdint.h>

void thumbulator_libretro_publish_input_descriptors(retro_environment_t environment);
void thumbulator_libretro_publish_controller_info(retro_environment_t environment);

typedef struct {
    bool held;
    bool active;
} thumbulator_libretro_fastforward;

/* Preserve an already-active frontend fast-forward and use its configured speed. */
bool thumbulator_libretro_fastforward_update(thumbulator_libretro_fastforward *state,
                                            retro_environment_t environment, bool held);

/* Call after the frontend's input poll. Only port zero is used. */
bool thumbulator_libretro_buttons(retro_input_state_t input_state, uint32_t *buttons);

#endif
