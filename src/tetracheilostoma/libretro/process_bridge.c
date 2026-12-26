// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "process_bridge.h"
#include "input.h"
#include <errno.h>
#include <string.h>

enum { TETRACHEILOSTOMA_LIBRETRO_PWM_SAMPLE_RATE = 8000 };

static bool valid_pwm_audio_event(const tetracheilostoma_process_event *event)
{
    return event->type == TETRACHEILOSTOMA_PROCESS_AUDIO && event->length != 0 &&
           event->length % 2 == 0 && event->length / 2 <= TETRACHEILOSTOMA_PROCESS_AUDIO_SAMPLES;
}

static bool enqueue_pwm_audio(tetracheilostoma_libretro_process_bridge *bridge,
                              const tetracheilostoma_process_event *event, size_t skip_samples)
{
    size_t samples = event->length / 2, i;
    if (!valid_pwm_audio_event(event) ||
        skip_samples > samples || samples - skip_samples >
        TETRACHEILOSTOMA_LIBRETRO_PWM_AUDIO_CAPACITY - bridge->pwm_count) return false;
    for (i = skip_samples; i < samples; ++i) {
        size_t index = (bridge->pwm_read + bridge->pwm_count + i - skip_samples) %
                       TETRACHEILOSTOMA_LIBRETRO_PWM_AUDIO_CAPACITY;
        bridge->pwm_audio[index] = (uint16_t)event->payload[2 * i] |
                                   (uint16_t)event->payload[2 * i + 1] << 8;
    }
    bridge->pwm_count += samples - skip_samples;
    bridge->pwm_stream_active = true;
    return true;
}

static bool next_pwm_sample(tetracheilostoma_libretro_process_bridge *bridge, int16_t *sample)
{
    int32_t centered;
    if (bridge->pwm_count == 0) return false;
    centered = (int32_t)bridge->pwm_audio[bridge->pwm_read] - 32768;
    bridge->pwm_read = (bridge->pwm_read + 1) % TETRACHEILOSTOMA_LIBRETRO_PWM_AUDIO_CAPACITY;
    --bridge->pwm_count;
    *sample = (int16_t)(centered / 4);
    return true;
}

bool tetracheilostoma_libretro_process_bridge_init(tetracheilostoma_libretro_process_bridge *bridge,
                                               tetracheilostoma_process_session *session, uint32_t sample_rate)
{
    if (bridge == NULL || session == NULL || sample_rate == 0) return false;
    memset(bridge, 0, sizeof(*bridge));
    bridge->session = session;
    return thumby_tone_init(&bridge->tone, sample_rate) &&
           thumbulator_libretro_audio_init(&bridge->audio, sample_rate);
}

int tetracheilostoma_libretro_process_bridge_step(tetracheilostoma_libretro_process_bridge *bridge,
                                             retro_input_poll_t input_poll, retro_input_state_t input_state,
                                             retro_video_refresh_t video)
{
    tetracheilostoma_process_state state;
    uint32_t buttons;
    unsigned i;
    if (bridge == NULL || bridge->session == NULL || input_poll == NULL || input_state == NULL || video == NULL)
        return EINVAL;
    input_poll();
    if (!thumbulator_libretro_buttons(input_state, &buttons)) return EINVAL;
    if (bridge->has_pending_audio_event) {
        size_t pending_samples = bridge->pending_audio_event.length / 2;
        if (!valid_pwm_audio_event(&bridge->pending_audio_event)) return EPROTO;
        if (pending_samples > TETRACHEILOSTOMA_LIBRETRO_PWM_AUDIO_CAPACITY - bridge->pwm_count)
            goto present;
        if (!enqueue_pwm_audio(bridge, &bridge->pending_audio_event, 0)) return EPROTO;
        bridge->has_pending_audio_event = false;
    }
    for (i = 0; i < 256; ++i) {
        tetracheilostoma_process_event event;
        bool available;
        int error = tetracheilostoma_process_session_pump(bridge->session, &event, &available);
        if (error != 0) return error;
        if (!available) break;
        if (event.type == TETRACHEILOSTOMA_PROCESS_TONE) {
            bool success = event.payload[0] ?
                thumby_tone_stop(&bridge->tone) :
                thumby_tone_play(&bridge->tone, tetracheilostoma_process_get_u32(event.payload + 1),
                                 tetracheilostoma_process_get_u32(event.payload + 5));
            if (!success) return EPROTO;
            if (event.payload[0]) {
                bridge->pwm_stream_active = false;
                bridge->pwm_read = bridge->pwm_count = 0;
                bridge->pwm_resample_phase = 0;
                bridge->pwm_current_sample = 0;
            }
        } else if (event.type == TETRACHEILOSTOMA_PROCESS_AUDIO) {
            size_t samples = event.length / 2;
            size_t skip = bridge->stale_audio_samples < samples ?
                          (size_t)bridge->stale_audio_samples : samples;
            if (!valid_pwm_audio_event(&event)) return EPROTO;
            bridge->stale_audio_samples -= skip;
            if (skip == samples) continue;
            if (samples - skip > TETRACHEILOSTOMA_LIBRETRO_PWM_AUDIO_CAPACITY - bridge->pwm_count) {
                bridge->pending_audio_event = event;
                bridge->has_pending_audio_event = true;
                /* Preserve how much of this event still needs to be discarded. */
                bridge->pending_audio_event.length -= (uint32_t)(skip * 2);
                if (skip != 0)
                    memmove(bridge->pending_audio_event.payload,
                            bridge->pending_audio_event.payload + skip * 2,
                            bridge->pending_audio_event.length);
                break;
            }
            if (!enqueue_pwm_audio(bridge, &event, skip)) return EPROTO;
        } else if (event.type == TETRACHEILOSTOMA_PROCESS_FRAME) {
            thumby_framebuffer frame;
            memcpy(frame.pixels, event.payload, THUMBY_FRAMEBUFFER_SIZE);
            memcpy(frame.shading, event.payload + THUMBY_FRAMEBUFFER_SIZE, THUMBY_FRAMEBUFFER_SIZE);
            if (!thumby_framebuffer_xrgb8888(&frame, bridge->pixels, THUMBY_WIDTH,
                                             THUMBY_WIDTH * THUMBY_HEIGHT)) return EPROTO;
            break;
        } else if (event.type == TETRACHEILOSTOMA_PROCESS_FINISH) {
            bridge->result = (tetracheilostoma_status)tetracheilostoma_process_get_u32(event.payload);
            bridge->has_result = true;
            break;
        }
    }
present:
    video(bridge->pixels, THUMBY_WIDTH, THUMBY_HEIGHT, THUMBY_WIDTH * sizeof(bridge->pixels[0]));
    state = tetracheilostoma_process_session_state(bridge->session);
    if (state == TETRACHEILOSTOMA_PROCESS_READY || state == TETRACHEILOSTOMA_PROCESS_FRAME_READY)
        return tetracheilostoma_process_session_resume(bridge->session, buttons);
    return 0;
}

