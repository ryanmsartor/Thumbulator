// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_MIXER_H
#define THUMBULATOR_NATIVE_MIXER_H

#include "session.h"
#include "tone.h"

typedef struct {
    thumby_tone tone;
} thumbulator_native_mixer;

bool thumbulator_native_mixer_init(thumbulator_native_mixer *mixer, uint32_t sample_rate);
/* Consumes up to 256 queued events, then writes interleaved stereo PCM.
 * Events are applied in order before rendering; they have no timestamps. */
thumbulator_session_status thumbulator_native_mixer_render(thumbulator_native_mixer *mixer,
                                                            thumbulator_native_session *session,
                                                            int16_t *output, size_t frames, size_t capacity);

#endif
