// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_THUMBY_TONE_H
#define THUMBULATOR_THUMBY_TONE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t sample_rate;
    uint32_t frequency;
    uint64_t phase;
    uint64_t remaining;
} thumby_tone;

bool thumby_tone_init(thumby_tone *tone, uint32_t sample_rate);
/* Replaces the current tone. Duration rounds up to a whole sample. */
bool thumby_tone_play(thumby_tone *tone, uint32_t frequency, uint32_t duration_ms);
bool thumby_tone_stop(thumby_tone *tone);
/* Writes interleaved stereo signed 16-bit frames; capacity counts samples. */
bool thumby_tone_render(thumby_tone *tone, int16_t *output, size_t frames, size_t capacity);

#endif
