// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "mixer.h"

bool thumbulator_native_mixer_init(thumbulator_native_mixer *mixer, uint32_t sample_rate)
{
    return mixer != NULL && thumby_tone_init(&mixer->tone, sample_rate);
}

thumbulator_session_status thumbulator_native_mixer_render(thumbulator_native_mixer *mixer,
                                                            thumbulator_native_session *session,
                                                            int16_t *output, size_t frames, size_t capacity)
{
    size_t i;
    if (mixer == NULL || mixer->tone.sample_rate == 0 || session == NULL ||
        (frames != 0 && output == NULL) || frames > capacity / 2)
        return THUMBULATOR_SESSION_INVALID_ARGUMENT;
    for (i = 0; i < 256; ++i) {
        thumbulator_session_tone event;
        thumbulator_session_status status;
        bool available;
        status = thumbulator_session_take_tone(session, &event, &available);
        if (status != THUMBULATOR_SESSION_OK) return status;
        if (!available) break;
        if (event.stop) {
            if (!thumby_tone_stop(&mixer->tone)) return THUMBULATOR_SESSION_INVALID_ARGUMENT;
        } else if (!thumby_tone_play(&mixer->tone, event.frequency_hz, event.duration_ms)) {
            return THUMBULATOR_SESSION_INVALID_ARGUMENT;
        }
    }
    if (!thumby_tone_render(&mixer->tone, output, frames, capacity))
        return THUMBULATOR_SESSION_INVALID_ARGUMENT;
    return THUMBULATOR_SESSION_OK;
}
