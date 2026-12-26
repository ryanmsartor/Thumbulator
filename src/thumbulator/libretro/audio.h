// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_FIRMWARE_AUDIO_H
#define THUMBULATOR_FIRMWARE_AUDIO_H

#include "rp2040.h"
#include "../../shared/libretro/options.h"

typedef struct {
    uint32_t phase;
    uint64_t increment;
    uint32_t period;
    uint32_t compare;
    uint32_t pwm_control;
    uint32_t pwm_divider;
    uint32_t gpio_ctrl;
    bool cache_valid;
    bool hle_frame_valid;
    bool hle_configured;
    bool hle_output_enabled;
    bool hle_invert;
    uint32_t hle_sample_index;
} thumbulator_firmware_audio;

/* Approximate the GP28 piezo at the pinned firmware's nominal system clock. */
void thumbulator_firmware_audio_begin_frame(thumbulator_firmware_audio *audio);
int16_t thumbulator_firmware_audio_sample(thumbulator_firmware_audio *audio, const rp2040 *chip,
                                          thumbulator_audio_model model);

#endif
