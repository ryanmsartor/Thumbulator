// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "../file_helpers.h"
#include "runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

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

int main(int argc, char **argv)
{
    unsigned char *source, *font;
    size_t source_length, font_length;
    thumby_framebuffer framebuffer = {0}, expected = {0};
    capture result = {0};
    tetracheilostoma_config config = { .framebuffer = &framebuffer, .present = present, .context = &result };
    CHECK(argc == 3);
    source = read_file(argv[1], &source_length);
    font = read_file(argv[2], &font_length);
    CHECK(source != NULL && font != NULL && font_length == 480);
    config.default_font = font;
    config.default_font_length = font_length;
    CHECK(tetracheilostoma_run_source(&config, argv[1], (const char *)source, source_length) == TETRACHEILOSTOMA_OK);
    CHECK(result.frames == 1);
    CHECK(thumby_framebuffer_text(&expected, font, font_length, 5, 7, 1,
                                  (const uint8_t *)"Cannot run", 10, 6, 3, 1));
    CHECK(thumby_framebuffer_text(&expected, font, font_length, 5, 7, 1,
                                  (const uint8_t *)"  in the", 8, 6, 15, 1));
    CHECK(thumby_framebuffer_text(&expected, font, font_length, 5, 7, 1,
                                  (const uint8_t *)" emulator", 9, 6, 27, 1));
    CHECK(memcmp(&result.frame, &expected, sizeof(expected)) == 0);
    free(source);
    free(font);
    return 0;
}
