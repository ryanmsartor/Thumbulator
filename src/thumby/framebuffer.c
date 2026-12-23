// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "framebuffer.h"

#include <stddef.h>
#include <string.h>

bool thumby_framebuffer_fill(thumby_framebuffer *buffer, int color)
{
    if (buffer == NULL) return false;
    memset(buffer->pixels, color == 0 ? 0 : 0xff, sizeof(buffer->pixels));
    return true;
}

bool thumby_framebuffer_set(thumby_framebuffer *buffer, int x, int y, int color)
{
    uint8_t *pixel;
    uint8_t mask;
    if (buffer == NULL) return false;
    if (x < 0 || x >= THUMBY_WIDTH || y < 0 || y >= THUMBY_HEIGHT ||
        (color != 0 && color != 1)) return true;
    pixel = &buffer->pixels[(y / 8) * THUMBY_WIDTH + x];
    mask = (uint8_t)(1u << (y % 8));
    if (color == 1) *pixel |= mask;
    else *pixel &= (uint8_t)~mask;
    return true;
}

bool thumby_framebuffer_get(const thumby_framebuffer *buffer, int x, int y, int *color)
{
    if (buffer == NULL || color == NULL) return false;
    if (x < 0 || x >= THUMBY_WIDTH || y < 0 || y >= THUMBY_HEIGHT) {
        *color = 0;
    } else {
        *color = (buffer->pixels[(y / 8) * THUMBY_WIDTH + x] >> (y % 8)) & 1u;
    }
    return true;
}
