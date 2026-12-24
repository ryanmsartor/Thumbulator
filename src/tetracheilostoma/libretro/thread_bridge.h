// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_LIBRETRO_BRIDGE_H
#define THUMBULATOR_LIBRETRO_BRIDGE_H

#include "libretro.h"
#include "session.h"

typedef struct {
    tetracheilostoma_session *session;
    uint32_t pixels[THUMBY_WIDTH * THUMBY_HEIGHT];
} thumbulator_libretro_bridge;

/* The caller owns the session and must serialize all calls on it. */
bool thumbulator_libretro_bridge_init(thumbulator_libretro_bridge *bridge, tetracheilostoma_session *session);
/* Nonblocking; returns the observed state before any resume. Video is XRGB8888.
 * The host must negotiate that pixel format before calling this function. */
tetracheilostoma_session_status thumbulator_libretro_bridge_step(thumbulator_libretro_bridge *bridge,
                                                            retro_input_poll_t input_poll,
                                                            retro_input_state_t input_state,
                                                            retro_video_refresh_t video,
                                                            tetracheilostoma_session_state *state,
                                                            tetracheilostoma_status *result);

#endif
