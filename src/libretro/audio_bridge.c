// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "audio_bridge.h"
#include <string.h>

bool thumbulator_libretro_audio_init(thumbulator_libretro_audio *audio, uint32_t sample_rate)
{
    if (audio == NULL || sample_rate == 0) return false;
    memset(audio, 0, sizeof(*audio));
    return thumbulator_native_mixer_init(&audio->mixer, sample_rate);
}

thumbulator_libretro_audio_status thumbulator_libretro_audio_push_samples(thumbulator_libretro_audio *audio,
                                                                         const int16_t *samples,
                                                                         size_t frames,
                                                                         retro_audio_sample_batch_t output)
{
    if (audio == NULL || audio->mixer.tone.sample_rate == 0 || output == NULL ||
        (frames != 0 && samples == NULL) || frames > THUMBULATOR_LIBRETRO_AUDIO_CAPACITY)
        return THUMBULATOR_LIBRETRO_AUDIO_INVALID_ARGUMENT;
    if (audio->count != 0) return THUMBULATOR_LIBRETRO_AUDIO_PENDING;
    if (frames != 0) memmove(audio->samples, samples, frames * 2 * sizeof(*samples));
    audio->offset = 0;
    audio->count = frames;
    return thumbulator_libretro_audio_flush(audio, output);
}

thumbulator_libretro_audio_status thumbulator_libretro_audio_flush(thumbulator_libretro_audio *audio,
                                                                  retro_audio_sample_batch_t output)
{
    size_t written;
    if (audio == NULL || audio->mixer.tone.sample_rate == 0 || output == NULL)
        return THUMBULATOR_LIBRETRO_AUDIO_INVALID_ARGUMENT;
    if (audio->count == 0) return THUMBULATOR_LIBRETRO_AUDIO_OK;
    written = output(audio->samples + audio->offset * 2, audio->count);
    if (written > audio->count) return THUMBULATOR_LIBRETRO_AUDIO_INVALID_RESPONSE;
    audio->offset += written;
    audio->count -= written;
    if (audio->count != 0) return THUMBULATOR_LIBRETRO_AUDIO_BACKPRESSURE;
    audio->offset = 0;
    return THUMBULATOR_LIBRETRO_AUDIO_OK;
}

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
