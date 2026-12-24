// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "process_bridge.h"
#include "input.h"
#include <errno.h>
#include <string.h>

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
    video(bridge->pixels, THUMBY_WIDTH, THUMBY_HEIGHT, THUMBY_WIDTH * sizeof(bridge->pixels[0]));
    state = tetracheilostoma_process_session_state(bridge->session);
    if (state == TETRACHEILOSTOMA_PROCESS_READY || state == TETRACHEILOSTOMA_PROCESS_FRAME_READY)
        return tetracheilostoma_process_session_resume(bridge->session, buttons);
    return 0;
}

int tetracheilostoma_libretro_process_bridge_stop(tetracheilostoma_libretro_process_bridge *bridge)
{
    int error;
    if (bridge == NULL || bridge->session == NULL) return EINVAL;
    error = tetracheilostoma_process_session_stop(bridge->session);
    if (error != 0) return error;
    if (!thumby_tone_stop(&bridge->tone)) return EINVAL;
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
    if (!thumby_tone_render(&bridge->tone, samples, frames, THUMBULATOR_LIBRETRO_AUDIO_CAPACITY * 2))
        return THUMBULATOR_LIBRETRO_AUDIO_INVALID_ARGUMENT;
    return thumbulator_libretro_audio_push_samples(&bridge->audio, samples, frames, output);
}
