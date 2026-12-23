// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "session.h"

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

int main(int argc, char **argv)
{
    static const char prompt[] = "Press Start";
    thumbulator_native_session *session;
    thumbulator_native_status result;
    thumby_framebuffer menu, game, next, fired;
    unsigned char *source, *font;
    size_t source_length, font_length, i, changed = 0, lit = 0;
    int x, y, pixel;
    CHECK(argc == 3);
    source = read_file(argv[1], &source_length);
    font = read_file(argv[2], &font_length);
    CHECK(source != NULL && font != NULL && font_length == 480);
    CHECK(thumbulator_session_create_with_font(argv[1], (const char *)source, source_length,
                                              font, font_length, &session) == THUMBULATOR_SESSION_OK);
    free(source);
    CHECK(thumbulator_session_resume(session, 0) == THUMBULATOR_SESSION_OK);
    CHECK(wait_for(session, THUMBULATOR_SESSION_FRAME, &result) == 0);
    CHECK(thumbulator_session_take_frame(session, &menu) == THUMBULATOR_SESSION_OK);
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
    CHECK(thumbulator_session_resume(session, THUMBULATOR_BUTTON_A) == THUMBULATOR_SESSION_OK);
    CHECK(wait_for(session, THUMBULATOR_SESSION_FRAME, &result) == 0);
    CHECK(thumbulator_session_take_frame(session, &game) == THUMBULATOR_SESSION_OK);
    for (i = 0; i < sizeof(menu.pixels); ++i) if (menu.pixels[i] != game.pixels[i]) ++changed;
    CHECK(changed > 50);
    CHECK(thumby_framebuffer_get(&game, 32, 36, &pixel) && pixel == 1);
    CHECK(thumby_framebuffer_get(&game, 1, 3, &pixel) && pixel == 1);
    CHECK(thumbulator_session_resume(session, 0) == THUMBULATOR_SESSION_OK);
    CHECK(wait_for(session, THUMBULATOR_SESSION_FRAME, &result) == 0);
    CHECK(thumbulator_session_take_frame(session, &next) == THUMBULATOR_SESSION_OK);
    CHECK(memcmp(&game, &next, sizeof(game)) != 0);
    CHECK(thumby_framebuffer_get(&next, 36, 24, &pixel) && pixel == 0);
    CHECK(thumbulator_session_resume(session, THUMBULATOR_BUTTON_B) == THUMBULATOR_SESSION_OK);
    CHECK(wait_for(session, THUMBULATOR_SESSION_FRAME, &result) == 0);
    CHECK(thumbulator_session_take_frame(session, &fired) == THUMBULATOR_SESSION_OK);
    CHECK(thumby_framebuffer_get(&fired, 36, 24, &pixel) && pixel == 1);
    CHECK(thumbulator_session_stop(session) == THUMBULATOR_SESSION_OK);
    CHECK(wait_for(session, THUMBULATOR_SESSION_FINISHED, &result) == 0);
    CHECK(result == THUMBULATOR_NATIVE_INTERRUPTED);
    CHECK(thumbulator_session_destroy(session) == THUMBULATOR_SESSION_OK);
    return 0;
}
