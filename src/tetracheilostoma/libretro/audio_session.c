// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio_bridge.h"

thumbulator_libretro_audio_status thumbulator_libretro_audio_push(thumbulator_libretro_audio *audio,
                                                                 thumbulator_native_session *session,
                                                                 retro_audio_sample_batch_t output,
                                                                 size_t frames,
                                                                 thumbulator_session_status *detail)
{
    if (audio == NULL || audio->mixer.tone.sample_rate == 0 || session == NULL || output == NULL ||
        detail == NULL || frames > THUMBULATOR_LIBRETRO_AUDIO_CAPACITY)
        return THUMBULATOR_LIBRETRO_AUDIO_INVALID_ARGUMENT;
    if (audio->count != 0) return THUMBULATOR_LIBRETRO_AUDIO_PENDING;
    *detail = thumbulator_native_mixer_render(&audio->mixer, session, audio->samples,
                                              frames, THUMBULATOR_LIBRETRO_AUDIO_CAPACITY * 2);
    if (*detail != THUMBULATOR_SESSION_OK) return THUMBULATOR_LIBRETRO_AUDIO_SESSION_ERROR;
    audio->offset = 0;
    audio->count = frames;
    return thumbulator_libretro_audio_flush(audio, output);
}