void tetracheilostoma_libretro_process_bridge_discard_stale_audio(
    tetracheilostoma_libretro_process_bridge *bridge, uint64_t samples)
{
    if (bridge == NULL) return;
    bridge->pwm_read = bridge->pwm_count = 0;
    bridge->pwm_resample_phase = 0;
    bridge->pwm_current_sample = 0;
    bridge->pwm_stream_active = false;
    bridge->has_pending_audio_event = false;
    bridge->stale_audio_samples = 0;
    bridge->stale_audio_samples = samples;
    bridge->audio.count = 0;
    bridge->audio.offset = 0;
    bridge->audio.filter_applied = false;
}

int tetracheilostoma_libretro_process_bridge_stop(tetracheilostoma_libretro_process_bridge *bridge)
{
    int error;
    if (bridge == NULL || bridge->session == NULL) return EINVAL;
    error = tetracheilostoma_process_session_stop(bridge->session);
    if (error != 0) return error;
    if (!thumby_tone_stop(&bridge->tone)) return EINVAL;
    bridge->pwm_stream_active = false;
    bridge->has_pending_audio_event = false;
    bridge->pwm_read = bridge->pwm_count = 0;
    bridge->pwm_resample_phase = 0;
    bridge->pwm_current_sample = 0;
    bridge->audio.count = 0;
    bridge->audio.offset = 0;
    return 0;
}

thumbulator_libretro_audio_status tetracheilostoma_libretro_process_bridge_audio(
    tetracheilostoma_libretro_process_bridge *bridge, retro_audio_sample_batch_t output, size_t frames)
{
    int16_t samples[THUMBULATOR_LIBRETRO_AUDIO_CAPACITY * 2];
    if (bridge == NULL || bridge->session == NULL || bridge->tone.sample_rate == 0 || output == NULL ||
        frames > THUMBULATOR_LIBRETRO_AUDIO_CAPACITY)
        return THUMBULATOR_LIBRETRO_AUDIO_INVALID_ARGUMENT;
    if (bridge->audio.count != 0) return THUMBULATOR_LIBRETRO_AUDIO_PENDING;
    if (bridge->pwm_stream_active) {
        size_t i;
        for (i = 0; i < frames; ++i) {
            int16_t next;
            if (bridge->pwm_resample_phase == 0 && next_pwm_sample(bridge, &next))
                bridge->pwm_current_sample = next;
            samples[2 * i] = bridge->pwm_current_sample;
            samples[2 * i + 1] = bridge->pwm_current_sample;
            bridge->pwm_resample_phase += TETRACHEILOSTOMA_LIBRETRO_PWM_SAMPLE_RATE;
            if (bridge->pwm_resample_phase >= bridge->tone.sample_rate)
                bridge->pwm_resample_phase -= bridge->tone.sample_rate;
        }
        return thumbulator_libretro_audio_push_samples(&bridge->audio, samples, frames, output);
    }
    if (!thumby_tone_render(&bridge->tone, samples, frames, THUMBULATOR_LIBRETRO_AUDIO_CAPACITY * 2))
        return THUMBULATOR_LIBRETRO_AUDIO_INVALID_ARGUMENT;
    return thumbulator_libretro_audio_push_samples(&bridge->audio, samples, frames, output);
}
