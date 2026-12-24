// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_THUMBY_BUTTONS_H
#define THUMBULATOR_THUMBY_BUTTONS_H

#include "thumby_button_state.h"

#include <stdbool.h>
#include <stdint.h>

/* Overlay active-low button levels on caller-supplied GPIO levels. */
bool thumby_button_gpio_levels(uint32_t buttons, uint32_t other_levels, uint32_t *levels);

#endif
