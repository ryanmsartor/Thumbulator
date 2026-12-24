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
    thumbulator_session_tone tone;
    thumby_framebuffer frame;
    unsigned char *source, *font;
    size_t length, font_length;
    bool available;
    int pixel;
    CHECK(argc == 3);
    source = read_file(argv[1], &length);
    font = read_file(argv[2], &font_length);
    CHECK(source != NULL && font != NULL);
    CHECK(thumbulator_session_create_with_font(argv[1], (const char *)source, length, font, font_length,
                                              &session) == THUMBULATOR_SESSION_OK);
    free(source);
    free(font);
    CHECK(thumbulator_session_resume(session, 0) == THUMBULATOR_SESSION_OK);
    CHECK(wait_for(session, THUMBULATOR_SESSION_FRAME, &result) == 0);
    CHECK(thumbulator_session_take_frame(session, &frame) == THUMBULATOR_SESSION_OK);
    CHECK(thumbulator_session_take_tone(session, &tone, &available) == THUMBULATOR_SESSION_OK && available);
    CHECK(!tone.stop && tone.frequency_hz == 1200 && tone.duration_ms == 20);
    CHECK(thumby_framebuffer_get(&frame, 18, 14, &pixel) && pixel == 1);
    CHECK(thumbulator_session_resume(session, THUMBULATOR_BUTTON_A) == THUMBULATOR_SESSION_OK);
    CHECK(wait_for(session, THUMBULATOR_SESSION_FRAME, &result) == 0);
    CHECK(thumbulator_session_take_frame(session, &frame) == THUMBULATOR_SESSION_OK);
    CHECK(thumby_framebuffer_get(&frame, 0, 0, &pixel) && pixel == 1);
    CHECK(thumbulator_session_stop(session) == THUMBULATOR_SESSION_OK);
    CHECK(wait_for(session, THUMBULATOR_SESSION_FINISHED, &result) == 0);
    CHECK(result == THUMBULATOR_NATIVE_INTERRUPTED);
    CHECK(thumbulator_session_destroy(session) == THUMBULATOR_SESSION_OK);
    return 0;
}
