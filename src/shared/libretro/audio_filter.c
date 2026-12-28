// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio_filter.h"

enum { AUDIO_FILTER_Q16 = 65536, AUDIO_FILTER_TWO_PI_Q16 = 411775 };

void thumbulator_libretro_audio_filter_init(thumbulator_libretro_audio_filter *filter, uint32_t sample_rate)
{
    if (filter == NULL) return;
    *filter = (thumbulator_libretro_audio_filter){ .sample_rate = sample_rate };
}

void thumbulator_libretro_audio_filter_reset(thumbulator_libretro_audio_filter *filter)
{
    if (filter == NULL) return;
    filter->state[0] = filter->state[1] = 0;
    filter->second_state[0] = filter->second_state[1] = 0;
    filter->state_valid = false;
}

void thumbulator_libretro_audio_filter_configure(thumbulator_libretro_audio_filter *filter,
                                                 thumbulator_audio_filter_settings settings)
{
    uint64_t numerator, denominator;
    if (filter == NULL) return;
    if (filter->cutoff_hz != settings.cutoff_hz || filter->mix_percent != settings.mix_percent)
        filter->state_valid = false;
    if (settings.cutoff_hz == 0 || filter->sample_rate == 0) {
        filter->cutoff_hz = 0;
        filter->alpha_q16 = AUDIO_FILTER_Q16;
    } else {
        numerator = (uint64_t)settings.cutoff_hz * AUDIO_FILTER_TWO_PI_Q16;
        denominator = numerator + (uint64_t)filter->sample_rate * AUDIO_FILTER_Q16;
        filter->cutoff_hz = settings.cutoff_hz;
        filter->alpha_q16 = (uint32_t)(numerator * AUDIO_FILTER_Q16 / denominator);
    }
    filter->mix_percent = settings.mix_percent > 100 ? 100 : settings.mix_percent;
}

void thumbulator_libretro_audio_filter_process(thumbulator_libretro_audio_filter *filter,
                                               const int16_t *input, int16_t *output, size_t frames)
{
    size_t i;
    if (filter == NULL || input == NULL || output == NULL) return;
    if (filter->cutoff_hz == 0 || filter->mix_percent == 0) {
        for (i = 0; i < frames * 2; ++i) {
            output[i] = input[i];
            filter->state[i & 1u] = input[i];
        }
        filter->state_valid = true;
        return;
    }
    for (i = 0; i < frames; ++i) {
        unsigned channel;
        if (!filter->state_valid) {
            filter->state[0] = input[i * 2];
            filter->state[1] = input[i * 2 + 1];
            filter->second_state[0] = filter->state[0];
            filter->second_state[1] = filter->state[1];
            filter->state_valid = true;
        }
        for (channel = 0; channel < 2; ++channel) {
            int32_t dry = input[i * 2 + channel];
            int32_t delta = dry - filter->state[channel];
            int32_t filtered = filter->state[channel] +
                               (int32_t)(((int64_t)delta * filter->alpha_q16) / AUDIO_FILTER_Q16);
            int32_t mixed;
            filter->state[channel] = filtered;
            delta = filtered - filter->second_state[channel];
            filtered = filter->second_state[channel] +
                       (int32_t)(((int64_t)delta * filter->alpha_q16) / AUDIO_FILTER_Q16);
            filter->second_state[channel] = filtered;
            mixed = (dry * (int32_t)(100 - filter->mix_percent) +
                     filtered * (int32_t)filter->mix_percent) / 100;
            output[i * 2 + channel] = (int16_t)mixed;
        }
    }
}
