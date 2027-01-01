// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_LIBRETRO_PROCESS_BRIDGE_H
#define THUMBULATOR_LIBRETRO_PROCESS_BRIDGE_H

#include "audio_bridge.h"
#include "process_session.h"
#include "poly_synth.h"

enum { TETRACHEILOSTOMA_LIBRETRO_PWM_AUDIO_CAPACITY = 32768 };

typedef struct {
    tetracheilostoma_process_session *session;
    uint32_t pixels[THUMBY_WIDTH * THUMBY_HEIGHT];
    uint8_t brightness;
    uint32_t clock_rate;
    thumby_tone tone;
    tetracheilostoma_poly_synth poly;
    thumbulator_libretro_audio audio;
    uint16_t pwm_audio[TETRACHEILOSTOMA_LIBRETRO_PWM_AUDIO_CAPACITY];
    tetracheilostoma_process_event pending_audio_event;
    tetracheilostoma_poly_event pending_poly_event;
    size_t pwm_read;
    size_t pwm_count;
    uint32_t pwm_resample_phase;
    int16_t pwm_current_sample;
    bool pwm_stream_active;
    bool has_pending_audio_event;
    bool has_pending_poly_event;
    tetracheilostoma_status result;
    bool has_result;
    retro_netpacket_send_t link_send;
    bool link_connected;
    bool checkpoint_pending;
    bool deterministic;
} tetracheilostoma_libretro_process_bridge;

/* The caller owns the session and must negotiate XRGB8888 video. */
bool tetracheilostoma_libretro_process_bridge_init(tetracheilostoma_libretro_process_bridge *bridge,
                                               tetracheilostoma_process_session *session, uint32_t sample_rate);
/* Polls input, processes up to 256 events, presents the latest frame and
 * resumes when appropriate. Returns errno; it never waits for the worker. */
int tetracheilostoma_libretro_process_bridge_step(tetracheilostoma_libretro_process_bridge *bridge,
                                             retro_input_poll_t input_poll, retro_input_state_t input_state,
                                             retro_video_refresh_t video);
void tetracheilostoma_libretro_process_bridge_request_checkpoint(
    tetracheilostoma_libretro_process_bridge *bridge);
void tetracheilostoma_libretro_process_bridge_link_start(
    tetracheilostoma_libretro_process_bridge *bridge, bool connected,
    retro_netpacket_send_t send);
int tetracheilostoma_libretro_process_bridge_link_receive(
    tetracheilostoma_libretro_process_bridge *bridge, const void *data, size_t length);
int tetracheilostoma_libretro_process_bridge_stop(tetracheilostoma_libretro_process_bridge *bridge);
/* On BACKPRESSURE or INVALID_RESPONSE, flush the retained block before
 * generating another. PENDING means no new block was generated. */
thumbulator_libretro_audio_status tetracheilostoma_libretro_process_bridge_audio(
    tetracheilostoma_libretro_process_bridge *bridge, retro_audio_sample_batch_t output, size_t frames);

#endif
