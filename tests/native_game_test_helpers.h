// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_GAME_TEST_HELPERS_H
#define THUMBULATOR_NATIVE_GAME_TEST_HELPERS_H

#include "session.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

static unsigned char *read_file(const char *path, size_t *length)
{
    FILE *file = fopen(path, "rb");
    unsigned char *data;
    long size;
    size_t read_count;
    if (file == NULL) return NULL;
    if (fseek(file, 0, SEEK_END) != 0 || (size = ftell(file)) < 0 ||
        size > 1024 * 1024 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }
    data = malloc(size == 0 ? 1 : (size_t)size);
    if (data == NULL) {
        fclose(file);
        return NULL;
    }
    read_count = fread(data, 1, (size_t)size, file);
    if (fclose(file) != 0 || read_count != (size_t)size) {
        free(data);
        return NULL;
    }
    *length = (size_t)size;
    return data;
}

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
