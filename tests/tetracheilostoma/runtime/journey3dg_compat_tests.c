// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime.h"
#include <stdio.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

typedef struct {
    thumby_framebuffer frame;
    unsigned frames;
} capture;

static bool present(void *context, const thumby_framebuffer *frame)
{
    capture *result = context;
    result->frame = *frame;
    ++result->frames;
    return true;
}

int main(void)
{
    thumby_framebuffer framebuffer = {0};
    capture result = {0};
    tetracheilostoma_config config = {
        .framebuffer = &framebuffer,
        .present = present,
        .context = &result,
        .journey3dg_compat = true,
    };
    CHECK(tetracheilostoma_run(&config,
        "from ssd1306grey import SSD1306_SPI_Grey\n"
        "display = SSD1306_SPI_Grey(True)\n"
        "display.fill(0)\n"
        "display.pixel(0, 0, 1)\n"
        "display.pixel(1, 0, 2)\n"
        "display.pixel(2, 0, 3)\n"
        "display.show()\n") == TETRACHEILOSTOMA_OK);
    CHECK(result.frames == 1);
    CHECK(result.frame.pixels[0] == 1 && result.frame.shading[0] == 0);
    CHECK(result.frame.pixels[1] == 0 && result.frame.shading[1] == 1);
    CHECK(result.frame.pixels[2] == 1 && result.frame.shading[2] == 1);
    return 0;
}
