// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_LIBRETRO_PROCESS_BRIDGE_H
#define THUMBULATOR_LIBRETRO_PROCESS_BRIDGE_H

#include "audio_bridge.h"
#include "process_session.h"

typedef struct {
    tetracheilostoma_process_session *session;
    uint32_t pixels[THUMBY_WIDTH * THUMBY_HEIGHT];
    thumby_tone tone;
    thumbulator_libretro_audio audio;
    tetracheilostoma_status result;
    bool has_result;
} tetracheilostoma_libretro_process_bridge;

/* The caller owns the session and must negotiate XRGB8888 video. */
bool tetracheilostoma_libretro_process_bridge_init(tetracheilostoma_libretro_process_bridge *bridge,
                                               tetracheilostoma_process_session *session, uint32_t sample_rate);
/* Polls input, processes up to 256 events, presents the latest frame and
 * resumes when appropriate. Returns errno; it never waits for the worker. */
int tetracheilostoma_libretro_process_bridge_step(tetracheilostoma_libretro_process_bridge *bridge,
                                             retro_input_poll_t input_poll, retro_input_state_t input_state,
                                             retro_video_refresh_t video);
/* Terminates the worker and discards unsubmitted audio; the caller must reap. */
int tetracheilostoma_libretro_process_bridge_stop(tetracheilostoma_libretro_process_bridge *bridge);
/* On BACKPRESSURE or INVALID_RESPONSE, flush the retained block before
 * generating another. PENDING means no new block was generated. */
thumbulator_libretro_audio_status tetracheilostoma_libretro_process_bridge_audio(
    tetracheilostoma_libretro_process_bridge *bridge, retro_audio_sample_batch_t output, size_t frames);

#endif
