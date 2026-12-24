// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "../game_helpers.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(int argc, char **argv)
{
    static const char prompt[] = "Press Start";
    tetracheilostoma_session *session;
    tetracheilostoma_status result;
    thumby_framebuffer menu, game, next, fired;
    unsigned char *source, *font;
    size_t source_length, font_length, i, changed = 0, lit = 0;
    int x, y, pixel;
    CHECK(argc == 3);
    source = read_file(argv[1], &source_length);
    font = read_file(argv[2], &font_length);
    CHECK(source != NULL && font != NULL && font_length == 480);
    CHECK(tetracheilostoma_session_create_with_font(argv[1], (const char *)source, source_length,
                                              font, font_length, &session) == TETRACHEILOSTOMA_SESSION_OK);
    free(source);
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(tetracheilostoma_session_take_frame(session, &menu) == TETRACHEILOSTOMA_SESSION_OK);
    for (i = 0; i < sizeof(menu.pixels); ++i) if (menu.pixels[i] != 0) ++lit;
    CHECK(lit > 50);
    for (i = 0; i < sizeof(prompt) - 1; ++i) {
        for (x = 0; x < 5; ++x) {
            for (y = 0; y < 7; ++y) {
                int expected = (font[((unsigned char)prompt[i] - 32) * 5 + x] >> y) & 1;
                CHECK(thumby_framebuffer_get(&menu, 5 + (int)i * 6 + x, 25 + y, &pixel));
                CHECK(pixel == expected);
            }
        }
    }
    free(font);
    CHECK(thumby_framebuffer_get(&menu, 16, 7, &pixel) && pixel == 1);
    CHECK(tetracheilostoma_session_resume(session, THUMBULATOR_BUTTON_A) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(tetracheilostoma_session_take_frame(session, &game) == TETRACHEILOSTOMA_SESSION_OK);
    for (i = 0; i < sizeof(menu.pixels); ++i) if (menu.pixels[i] != game.pixels[i]) ++changed;
    CHECK(changed > 50);
    CHECK(thumby_framebuffer_get(&game, 32, 36, &pixel) && pixel == 1);
    CHECK(thumby_framebuffer_get(&game, 1, 3, &pixel) && pixel == 1);
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(tetracheilostoma_session_take_frame(session, &next) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(memcmp(&game, &next, sizeof(game)) != 0);
    CHECK(thumby_framebuffer_get(&next, 36, 24, &pixel) && pixel == 0);
    CHECK(tetracheilostoma_session_resume(session, THUMBULATOR_BUTTON_B) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(tetracheilostoma_session_take_frame(session, &fired) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(thumby_framebuffer_get(&fired, 36, 24, &pixel) && pixel == 1);
    CHECK(tetracheilostoma_session_stop(session) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
    CHECK(result == TETRACHEILOSTOMA_INTERRUPTED);
    CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_OK);
    return 0;
}
