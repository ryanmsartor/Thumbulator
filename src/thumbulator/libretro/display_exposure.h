// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_DISPLAY_EXPOSURE_H
#define THUMBULATOR_DISPLAY_EXPOSURE_H

#include "framebuffer.h"

typedef struct {
    uint32_t light[THUMBY_WIDTH * THUMBY_HEIGHT];
    uint32_t duration;
} thumbulator_display_exposure;

enum { THUMBULATOR_EXPOSURE_HISTORY = 6 };
typedef struct {
    uint8_t frames[THUMBULATOR_EXPOSURE_HISTORY][THUMBY_WIDTH * THUMBY_HEIGHT];
    unsigned count;
    unsigned next;
} thumbulator_exposure_history;

void thumbulator_exposure_history_reset(thumbulator_exposure_history *history);
void thumbulator_exposure_history_filter(thumbulator_exposure_history *history, uint32_t *pixels);

void thumbulator_display_exposure_reset(thumbulator_display_exposure *exposure);
/* Add a monochrome state for a relative duration, at a linear intensity. */
bool thumbulator_display_exposure_add(thumbulator_display_exposure *exposure,
                                     const thumby_framebuffer *frame, uint8_t intensity,
                                     uint32_t duration);
/* Write native-endian XRGB8888. Failure leaves output unchanged. */
bool thumbulator_display_exposure_render(const thumbulator_display_exposure *exposure,
                                        uint32_t *output, size_t capacity);

#endif
