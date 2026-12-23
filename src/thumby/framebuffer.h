// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_THUMBY_FRAMEBUFFER_H
#define THUMBULATOR_THUMBY_FRAMEBUFFER_H

#include <stdbool.h>
#include <stdint.h>

enum { THUMBY_WIDTH = 72, THUMBY_HEIGHT = 40,
       THUMBY_FRAMEBUFFER_SIZE = THUMBY_WIDTH * THUMBY_HEIGHT / 8 };

typedef struct {
    uint8_t pixels[THUMBY_FRAMEBUFFER_SIZE];
} thumby_framebuffer;

/* Coordinates outside the display are clipped; set accepts colors 0 and 1. */
bool thumby_framebuffer_fill(thumby_framebuffer *buffer, int color);
bool thumby_framebuffer_set(thumby_framebuffer *buffer, int x, int y, int color);
bool thumby_framebuffer_get(const thumby_framebuffer *buffer, int x, int y, int *color);

#endif
