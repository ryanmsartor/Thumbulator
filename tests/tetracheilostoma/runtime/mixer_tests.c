// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "mixer.h"
#include "../game_helpers.h"

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(void)
{
    static const char source[] =
        "import thumby\n"
        "thumby.audio.play(250, 4)\n"
        "thumby.display.update()\n"
        "thumby.audio.stop()\n"
        "thumby.display.update()\n";
    tetracheilostoma_session *session;
    tetracheilostoma_status result;
    tetracheilostoma_mixer mixer;
    thumby_framebuffer frame;
    int16_t samples[12];
    CHECK(tetracheilostoma_mixer_init(&mixer, 1000));
    CHECK(tetracheilostoma_session_create("mixer.py", source, sizeof(source) - 1, &session) ==
          TETRACHEILOSTOMA_SESSION_OK);
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(tetracheilostoma_mixer_render(&mixer, session, samples, 2, 3) ==
          TETRACHEILOSTOMA_SESSION_INVALID_ARGUMENT);
    CHECK(tetracheilostoma_mixer_render(&mixer, session, samples, 6, 12) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(samples[0] == 8192 && samples[2] == 8192 && samples[4] == -8192 &&
          samples[6] == -8192 && samples[8] == 0);
    CHECK(tetracheilostoma_session_take_frame(session, &frame) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(tetracheilostoma_mixer_render(&mixer, session, samples, 1, 12) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(samples[0] == 0 && samples[1] == 0);
    CHECK(tetracheilostoma_session_stop(session) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
    CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_OK);
    return 0;
}
