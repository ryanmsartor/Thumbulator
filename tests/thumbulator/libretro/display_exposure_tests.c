// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "display_exposure.h"
#include "display.h"

#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static int test_controller_exposure(void)
{
    static const uint8_t setup[] = { 0xa1, 0xc8, 0x20, 0, 0x21, 28, 99, 0x22, 0, 4,
                                     0xa8, 56, 0xd3, 47, 0xaf };
    static const uint8_t window[] = { 0x21, 28, 29, 0x22, 0, 0 };
    thumby_display display;
    thumbulator_display_exposure exposure;
    thumby_framebuffer frame;
    uint32_t pixels[THUMBY_WIDTH * THUMBY_HEIGHT];
    unsigned i;
    CHECK(thumby_display_init(&display) == THUMBY_DISPLAY_OK);
    CHECK(thumby_display_set_experimental_short_multiplex(&display, true) == THUMBY_DISPLAY_OK);
    for (i = 0; i < sizeof(setup); ++i)
        CHECK(ssd1306_write(&display.controller, false, setup[i]) == SSD1306_OK);
    for (i = 0; i < THUMBY_FRAMEBUFFER_SIZE; ++i)
        CHECK(ssd1306_write(&display.controller, true, i == 0 ? 1 : i == 1 ? 2 : 0) == SSD1306_OK);
    thumbulator_display_exposure_reset(&exposure);
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(thumbulator_display_exposure_add(&exposure, &frame, 20, 2));
    for (i = 0; i < sizeof(window); ++i)
        CHECK(ssd1306_write(&display.controller, false, window[i]) == SSD1306_OK);
    CHECK(ssd1306_write(&display.controller, true, 0) == SSD1306_OK);
    CHECK(ssd1306_write(&display.controller, true, 1) == SSD1306_OK);
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(thumbulator_display_exposure_add(&exposure, &frame, 180, 1));
    CHECK(ssd1306_write(&display.controller, false, 0xd3) == SSD1306_OK);
    CHECK(ssd1306_write(&display.controller, false, 40) == SSD1306_OK);
    CHECK(ssd1306_write(&display.controller, false, 0xa8) == SSD1306_OK);
    CHECK(ssd1306_write(&display.controller, false, 1) == SSD1306_OK);
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK);
    CHECK(thumbulator_display_exposure_add(&exposure, &frame, 180, 1));
    CHECK(thumbulator_display_exposure_render(&exposure, pixels, THUMBY_WIDTH * THUMBY_HEIGHT));
    CHECK(pixels[0] == UINT32_C(0x000a0a0a));
    CHECK(pixels[1] == UINT32_C(0x002d2d2d));
    CHECK(pixels[THUMBY_WIDTH + 1] == UINT32_C(0x000a0a0a));
    CHECK(pixels[THUMBY_WIDTH * THUMBY_HEIGHT - 1] == 0);
    /* The grayscale driver changes multiplex before moving the parked COM. */
    CHECK(ssd1306_write(&display.controller, false, 0xd3) == SSD1306_OK);
    CHECK(ssd1306_write(&display.controller, false, 0) == SSD1306_OK);
    CHECK(ssd1306_write(&display.controller, false, 0xa8) == SSD1306_OK);
    CHECK(ssd1306_write(&display.controller, false, 0) == SSD1306_OK);
    CHECK(thumby_display_snapshot(&display, &frame) == THUMBY_DISPLAY_OK);
    CHECK((frame.pixels[4 * THUMBY_WIDTH + 1] & 0x80) != 0);
    CHECK(frame.pixels[1] == 0);
    return 0;
}

int main(void)
{
    thumbulator_display_exposure exposure;
    thumbulator_exposure_history history = {0};
    thumby_framebuffer frame = { 0 };
    uint32_t pixels[THUMBY_WIDTH * THUMBY_HEIGHT];
    for (unsigned n = 0; n < 8; ++n) {
        for (unsigned i = 0; i < THUMBY_WIDTH * THUMBY_HEIGHT; ++i)
            pixels[i] = n % 2 ? UINT32_C(0xffffff) : 0;
        thumbulator_exposure_history_filter(&history, pixels);
        if (n >= 5) CHECK(pixels[0] == UINT32_C(0xbcbcbc));
    }
    thumbulator_exposure_history_reset(&history);
    memset(pixels, 0, sizeof(pixels));
    thumbulator_exposure_history_filter(&history, pixels);
    CHECK(pixels[0] == 0);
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
    return test_controller_exposure();
}
