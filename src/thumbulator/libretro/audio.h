// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_FIRMWARE_AUDIO_H
#define THUMBULATOR_FIRMWARE_AUDIO_H

#include "rp2040.h"

typedef struct {
    uint32_t phase;
    uint64_t increment;
    uint64_t clock_revision;
    uint32_t period;
    uint32_t compare;
    uint32_t pwm_control;
    uint32_t pwm_divider;
    uint32_t gpio_ctrl;
    bool cache_valid;
    uint32_t hle_flags;
    uint32_t hle_threshold;
} thumbulator_firmware_audio;

/* Approximate the GP28 piezo using the configured system clock. */
int16_t thumbulator_firmware_audio_sample(thumbulator_firmware_audio *audio, const rp2040 *chip);
void thumbulator_firmware_audio_fill_hle(thumbulator_firmware_audio *audio, const rp2040 *chip,
                                         int16_t *samples, size_t frames);

#endif
