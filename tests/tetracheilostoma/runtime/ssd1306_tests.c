// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "runtime.h"
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

typedef struct {
    thumby_framebuffer frames[5];
    unsigned frame_count, contrast_count;
    uint8_t contrast[2];
} test_state;

static bool present(void *context, const thumby_framebuffer *buffer)
{
    test_state *state = context;
    if (state->frame_count >= 5) return false;
    state->frames[state->frame_count++] = *buffer;
    return true;
}

static bool contrast(void *context, uint8_t value)
{
    test_state *state = context;
    if (state->contrast_count >= 2) return false;
    state->contrast[state->contrast_count++] = value;
    return true;
}

int main(void)
{
    thumby_framebuffer framebuffer = {0};
    test_state state = {0};
    tetracheilostoma_config config = {
        .framebuffer = &framebuffer, .present = present, .brightness = contrast, .context = &state
    };
    CHECK(tetracheilostoma_run(&config,
        "import ssd1306, thumby, gc\n"
        "d = ssd1306.SSD1306_SPI(72,40,None,dc=None,res=None,cs=None)\n"
        "assert d.width == 72 and d.height == 40 and d.pages == 5\n"
        "d.pixel(0,0,1); assert d.pixel(0,0) == 1\n"
        "assert thumby.display.getPixel(0,0) == 0\n"
        "gc.collect(); d.show()\n"
        "assert thumby.display.getPixel(0,0) == 1\n"
        "d.invert(1); d.show(); d.invert(0)\n"
        "d.poweroff()\n"
        "d.pixel(1,0,1); d.show()\n"
        "assert thumby.display.getPixel(0,0) == 1 and thumby.display.getPixel(1,0) == 1\n"
        "d.poweron()\n"
        "d.contrast(5); d.contrast(255)\n"
        "try: d.contrast(256)\n"
        "except ValueError: pass\n"
        "else: assert False\n"
        "try: ssd1306.SSD1306_SPI(128,64,None,None,None,None)\n"
        "except ValueError: pass\n"
        "else: assert False\n"
        "i = ssd1306.SSD1306_I2C(72,40,None)\n"
        "i.fill(1); assert i.pixel(71,39) == 1\n"
        "d.buffer[:] = b''\n"
        "try: d.show()\n"
        "except ValueError: pass\n"
        "else: assert False\n") == TETRACHEILOSTOMA_OK);
    CHECK(state.frame_count == 5 && state.contrast_count == 2);
    CHECK(state.contrast[0] == 5 && state.contrast[1] == 127);
    CHECK(state.frames[0].pixels[0] == 1 && state.frames[0].pixels[1] == 0);
    CHECK(state.frames[1].pixels[0] == 0xfe && state.frames[1].pixels[1] == 0xff);
    for (size_t i = 0; i < THUMBY_FRAMEBUFFER_SIZE; ++i) {
        CHECK(state.frames[2].pixels[i] == 0 && state.frames[2].shading[i] == 0);
        CHECK(state.frames[3].pixels[i] == 0 && state.frames[3].shading[i] == 0);
    }
    CHECK(state.frames[4].pixels[0] == 1 && state.frames[4].pixels[1] == 1);
    CHECK(framebuffer.pixels[0] == 1 && framebuffer.pixels[1] == 1);
    return 0;
}
