// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#include "runtime.h"
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
typedef struct { thumby_framebuffer frame; unsigned frames; } capture;
static bool present(void *context, const thumby_framebuffer *frame)
{
    capture *c = context; c->frame = *frame; ++c->frames; return true;
}
static bool buttons(void *context, uint32_t *value) { (void)context; *value = 0; return true; }
int main(void)
{
    thumby_framebuffer framebuffer = {0}; capture c = {0};
    tetracheilostoma_config config = { .framebuffer = &framebuffer, .present = present, .buttons = buttons,
                                      .context = &c, .dualplane_compat = true };
    CHECK(tetracheilostoma_run(&config,
        "from display import display, display_buffer, display_update\n"
        "assert len(display.buffer) == 360 and len(display.shading) == 360\n"
        "assert len(display_buffer) == 720\n"
        "p = ptr8(display_buffer)\n"
        "p[0] = 1\n"
        "p[360] = 2\n"
        "assert display.buffer[0] == 1 and display.shading[0] == 2\n"
        "display_update()\n") == TETRACHEILOSTOMA_OK);
    CHECK(c.frames == 1 && c.frame.pixels[0] == 1 && c.frame.shading[0] == 2);
    return 0;
}
