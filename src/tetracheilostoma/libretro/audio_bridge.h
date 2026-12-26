// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_LIBRETRO_AUDIO_BRIDGE_H
#define THUMBULATOR_LIBRETRO_AUDIO_BRIDGE_H

#include "libretro.h"
#include "audio_filter.h"
#include "mixer.h"

enum { THUMBULATOR_LIBRETRO_AUDIO_CAPACITY = 2048 };

typedef enum {
    THUMBULATOR_LIBRETRO_AUDIO_OK,
    THUMBULATOR_LIBRETRO_AUDIO_BACKPRESSURE,
    THUMBULATOR_LIBRETRO_AUDIO_PENDING,
    THUMBULATOR_LIBRETRO_AUDIO_INVALID_ARGUMENT,
    THUMBULATOR_LIBRETRO_AUDIO_SESSION_ERROR,
    THUMBULATOR_LIBRETRO_AUDIO_INVALID_RESPONSE
} thumbulator_libretro_audio_status;

typedef struct {
    tetracheilostoma_mixer mixer;
    thumbulator_libretro_audio_filter *filter;
    int16_t samples[THUMBULATOR_LIBRETRO_AUDIO_CAPACITY * 2];
    size_t offset;
    size_t count;
    bool filter_applied;
} thumbulator_libretro_audio;

bool thumbulator_libretro_audio_init(thumbulator_libretro_audio *audio, uint32_t sample_rate);
void thumbulator_libretro_audio_set_filter(thumbulator_libretro_audio *audio,
                                           thumbulator_libretro_audio_filter *filter);
/* Copies a block into the adapter; PENDING means no samples were consumed. */
thumbulator_libretro_audio_status thumbulator_libretro_audio_push_samples(thumbulator_libretro_audio *audio,
                                                                         const int16_t *samples,
                                                                         size_t frames,
                                                                         retro_audio_sample_batch_t output);
/* Flush submits pending frames once. BACKPRESSURE means some remain.
 * A callback returning more than offered is reported as INVALID_RESPONSE. */
thumbulator_libretro_audio_status thumbulator_libretro_audio_flush(thumbulator_libretro_audio *audio,
                                                                  retro_audio_sample_batch_t output);
/* Push generates one block only if no frames are pending. PENDING means no
 * block was generated; flush and retry. BACKPRESSURE means the block was
 * generated and its remainder must be flushed, not pushed again. An
 * INVALID_RESPONSE after generation also leaves the block pending.
 * On SESSION_ERROR, detail contains the session status. */
thumbulator_libretro_audio_status thumbulator_libretro_audio_push(thumbulator_libretro_audio *audio,
                                                                 tetracheilostoma_session *session,
                                                                 retro_audio_sample_batch_t output,
                                                                 size_t frames,
                                                                 tetracheilostoma_session_status *detail);

#endif
