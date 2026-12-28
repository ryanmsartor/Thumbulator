// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "display_exposure.h"

#include <string.h>

/* Encode averaged linear exposure for an sRGB frontend. */
static const uint8_t linear_to_srgb[256] = {
    0, 13, 22, 28, 34, 38, 42, 46, 50, 53, 56, 59, 61, 64, 66, 69,
    71, 73, 75, 77, 79, 81, 83, 85, 86, 88, 90, 92, 93, 95, 96, 98,
    99, 101, 102, 104, 105, 106, 108, 109, 110, 112, 113, 114, 115, 117, 118, 119,
    120, 121, 122, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135, 136,
    137, 138, 139, 140, 141, 142, 143, 144, 145, 146, 147, 148, 148, 149, 150, 151,
    152, 153, 154, 155, 155, 156, 157, 158, 159, 159, 160, 161, 162, 163, 163, 164,
    165, 166, 167, 167, 168, 169, 170, 170, 171, 172, 173, 173, 174, 175, 175, 176,
    177, 178, 178, 179, 180, 180, 181, 182, 182, 183, 184, 185, 185, 186, 187, 187,
    188, 189, 189, 190, 190, 191, 192, 192, 193, 194, 194, 195, 196, 196, 197, 197,
    198, 199, 199, 200, 200, 201, 202, 202, 203, 203, 204, 205, 205, 206, 206, 207,
    208, 208, 209, 209, 210, 210, 211, 212, 212, 213, 213, 214, 214, 215, 215, 216,
    216, 217, 218, 218, 219, 219, 220, 220, 221, 221, 222, 222, 223, 223, 224, 224,
    225, 226, 226, 227, 227, 228, 228, 229, 229, 230, 230, 231, 231, 232, 232, 233,
    233, 234, 234, 235, 235, 236, 236, 237, 237, 238, 238, 238, 239, 239, 240, 240,
    241, 241, 242, 242, 243, 243, 244, 244, 245, 245, 246, 246, 246, 247, 247, 248,
    248, 249, 249, 250, 250, 251, 251, 251, 252, 252, 253, 253, 254, 254, 255, 255,
};

void thumbulator_exposure_history_reset(thumbulator_exposure_history *history)
{
    if (history != NULL) { history->count = 0; history->next = 0; }
}

void thumbulator_exposure_history_filter(thumbulator_exposure_history *history, uint32_t *pixels)
{
    if (history == NULL || pixels == NULL) return;
    for (unsigned i = 0; i < THUMBY_WIDTH * THUMBY_HEIGHT; ++i)
        history->frames[history->next][i] = (uint8_t)pixels[i];
    if (history->count < THUMBULATOR_EXPOSURE_HISTORY) ++history->count;
    history->next = (history->next + 1) % THUMBULATOR_EXPOSURE_HISTORY;
    for (unsigned i = 0; i < THUMBY_WIDTH * THUMBY_HEIGHT; ++i) {
        unsigned sum = 0;
        for (unsigned j = 0; j < history->count; ++j) sum += history->frames[j][i];
        pixels[i] = (uint32_t)linear_to_srgb[(sum + history->count / 2) / history->count] *
                    UINT32_C(0x00010101);
    }
}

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
