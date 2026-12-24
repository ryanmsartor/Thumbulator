// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_MIXER_H
#define TETRACHEILOSTOMA_MIXER_H

#include "session.h"
#include "tone.h"

typedef struct {
    thumby_tone tone;
} tetracheilostoma_mixer;

bool tetracheilostoma_mixer_init(tetracheilostoma_mixer *mixer, uint32_t sample_rate);
/* Consumes up to 256 queued events, then writes interleaved stereo PCM.
 * Events are applied in order before rendering; they have no timestamps. */
tetracheilostoma_session_status tetracheilostoma_mixer_render(tetracheilostoma_mixer *mixer,
                                                            tetracheilostoma_session *session,
                                                            int16_t *output, size_t frames, size_t capacity);

#endif
