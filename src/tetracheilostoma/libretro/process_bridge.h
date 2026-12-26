// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_LIBRETRO_PROCESS_BRIDGE_H
#define THUMBULATOR_LIBRETRO_PROCESS_BRIDGE_H

#include "audio_bridge.h"
#include "process_session.h"

enum { TETRACHEILOSTOMA_LIBRETRO_PWM_AUDIO_CAPACITY = 32768 };

typedef struct {
    tetracheilostoma_process_session *session;
    uint32_t pixels[THUMBY_WIDTH * THUMBY_HEIGHT];
    thumby_tone tone;
    thumbulator_libretro_audio audio;
    uint16_t pwm_audio[TETRACHEILOSTOMA_LIBRETRO_PWM_AUDIO_CAPACITY];
    tetracheilostoma_process_event pending_audio_event;
    size_t pwm_read;
    size_t pwm_count;
    uint32_t pwm_resample_phase;
    int16_t pwm_current_sample;
    bool pwm_stream_active;
    bool has_pending_audio_event;
    uint64_t stale_audio_samples;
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
void tetracheilostoma_libretro_process_bridge_discard_stale_audio(
    tetracheilostoma_libretro_process_bridge *bridge, uint64_t samples);
/* Terminates the worker and discards unsubmitted audio; the caller must reap. */
int tetracheilostoma_libretro_process_bridge_stop(tetracheilostoma_libretro_process_bridge *bridge);
/* On BACKPRESSURE or INVALID_RESPONSE, flush the retained block before
 * generating another. PENDING means no new block was generated. */
thumbulator_libretro_audio_status tetracheilostoma_libretro_process_bridge_audio(
    tetracheilostoma_libretro_process_bridge *bridge, retro_audio_sample_batch_t output, size_t frames);

#endif
