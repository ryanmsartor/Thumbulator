// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "native_game_test_helpers.h"

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(int argc, char **argv)
{
    thumbulator_native_session *session;
    thumbulator_native_status result;
    thumby_framebuffer frame;
    unsigned char *source;
    size_t length;
    int pixel;
    CHECK(argc == 2);
    source = read_file(argv[1], &length);
    CHECK(source != NULL);
    CHECK(thumbulator_session_create(argv[1], (const char *)source, length, &session) == THUMBULATOR_SESSION_OK);
    free(source);
    CHECK(thumbulator_session_resume(session, 0) == THUMBULATOR_SESSION_OK);
    CHECK(wait_for(session, THUMBULATOR_SESSION_FRAME, &result) == 0);
    CHECK(thumbulator_session_take_frame(session, &frame) == THUMBULATOR_SESSION_OK);
    CHECK(thumby_framebuffer_get(&frame, 0, 7, &pixel) && pixel == 1);
    CHECK(thumby_framebuffer_get(&frame, 2, 7, &pixel) && pixel == 0);
    CHECK(thumbulator_session_resume(session, 0) == THUMBULATOR_SESSION_OK);
    CHECK(wait_for(session, THUMBULATOR_SESSION_FRAME, &result) == 0);
    CHECK(thumbulator_session_take_frame(session, &frame) == THUMBULATOR_SESSION_OK);
    CHECK(thumby_framebuffer_get(&frame, 20, 12, &pixel) && pixel == 1);
    CHECK(thumby_framebuffer_get(&frame, 23, 12, &pixel) && pixel == 0);
    CHECK(thumby_framebuffer_get(&frame, 71, 39, &pixel) && pixel == 1);
    CHECK(thumbulator_session_stop(session) == THUMBULATOR_SESSION_OK);
    CHECK(wait_for(session, THUMBULATOR_SESSION_FINISHED, &result) == 0);
    CHECK(result == THUMBULATOR_NATIVE_INTERRUPTED);
    CHECK(thumbulator_session_destroy(session) == THUMBULATOR_SESSION_OK);
    return 0;
}
