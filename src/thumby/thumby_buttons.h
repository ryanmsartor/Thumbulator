// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_THUMBY_BUTTONS_H
#define THUMBULATOR_THUMBY_BUTTONS_H

#include <stdbool.h>
#include <stdint.h>

enum {
    THUMBULATOR_BUTTON_A = 1u << 0, THUMBULATOR_BUTTON_B = 1u << 1,
    THUMBULATOR_BUTTON_UP = 1u << 2, THUMBULATOR_BUTTON_DOWN = 1u << 3,
    THUMBULATOR_BUTTON_LEFT = 1u << 4, THUMBULATOR_BUTTON_RIGHT = 1u << 5,
    THUMBULATOR_BUTTON_ALL = (1u << 6) - 1
};

/* Overlay active-low button levels on caller-supplied GPIO levels. */
bool thumby_button_gpio_levels(uint32_t buttons, uint32_t other_levels, uint32_t *levels);

#endif
