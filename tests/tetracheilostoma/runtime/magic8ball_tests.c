// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "../game_helpers.h"

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(int argc, char **argv)
{
    tetracheilostoma_session *session;
    tetracheilostoma_status result;
    thumby_framebuffer frame;
    unsigned char *source, *font = NULL;
    size_t length, font_length = 0, i, lit = 0;
    int pixel;
    CHECK(argc == 2 || argc == 3);
    source = read_file(argv[1], &length);
    CHECK(source != NULL);
    if (argc == 3) {
        font = read_file(argv[2], &font_length);
        CHECK(font != NULL && font_length == 480);
    }
    CHECK(tetracheilostoma_session_create_with_font(argv[1], (const char *)source, length, font, font_length,
                                              &session) == TETRACHEILOSTOMA_SESSION_OK);
    free(source);
    free(font);
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(tetracheilostoma_session_take_frame(session, &frame) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(thumby_framebuffer_get(&frame, 0, 7, &pixel) && pixel == 1);
    CHECK(thumby_framebuffer_get(&frame, 2, 7, &pixel) && pixel == 0);
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(tetracheilostoma_session_take_frame(session, &frame) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(thumby_framebuffer_get(&frame, 20, 12, &pixel) && pixel == 1);
    CHECK(thumby_framebuffer_get(&frame, 23, 12, &pixel) && pixel == 0);
    CHECK(thumby_framebuffer_get(&frame, 71, 39, &pixel) && pixel == 1);
    if (argc == 3) {
        CHECK(tetracheilostoma_session_resume(session, THUMBULATOR_BUTTON_A) == TETRACHEILOSTOMA_SESSION_OK);
        CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
        CHECK(tetracheilostoma_session_take_frame(session, &frame) == TETRACHEILOSTOMA_SESSION_OK);
        for (i = 0; i < sizeof(frame.pixels); ++i) if (frame.pixels[i] != 0) ++lit;
        CHECK(lit > 10 && lit < 200);
    }
    CHECK(tetracheilostoma_session_stop(session) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
    CHECK(result == TETRACHEILOSTOMA_INTERRUPTED);
    CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_OK);
    return 0;
}
