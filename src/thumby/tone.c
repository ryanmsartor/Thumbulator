// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tone.h"

bool thumby_tone_init(thumby_tone *tone, uint32_t sample_rate)
{
    if (tone == NULL || sample_rate == 0) return false;
    *tone = (thumby_tone){ .sample_rate = sample_rate };
    return true;
}

bool thumby_tone_play(thumby_tone *tone, uint32_t frequency, uint32_t duration_ms)
{
    uint64_t product;
    if (tone == NULL || tone->sample_rate == 0 || frequency == 0) return false;
    product = (uint64_t)duration_ms * tone->sample_rate;
    tone->frequency = frequency;
    tone->phase = 0;
    tone->remaining = product / 1000 + (product % 1000 != 0);
    return true;
}

bool thumby_tone_stop(thumby_tone *tone)
{
    if (tone == NULL || tone->sample_rate == 0) return false;
    tone->remaining = 0;
    return true;
}

bool thumby_tone_render(thumby_tone *tone, int16_t *output, size_t frames, size_t capacity)
{
    size_t i;
    if (tone == NULL || tone->sample_rate == 0 || (frames != 0 && output == NULL) ||
        frames > capacity / 2)
        return false;
    for (i = 0; i < frames; ++i) {
        int16_t sample = 0;
        if (tone->remaining != 0) {
            sample = tone->phase * 2 < tone->sample_rate ? 8192 : -8192;
            tone->phase = (tone->phase + tone->frequency) % tone->sample_rate;
            --tone->remaining;
        }
        output[2 * i] = sample;
        output[2 * i + 1] = sample;
    }
    return true;
}
