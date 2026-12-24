// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tone.h"
#include <stdio.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(void)
{
    thumby_tone tone;
    int16_t samples[12];
    CHECK(!thumby_tone_init(&tone, 0));
    CHECK(thumby_tone_init(&tone, 1000));
    CHECK(!thumby_tone_play(&tone, 0, 1));
    CHECK(thumby_tone_play(&tone, 250, 5));
    CHECK(!thumby_tone_render(&tone, samples, 6, 11));
    CHECK(thumby_tone_render(&tone, samples, 2, 12));
    CHECK(samples[0] == 8192 && samples[1] == 8192 && samples[2] == 8192);
    CHECK(thumby_tone_render(&tone, samples, 4, 12));
    CHECK(samples[0] == -8192 && samples[2] == -8192 && samples[4] == 8192);
    CHECK(samples[6] == 0 && samples[7] == 0);
    CHECK(thumby_tone_play(&tone, 250, 5));
    CHECK(thumby_tone_stop(&tone));
    CHECK(thumby_tone_render(&tone, samples, 1, 12) && samples[0] == 0);
    CHECK(thumby_tone_play(&tone, 125, 0));
    CHECK(thumby_tone_render(&tone, samples, 1, 12) && samples[0] == 0);
    CHECK(thumby_tone_init(&tone, 44100));
    CHECK(thumby_tone_play(&tone, 440, 1) && tone.remaining == 45);
    return 0;
}
