// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "display_exposure.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(void)
{
    thumbulator_display_exposure exposure;
    thumby_framebuffer frame = { 0 };
    uint32_t pixels[THUMBY_WIDTH * THUMBY_HEIGHT];
    memset(pixels, 0x55, sizeof(pixels));
    thumbulator_display_exposure_reset(NULL);
    thumbulator_display_exposure_reset(&exposure);
    CHECK(!thumbulator_display_exposure_render(&exposure, pixels, THUMBY_WIDTH * THUMBY_HEIGHT));
    CHECK(pixels[0] == UINT32_C(0x55555555));
    CHECK(!thumbulator_display_exposure_add(NULL, &frame, 255, 1));
    CHECK(!thumbulator_display_exposure_add(&exposure, NULL, 255, 1));
    CHECK(!thumbulator_display_exposure_add(&exposure, &frame, 255, 0));
    frame.pixels[0] = 1;
    frame.pixels[4 * THUMBY_WIDTH + THUMBY_WIDTH - 1] = 0x80;
    CHECK(thumbulator_display_exposure_add(&exposure, &frame, 255, 1));
    frame.pixels[0] = 2;
    CHECK(thumbulator_display_exposure_add(&exposure, &frame, 128, 3));
    CHECK(!thumbulator_display_exposure_render(&exposure, pixels, THUMBY_WIDTH * THUMBY_HEIGHT - 1));
    CHECK(pixels[0] == UINT32_C(0x55555555));
    CHECK(thumbulator_display_exposure_render(&exposure, pixels, THUMBY_WIDTH * THUMBY_HEIGHT));
    CHECK(pixels[0] == UINT32_C(0x00404040));
    CHECK(pixels[THUMBY_WIDTH] == UINT32_C(0x00606060));
    CHECK(pixels[THUMBY_WIDTH * THUMBY_HEIGHT - 1] == UINT32_C(0x00a0a0a0));
    CHECK(pixels[1] == 0);
    CHECK(!thumbulator_display_exposure_add(&exposure, &frame, 1, UINT32_MAX));
    CHECK(exposure.duration == 4);
    thumbulator_display_exposure_reset(&exposure);
    CHECK(thumbulator_display_exposure_add(&exposure, &frame, 255, UINT32_MAX / UINT8_MAX));
    CHECK(!thumbulator_display_exposure_add(&exposure, &frame, 1, 1));
    CHECK(thumbulator_display_exposure_render(&exposure, pixels, THUMBY_WIDTH * THUMBY_HEIGHT));
    CHECK(pixels[THUMBY_WIDTH] == UINT32_C(0x00ffffff));
    exposure.duration = UINT32_MAX;
    CHECK(!thumbulator_display_exposure_add(&exposure, &frame, 255, 1));
    return 0;
}
