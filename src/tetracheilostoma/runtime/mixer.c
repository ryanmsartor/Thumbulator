// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "mixer.h"

bool tetracheilostoma_mixer_init(tetracheilostoma_mixer *mixer, uint32_t sample_rate)
{
    return mixer != NULL && thumby_tone_init(&mixer->tone, sample_rate);
}

tetracheilostoma_session_status tetracheilostoma_mixer_render(tetracheilostoma_mixer *mixer,
                                                            tetracheilostoma_session *session,
                                                            int16_t *output, size_t frames, size_t capacity)
{
    size_t i;
    if (mixer == NULL || mixer->tone.sample_rate == 0 || session == NULL ||
        (frames != 0 && output == NULL) || frames > capacity / 2)
        return TETRACHEILOSTOMA_SESSION_INVALID_ARGUMENT;
    for (i = 0; i < 256; ++i) {
        tetracheilostoma_session_tone event;
        tetracheilostoma_session_status status;
        bool available;
        status = tetracheilostoma_session_take_tone(session, &event, &available);
        if (status != TETRACHEILOSTOMA_SESSION_OK) return status;
        if (!available) break;
        if (event.stop) {
            if (!thumby_tone_stop(&mixer->tone)) return TETRACHEILOSTOMA_SESSION_INVALID_ARGUMENT;
        } else if (!thumby_tone_play(&mixer->tone, event.frequency_hz, event.duration_ms)) {
            return TETRACHEILOSTOMA_SESSION_INVALID_ARGUMENT;
        }
    }
    if (!thumby_tone_render(&mixer->tone, output, frames, capacity))
        return TETRACHEILOSTOMA_SESSION_INVALID_ARGUMENT;
    return TETRACHEILOSTOMA_SESSION_OK;
}
