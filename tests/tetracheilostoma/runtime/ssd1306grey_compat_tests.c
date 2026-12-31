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
    uint32_t pixels[72 * 40];
    tetracheilostoma_config config = {
        .framebuffer = &framebuffer,
        .present = present,
        .context = &result,
        .ssd1306grey_compat = true,
    };
    CHECK(tetracheilostoma_run(&config,
        "from array import array\n"
        "a = array('l', [11, 22, 33])\n"
        "p = ptr32(a)\n"
        "assert p[1] == 22 and p[2] == 33\n"
        "p[1] = -7\n"
        "assert a[1] == -7 and a[2] == 33\n"
        "u = array('L', [1, 2])\n"
        "ptr32(u)[1] = 4294967295\n"
        "assert u[1] == 4294967295\n"
        "from ssd1306grey import SSD1306_SPI_Grey\n"
        "display = SSD1306_SPI_Grey(True)\n"
        "display.fill(0)\n"
        "display.pixel(0, 0, 1)\n"
        "display.pixel(1, 0, 2)\n"
        "display.pixel(2, 0, 3)\n"
        "display.show()\n") == TETRACHEILOSTOMA_OK);
    CHECK(result.frames == 1);
    CHECK(thumby_framebuffer_xrgb8888(&result.frame, pixels, 72, 72 * 40));
    CHECK(pixels[0] == 0x555555 && pixels[1] == 0xaaaaaa && pixels[2] == 0xffffff);
    return 0;
}
