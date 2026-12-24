// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "thread_bridge.h"
#include "input.h"
#include <string.h>

bool thumbulator_libretro_bridge_init(thumbulator_libretro_bridge *bridge, thumbulator_native_session *session)
{
    if (bridge == NULL || session == NULL) return false;
    memset(bridge, 0, sizeof(*bridge));
    bridge->session = session;
    return true;
}

thumbulator_session_status thumbulator_libretro_bridge_step(thumbulator_libretro_bridge *bridge,
                                                            retro_input_poll_t input_poll,
                                                            retro_input_state_t input_state,
                                                            retro_video_refresh_t video,
                                                            thumbulator_session_state *state,
                                                            thumbulator_native_status *result)
{
    thumbulator_session_status status;
    uint32_t buttons;
    if (bridge == NULL || bridge->session == NULL || input_poll == NULL || input_state == NULL ||
        video == NULL || state == NULL || result == NULL)
        return THUMBULATOR_SESSION_INVALID_ARGUMENT;
    input_poll();
    if (!thumbulator_libretro_buttons(input_state, &buttons)) return THUMBULATOR_SESSION_INVALID_ARGUMENT;
    status = thumbulator_session_state_get(bridge->session, state, result);
    if (status != THUMBULATOR_SESSION_OK) return status;
    if (*state == THUMBULATOR_SESSION_FRAME) {
        thumby_framebuffer frame;
        status = thumbulator_session_take_frame(bridge->session, &frame);
        if (status != THUMBULATOR_SESSION_OK) return status;
        if (!thumby_framebuffer_xrgb8888(&frame, bridge->pixels, THUMBY_WIDTH,
                                         THUMBY_WIDTH * THUMBY_HEIGHT))
            return THUMBULATOR_SESSION_INVALID_ARGUMENT;
    }
    video(bridge->pixels, THUMBY_WIDTH, THUMBY_HEIGHT, THUMBY_WIDTH * sizeof(bridge->pixels[0]));
    if (*state == THUMBULATOR_SESSION_READY || *state == THUMBULATOR_SESSION_FRAME)
        return thumbulator_session_resume(bridge->session, buttons);
    return THUMBULATOR_SESSION_OK;
}
