// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_LIBRETRO_AUDIO_FILTER_H
#define THUMBULATOR_LIBRETRO_AUDIO_FILTER_H

#include "options.h"
#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t sample_rate;
    uint32_t cutoff_hz;
    uint32_t alpha_q16;
    unsigned mix_percent;
    int32_t state[2];
    bool state_valid;
    int32_t second_state[2];
} thumbulator_libretro_audio_filter;

void thumbulator_libretro_audio_filter_init(thumbulator_libretro_audio_filter *filter, uint32_t sample_rate);
void thumbulator_libretro_audio_filter_reset(thumbulator_libretro_audio_filter *filter);
void thumbulator_libretro_audio_filter_configure(thumbulator_libretro_audio_filter *filter,
                                                 thumbulator_audio_filter_settings settings);
void thumbulator_libretro_audio_filter_process(thumbulator_libretro_audio_filter *filter,
                                               const int16_t *input, int16_t *output, size_t frames);

#endif
