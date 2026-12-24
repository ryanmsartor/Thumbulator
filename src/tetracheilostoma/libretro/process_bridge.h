// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_LIBRETRO_PROCESS_BRIDGE_H
#define THUMBULATOR_LIBRETRO_PROCESS_BRIDGE_H

#include "audio_bridge.h"
#include "process_session.h"

typedef struct {
    thumbulator_process_session *session;
    uint32_t pixels[THUMBY_WIDTH * THUMBY_HEIGHT];
    thumby_tone tone;
    thumbulator_libretro_audio audio;
    thumbulator_native_status result;
    bool has_result;
} thumbulator_libretro_process_bridge;

/* The caller owns the session and must negotiate XRGB8888 video. */
bool thumbulator_libretro_process_bridge_init(thumbulator_libretro_process_bridge *bridge,
                                               thumbulator_process_session *session, uint32_t sample_rate);
/* Polls input, processes up to 256 events, presents the latest frame and
 * resumes when appropriate. Returns errno; it never waits for the worker. */
int thumbulator_libretro_process_bridge_step(thumbulator_libretro_process_bridge *bridge,
                                             retro_input_poll_t input_poll, retro_input_state_t input_state,
                                             retro_video_refresh_t video);
/* Terminates the worker and discards unsubmitted audio; the caller must reap. */
int thumbulator_libretro_process_bridge_stop(thumbulator_libretro_process_bridge *bridge);
/* On BACKPRESSURE or INVALID_RESPONSE, flush the retained block before
 * generating another. PENDING means no new block was generated. */
thumbulator_libretro_audio_status thumbulator_libretro_process_bridge_audio(
    thumbulator_libretro_process_bridge *bridge, retro_audio_sample_batch_t output, size_t frames);

#endif
