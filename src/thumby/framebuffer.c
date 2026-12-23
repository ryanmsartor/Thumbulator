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

bool thumby_framebuffer_fill_rect(thumby_framebuffer *buffer, int x, int y, int width, int height, int color)
{
    int64_t left = x, top = y;
    int64_t right = left + width, bottom = top + height;
    int64_t px, py;
    if (buffer == NULL) return false;
    if (width <= 0 || height <= 0 || (color != 0 && color != 1)) return true;
    if (left < 0) left = 0;
    if (top < 0) top = 0;
    if (right > THUMBY_WIDTH) right = THUMBY_WIDTH;
    if (bottom > THUMBY_HEIGHT) bottom = THUMBY_HEIGHT;
    for (py = top; py < bottom; ++py) {
        for (px = left; px < right; ++px) {
            thumby_framebuffer_set(buffer, (int)px, (int)py, color);
        }
    }
    return true;
}

bool thumby_framebuffer_xrgb8888(const thumby_framebuffer *buffer, uint32_t *output,
                                 size_t pitch, size_t capacity)
{
    size_t x, y;
    if (buffer == NULL || output == NULL || pitch < THUMBY_WIDTH ||
        pitch > (SIZE_MAX - THUMBY_WIDTH) / (THUMBY_HEIGHT - 1) ||
        capacity < pitch * (THUMBY_HEIGHT - 1) + THUMBY_WIDTH) return false;
    for (y = 0; y < THUMBY_HEIGHT; ++y) {
        for (x = 0; x < THUMBY_WIDTH; ++x) {
            bool on = (buffer->pixels[(y / 8) * THUMBY_WIDTH + x] & (1u << (y % 8))) != 0;
            output[y * pitch + x] = on ? UINT32_C(0x00ffffff) : 0;
        }
    }
    return true;
}
