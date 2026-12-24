// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_THUMBY_FRAMEBUFFER_H
#define THUMBULATOR_THUMBY_FRAMEBUFFER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { THUMBY_WIDTH = 72, THUMBY_HEIGHT = 40,
       THUMBY_FRAMEBUFFER_SIZE = THUMBY_WIDTH * THUMBY_HEIGHT / 8,
       THUMBY_FRAMEBUFFER_2BPP_SIZE = THUMBY_FRAMEBUFFER_SIZE * 2,
       THUMBY_COLOR_BLACK = 0, THUMBY_COLOR_WHITE = 1,
       THUMBY_COLOR_DARKGRAY = 2, THUMBY_COLOR_LIGHTGRAY = 3 };

typedef struct {
    /* Low bitplane retained as the standard Thumby display.buffer layout. */
    uint8_t pixels[THUMBY_FRAMEBUFFER_SIZE];
    /* High bitplane; together with pixels this stores four shades per pixel. */
    uint8_t shading[THUMBY_FRAMEBUFFER_SIZE];
} thumby_framebuffer;

/* Coordinates outside the display are clipped; colors use the four THUMBY_COLOR_* values. */
bool thumby_framebuffer_fill(thumby_framebuffer *buffer, int color);
bool thumby_framebuffer_set(thumby_framebuffer *buffer, int x, int y, int color);
bool thumby_framebuffer_get(const thumby_framebuffer *buffer, int x, int y, int *color);
bool thumby_framebuffer_fill_rect(thumby_framebuffer *buffer, int x, int y, int width, int height, int color);
bool thumby_framebuffer_line(thumby_framebuffer *buffer, int x1, int y1, int x2, int y2, int color);
bool thumby_framebuffer_rect(thumby_framebuffer *buffer, int x, int y, int width, int height, int color);
/* Bitmap bytes use vertical pages; key 0 or 1 is transparent, other keys are opaque. */
bool thumby_framebuffer_blit(thumby_framebuffer *buffer, const uint8_t *bitmap, size_t length,
                             int x, int y, int width, int height, int key, bool mirror_x, bool mirror_y);
bool thumby_framebuffer_blit_mask(thumby_framebuffer *buffer, const uint8_t *bitmap, size_t length,
                                  const uint8_t *mask, size_t mask_length,
                                  int x, int y, int width, int height, bool mirror_x, bool mirror_y);
/* Font glyphs start at ASCII space and have one vertical byte per column. */
bool thumby_framebuffer_text(thumby_framebuffer *buffer, const uint8_t *font, size_t font_length,
                             int width, int height, int spacing, const uint8_t *text, size_t text_length,
                             int x, int y, int color);
/* Output is native-endian XRGB8888, with pitch and capacity in uint32_t pixels. */
bool thumby_framebuffer_xrgb8888(const thumby_framebuffer *buffer, uint32_t *output,
                                 size_t pitch, size_t capacity);

#endif
