// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_FIRMWARE_GAME_H
#define THUMBULATOR_FIRMWARE_GAME_H

#include "session.h"

enum { THUMBULATOR_STORAGE_OFFSET = 0xa0000 };

/* Select a safe game name from a frontend path; NULL leaves the default name. */
bool thumbulator_firmware_set_game_path(thumbulator_firmware_session *session, const char *path,
                                       bool use_parent);
/* Stages one game in the session-owned flash. Discard the session on failure. */
int thumbulator_firmware_stage_game(thumbulator_firmware_session *session,
                                   const void *source, size_t size);
/* Restaging rolls back all filesystem changes if it fails. */
int thumbulator_firmware_restage_game(thumbulator_firmware_session *session,
                                     const void *source, size_t size);

#endif
