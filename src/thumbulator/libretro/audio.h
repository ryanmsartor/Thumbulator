// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_FIRMWARE_AUDIO_H
#define THUMBULATOR_FIRMWARE_AUDIO_H

#include "rp2040.h"

typedef struct {
    uint32_t phase;
} thumbulator_firmware_audio;

/* Approximate the GP28 piezo at the pinned firmware's nominal system clock. */
int16_t thumbulator_firmware_audio_sample(thumbulator_firmware_audio *audio, const rp2040 *chip);

#endif
