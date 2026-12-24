// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_FIRMWARE_GAME_H
#define THUMBULATOR_FIRMWARE_GAME_H

#include "firmware_session.h"

/* Stages one game in the session-owned flash. Discard the session on failure. */
int thumbulator_firmware_stage_game(thumbulator_firmware_session *session,
                                   const void *source, size_t size);

#endif
