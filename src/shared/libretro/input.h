// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_LIBRETRO_INPUT_H
#define THUMBULATOR_LIBRETRO_INPUT_H

#include "libretro.h"
#include <stdbool.h>
#include <stdint.h>

void thumbulator_libretro_publish_input_descriptors(retro_environment_t environment);
void thumbulator_libretro_publish_controller_info(retro_environment_t environment);

/* Call after the frontend's input poll. Only port zero is used. */
bool thumbulator_libretro_buttons(retro_input_state_t input_state, uint32_t *buttons);

#endif
