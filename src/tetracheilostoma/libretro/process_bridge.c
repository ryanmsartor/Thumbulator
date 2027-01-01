// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "process_bridge.h"
#include "input.h"
#include "worker_clock.h"
#include <errno.h>
#include <string.h>

enum { TETRACHEILOSTOMA_LIBRETRO_PWM_SAMPLE_RATE = 8000 };

static bool valid_pwm_audio_event(const tetracheilostoma_process_event *event)
{
    return event->type == TETRACHEILOSTOMA_PROCESS_AUDIO && event->length != 0 &&
           event->length % 2 == 0 && event->length / 2 <= TETRACHEILOSTOMA_PROCESS_AUDIO_SAMPLES;
}

static bool enqueue_pwm_audio(tetracheilostoma_libretro_process_bridge *bridge,
                              const tetracheilostoma_process_event *event)
{
    size_t samples = event->length / 2, i;
    if (!valid_pwm_audio_event(event) ||
        samples > TETRACHEILOSTOMA_LIBRETRO_PWM_AUDIO_CAPACITY - bridge->pwm_count) return false;
    for (i = 0; i < samples; ++i) {
        size_t index = (bridge->pwm_read + bridge->pwm_count + i) %
                       TETRACHEILOSTOMA_LIBRETRO_PWM_AUDIO_CAPACITY;
        bridge->pwm_audio[index] = (uint16_t)event->payload[2 * i] |
                                   (uint16_t)event->payload[2 * i + 1] << 8;
    }
    bridge->pwm_count += samples;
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
    bridge->brightness = 127;
    bridge->clock_rate = TETRACHEILOSTOMA_CLOCK_ONE;
    bridge->deterministic = true;
    return thumby_tone_init(&bridge->tone, sample_rate) &&
           tetracheilostoma_poly_init(&bridge->poly, sample_rate) &&
           thumbulator_libretro_audio_init(&bridge->audio, sample_rate);
}

