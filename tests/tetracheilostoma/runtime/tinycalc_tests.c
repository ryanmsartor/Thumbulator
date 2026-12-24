// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "../game_helpers.h"

#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static int check_selected(const thumby_framebuffer *frame, const unsigned char *font, char character)
{
    int x, y, pixel;
    for (x = 0; x < 8; ++x) {
        for (y = 0; y < 8; ++y) {
            int expected = (font[((unsigned char)character - 32) * 8 + x] >> y) & 1;
            if (!thumby_framebuffer_get(frame, x, y + 2, &pixel) || pixel != expected)
                return 1;
        }
    }
    return 0;
}

int main(int argc, char **argv)
{
    tetracheilostoma_session *session;
    tetracheilostoma_status result;
    thumby_framebuffer first, selected, entered;
    unsigned char *source, *font5, *font8;
    size_t source_length, length5, length8;
    tetracheilostoma_font font;
    CHECK(argc == 4);
    source = read_file(argv[1], &source_length);
    font5 = read_file(argv[2], &length5);
    font8 = read_file(argv[3], &length8);
    CHECK(source != NULL && font5 != NULL && font8 != NULL && length5 == 480 && length8 == 768);
    font.path = "/lib/font8x8.bin";
    font.data = font8;
    font.length = length8;
    CHECK(tetracheilostoma_session_create_with_fonts(argv[1], (const char *)source, source_length,
                                               font5, length5, &font, 1, &session) == TETRACHEILOSTOMA_SESSION_OK);
    free(source);
    free(font5);
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(tetracheilostoma_session_take_frame(session, &first) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(check_selected(&first, font8, '1') == 0);
    CHECK(tetracheilostoma_session_resume(session, THUMBULATOR_BUTTON_RIGHT) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(tetracheilostoma_session_take_frame(session, &selected) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(check_selected(&selected, font8, '2') == 0);
    CHECK(tetracheilostoma_session_resume(session, THUMBULATOR_BUTTON_A) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(tetracheilostoma_session_take_frame(session, &entered) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(memcmp(&selected, &entered, sizeof(selected)) != 0);
    CHECK(check_selected(&entered, font8, '2') == 0);
    CHECK(tetracheilostoma_session_stop(session) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
    CHECK(result == TETRACHEILOSTOMA_INTERRUPTED);
    CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_OK);
    free(font8);
    return 0;
}
