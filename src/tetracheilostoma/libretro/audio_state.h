// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_LIBRETRO_AUDIO_STATE_H
#define THUMBULATOR_LIBRETRO_AUDIO_STATE_H

#include "audio_bridge.h"

enum { THUMBULATOR_LIBRETRO_AUDIO_STATE_SIZE = 60 + THUMBULATOR_LIBRETRO_AUDIO_CAPACITY * 4 };

/* The buffer must not overlap tone or audio. A failed operation changes no output.
 * Loading requires both destination tones to be initialized at the saved rate. */
bool tetracheilostoma_libretro_audio_state_save(const thumby_tone *tone, const thumbulator_libretro_audio *audio,
                                          uint8_t *data, size_t size);
bool tetracheilostoma_libretro_audio_state_load(thumby_tone *tone, thumbulator_libretro_audio *audio,
                                          const uint8_t *data, size_t size);

#endif