int tetracheilostoma_libretro_process_bridge_step(tetracheilostoma_libretro_process_bridge *bridge,
                                             retro_input_poll_t input_poll, retro_input_state_t input_state,
                                             retro_video_refresh_t video)
{
    tetracheilostoma_process_state state;
    uint32_t buttons;
    unsigned i;
    uint32_t replay_buttons = 0, replay_rate = 0;
    bool replay_available = false;
    if (bridge == NULL || bridge->session == NULL || input_poll == NULL || input_state == NULL || video == NULL)
        return EINVAL;
    state = tetracheilostoma_process_session_state(bridge->session);
    if (!bridge->checkpoint_pending &&
        (state == TETRACHEILOSTOMA_PROCESS_READY ||
         state == TETRACHEILOSTOMA_PROCESS_FRAME_READY) &&
        !tetracheilostoma_process_session_replay_next(
            bridge->session, &replay_buttons, &replay_rate, &replay_available))
        return EINVAL;
    if (replay_available) {
        buttons = replay_buttons;
        bridge->clock_rate = replay_rate;
    } else {
        input_poll();
        if (!thumbulator_libretro_buttons(input_state, &buttons)) return EINVAL;
    }
    if (tetracheilostoma_process_session_set_control(bridge->session, buttons, bridge->clock_rate) != 0) return EINVAL;
    if (bridge->has_pending_poly_event) {
        if (bridge->poly.count == TETRACHEILOSTOMA_POLY_QUEUE) goto present;
        if (!tetracheilostoma_poly_enqueue(&bridge->poly, &bridge->pending_poly_event)) return EPROTO;
        bridge->has_pending_poly_event = false;
    }
    if (bridge->has_pending_audio_event) {
        size_t pending_samples = bridge->pending_audio_event.length / 2;
        if (!valid_pwm_audio_event(&bridge->pending_audio_event)) return EPROTO;
        if (pending_samples > TETRACHEILOSTOMA_LIBRETRO_PWM_AUDIO_CAPACITY - bridge->pwm_count)
            goto present;
        if (!enqueue_pwm_audio(bridge, &bridge->pending_audio_event)) return EPROTO;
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
            if (!valid_pwm_audio_event(&event)) return EPROTO;
            if (event.length / 2 > TETRACHEILOSTOMA_LIBRETRO_PWM_AUDIO_CAPACITY - bridge->pwm_count) {
                bridge->pending_audio_event = event;
                bridge->has_pending_audio_event = true;
                break;
            }
            if (!enqueue_pwm_audio(bridge, &event)) return EPROTO;
        } else if (event.type == TETRACHEILOSTOMA_PROCESS_POLY) {
            tetracheilostoma_poly_event poly = {
                (uint64_t)tetracheilostoma_process_get_u32(event.payload) |
                    (uint64_t)tetracheilostoma_process_get_u32(event.payload + 4) << 32,
                tetracheilostoma_process_get_u32(event.payload + 8),
                tetracheilostoma_process_get_u32(event.payload + 12),
                tetracheilostoma_process_get_u32(event.payload + 16),
                tetracheilostoma_process_get_u32(event.payload + 20)
            };
            if (bridge->poly.count == TETRACHEILOSTOMA_POLY_QUEUE) {
                bridge->pending_poly_event = poly;
                bridge->has_pending_poly_event = true;
                break;
            }
            if (!tetracheilostoma_poly_enqueue(&bridge->poly, &poly)) return EPROTO;
        } else if (event.type == TETRACHEILOSTOMA_PROCESS_LINK_SEND) {
            uint8_t packet[516];
            if (event.length > 512) return EPROTO;
            packet[0] = 0x54;
            packet[1] = 0x4c;
            packet[2] = (uint8_t)event.length;
            packet[3] = (uint8_t)(event.length >> 8);
            memcpy(packet + 4, event.payload, event.length);
            if (bridge->link_connected && bridge->link_send != NULL)
                bridge->link_send(RETRO_NETPACKET_RELIABLE | RETRO_NETPACKET_FLUSH_HINT,
                                  packet, event.length + 4,
                                  RETRO_NETPACKET_BROADCAST);
        } else if (event.type == TETRACHEILOSTOMA_PROCESS_THREAD_STATUS) {
            if (event.length != 4) return EPROTO;
            bridge->deterministic =
                tetracheilostoma_process_get_u32(event.payload) == 0;
        } else if (event.type == TETRACHEILOSTOMA_PROCESS_BRIGHTNESS) {
            if (event.payload[0] > 127) return EPROTO;
            bridge->brightness = event.payload[0];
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
    if ((state == TETRACHEILOSTOMA_PROCESS_READY ||
         state == TETRACHEILOSTOMA_PROCESS_FRAME_READY) &&
        !bridge->checkpoint_pending &&
        !tetracheilostoma_process_session_replay_exhausted(bridge->session))
        return tetracheilostoma_process_session_resume_at_rate(bridge->session, buttons, bridge->clock_rate);
    if (bridge->checkpoint_pending &&
        (state == TETRACHEILOSTOMA_PROCESS_READY ||
         state == TETRACHEILOSTOMA_PROCESS_FRAME_READY))
        bridge->checkpoint_pending = false;
    return 0;
}

void tetracheilostoma_libretro_process_bridge_request_checkpoint(
    tetracheilostoma_libretro_process_bridge *bridge)
{
    if (bridge != NULL) bridge->checkpoint_pending = true;
}

void tetracheilostoma_libretro_process_bridge_link_start(
    tetracheilostoma_libretro_process_bridge *bridge, bool connected,
    retro_netpacket_send_t send)
{
    if (bridge == NULL || bridge->session == NULL) return;
    bridge->link_connected = connected;
    bridge->link_send = send;
    (void)tetracheilostoma_process_session_link_status(bridge->session, connected);
}

int tetracheilostoma_libretro_process_bridge_link_receive(
    tetracheilostoma_libretro_process_bridge *bridge, const void *data, size_t length)
{
    const uint8_t *packet = data;
    size_t payload_length;
    if (bridge == NULL || bridge->session == NULL || packet == NULL || length < 4 ||
        packet[0] != 0x54 || packet[1] != 0x4c) return EINVAL;
    payload_length = (size_t)packet[2] | (size_t)packet[3] << 8;
    if (payload_length > 512 || payload_length + 4 != length) return EPROTO;
    return tetracheilostoma_process_session_link_receive(
        bridge->session, packet + 4, payload_length);
}

int tetracheilostoma_libretro_process_bridge_stop(tetracheilostoma_libretro_process_bridge *bridge)
{
    int error;
    if (bridge == NULL || bridge->session == NULL) return EINVAL;
    error = tetracheilostoma_process_session_stop(bridge->session);
    if (error != 0) return error;
    if (!thumby_tone_stop(&bridge->tone)) return EINVAL;
    if (!tetracheilostoma_poly_init(&bridge->poly, bridge->tone.sample_rate)) return EINVAL;
    bridge->has_pending_poly_event = false;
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
    } else if (!thumby_tone_render(&bridge->tone, samples, frames, THUMBULATOR_LIBRETRO_AUDIO_CAPACITY * 2))
        return THUMBULATOR_LIBRETRO_AUDIO_INVALID_ARGUMENT;
    tetracheilostoma_poly_render(&bridge->poly, samples, frames);
    return thumbulator_libretro_audio_push_samples(&bridge->audio, samples, frames, output);
}
