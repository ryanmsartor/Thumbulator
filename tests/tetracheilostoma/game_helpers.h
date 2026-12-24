// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_GAME_TEST_HELPERS_H
#define TETRACHEILOSTOMA_GAME_TEST_HELPERS_H

#include "session.h"
#include "file_helpers.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static int wait_for(tetracheilostoma_session *session, tetracheilostoma_session_state expected,
                    tetracheilostoma_status *result)
{
    const struct timespec delay = { 0, 1000000 };
    unsigned i;
    for (i = 0; i < 3000; ++i) {
        tetracheilostoma_session_state state;
        if (tetracheilostoma_session_state_get(session, &state, result) != TETRACHEILOSTOMA_SESSION_OK) return 1;
        if (state == expected) return 0;
        if (state == TETRACHEILOSTOMA_SESSION_FINISHED) {
            fprintf(stderr, "Game ended unexpectedly with status %d\n", (int)*result);
            return 1;
        }
        nanosleep(&delay, NULL);
    }
    return 1;
}

#endif
