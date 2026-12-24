// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_GAME_TEST_HELPERS_H
#define THUMBULATOR_NATIVE_GAME_TEST_HELPERS_H

#include "session.h"
#include "native_test_file.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static int wait_for(thumbulator_native_session *session, thumbulator_session_state expected,
                    thumbulator_native_status *result)
{
    const struct timespec delay = { 0, 1000000 };
    unsigned i;
    for (i = 0; i < 3000; ++i) {
        thumbulator_session_state state;
        if (thumbulator_session_state_get(session, &state, result) != THUMBULATOR_SESSION_OK) return 1;
        if (state == expected) return 0;
        if (state == THUMBULATOR_SESSION_FINISHED) {
            fprintf(stderr, "Game ended unexpectedly with status %d\n", (int)*result);
            return 1;
        }
        nanosleep(&delay, NULL);
    }
    return 1;
}

#endif
