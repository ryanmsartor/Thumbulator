// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "audio_bridge.h"
#include "../game_helpers.h"

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static size_t limit;
static size_t total;
static int16_t received[8];
static size_t RETRO_CALLCONV output(const int16_t *samples, size_t frames)
{
    size_t i, n = frames < limit ? frames : limit;
    for (i = 0; i < n; ++i) {
        received[(total + i) * 2] = samples[i * 2];
        received[(total + i) * 2 + 1] = samples[i * 2 + 1];
    }
    total += n;
    return n;
}
static size_t RETRO_CALLCONV invalid_output(const int16_t *samples, size_t frames)
{
    (void)samples;
    return frames + 1;
}

int main(void)
{
    static const char source[] = "import thumby\nthumby.audio.play(250, 4)\nthumby.display.update()\n";
    tetracheilostoma_session *session;
    tetracheilostoma_status result;
    tetracheilostoma_session_status detail;
    thumbulator_libretro_audio audio;
    CHECK(thumbulator_libretro_audio_init(&audio, 1000));
    CHECK(tetracheilostoma_session_create("audio.py", source, sizeof(source) - 1, &session) ==
          TETRACHEILOSTOMA_SESSION_OK);
    CHECK(tetracheilostoma_session_resume(session, 0) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    limit = 1;
    CHECK(thumbulator_libretro_audio_push(&audio, session, output, 4, &detail) ==
          THUMBULATOR_LIBRETRO_AUDIO_BACKPRESSURE);
    CHECK(total == 1 && audio.count == 3 && received[0] == 8192);
    CHECK(thumbulator_libretro_audio_push(&audio, session, output, 4, &detail) ==
          THUMBULATOR_LIBRETRO_AUDIO_PENDING && total == 1);
    CHECK(thumbulator_libretro_audio_flush(&audio, invalid_output) ==
          THUMBULATOR_LIBRETRO_AUDIO_INVALID_RESPONSE && audio.count == 3);
    limit = 0;
    CHECK(thumbulator_libretro_audio_flush(&audio, output) == THUMBULATOR_LIBRETRO_AUDIO_BACKPRESSURE);
    limit = 4;
    CHECK(thumbulator_libretro_audio_flush(&audio, output) == THUMBULATOR_LIBRETRO_AUDIO_OK);
    CHECK(total == 4 && received[2] == 8192 && received[4] == -8192 && received[6] == -8192);
    CHECK(tetracheilostoma_session_stop(session) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
    CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_OK);
    return 0;
}
