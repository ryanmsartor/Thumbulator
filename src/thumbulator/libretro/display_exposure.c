// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "display_exposure.h"

#include <string.h>

void thumbulator_display_exposure_reset(thumbulator_display_exposure *exposure)
{
    if (exposure != NULL) memset(exposure, 0, sizeof(*exposure));
}

bool thumbulator_display_exposure_add(thumbulator_display_exposure *exposure,
                                     const thumby_framebuffer *frame, uint8_t intensity,
                                     uint32_t duration)
{
    unsigned x, page;
    uint32_t light;
    if (exposure == NULL || frame == NULL || duration == 0 ||
        exposure->duration > UINT32_MAX / UINT8_MAX ||
        duration > UINT32_MAX / UINT8_MAX - exposure->duration) return false;
    light = (uint32_t)intensity * duration;
    for (page = 0; page < THUMBY_HEIGHT / 8; ++page) {
        for (x = 0; x < THUMBY_WIDTH; ++x) {
            uint8_t bits = frame->pixels[page * THUMBY_WIDTH + x];
            while (bits != 0) {
                unsigned bit = (unsigned)__builtin_ctz((unsigned)bits);
                exposure->light[(page * 8 + bit) * THUMBY_WIDTH + x] += light;
                bits &= (uint8_t)(bits - 1);
            }
        }
    }
    exposure->duration += duration;
    return true;
}

bool thumbulator_display_exposure_render(const thumbulator_display_exposure *exposure,
                                        uint32_t *output, size_t capacity)
{
    unsigned i;
    if (exposure == NULL || output == NULL || capacity < THUMBY_WIDTH * THUMBY_HEIGHT ||
        exposure->duration == 0) return false;
    for (i = 0; i < THUMBY_WIDTH * THUMBY_HEIGHT; ++i) {
        uint32_t value = (uint32_t)(((uint64_t)exposure->light[i] + exposure->duration / 2) /
                                    exposure->duration);
        output[i] = value * UINT32_C(0x00010101);
    }
    return true;
}
