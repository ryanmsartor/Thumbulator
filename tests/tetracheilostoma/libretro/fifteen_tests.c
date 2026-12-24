// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "audio_bridge.h"
#include "thread_bridge.h"
#include "../game_helpers.h"

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static bool pressed, video_valid, audio_valid;
static uint32_t first_pixel, title_pixel;
static void RETRO_CALLCONV poll_input(void) {}
static int16_t RETRO_CALLCONV input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
    return port == 0 && device == RETRO_DEVICE_JOYPAD && index == 0 &&
           id == RETRO_DEVICE_ID_JOYPAD_A && pressed;
}
static void RETRO_CALLCONV video(const void *data, unsigned width, unsigned height, size_t pitch)
{
    const uint32_t *pixels = data;
    video_valid = data != NULL && width == THUMBY_WIDTH && height == THUMBY_HEIGHT &&
                  pitch == THUMBY_WIDTH * sizeof(*pixels);
    if (video_valid) {
        first_pixel = pixels[0];
        title_pixel = pixels[14 * THUMBY_WIDTH + 18];
    }
}
static size_t RETRO_CALLCONV audio_output(const int16_t *samples, size_t frames)
{
    audio_valid = frames == 800 && samples[0] == 8192 && samples[1] == 8192 &&
                  samples[40] == -8192 && samples[41] == -8192;
    return frames;
}

int main(int argc, char **argv)
{
    tetracheilostoma_session *session;
    tetracheilostoma_status result;
    tetracheilostoma_session_status detail;
    tetracheilostoma_session_state state;
    thumbulator_libretro_bridge bridge;
    thumbulator_libretro_audio audio;
    unsigned char *source, *font;
    size_t length, font_length;
    CHECK(argc == 3);
    source = read_file(argv[1], &length);
    font = read_file(argv[2], &font_length);
    CHECK(source != NULL && font != NULL);
    CHECK(tetracheilostoma_session_create_with_font(argv[1], (const char *)source, length, font, font_length,
                                              &session) == TETRACHEILOSTOMA_SESSION_OK);
    free(source);
    free(font);
    CHECK(thumbulator_libretro_bridge_init(&bridge, session));
    CHECK(thumbulator_libretro_audio_init(&audio, 48000));
    CHECK(thumbulator_libretro_bridge_step(&bridge, poll_input, input_state, video, &state, &result) ==
          TETRACHEILOSTOMA_SESSION_OK && state == TETRACHEILOSTOMA_SESSION_READY);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    pressed = true;
    CHECK(thumbulator_libretro_bridge_step(&bridge, poll_input, input_state, video, &state, &result) ==
          TETRACHEILOSTOMA_SESSION_OK && state == TETRACHEILOSTOMA_SESSION_FRAME);
    CHECK(video_valid && title_pixel == 0x00ffffff);
    CHECK(thumbulator_libretro_audio_push(&audio, session, audio_output, 800, &detail) ==
          THUMBULATOR_LIBRETRO_AUDIO_OK && audio_valid);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(thumbulator_libretro_bridge_step(&bridge, poll_input, input_state, video, &state, &result) ==
          TETRACHEILOSTOMA_SESSION_OK && state == TETRACHEILOSTOMA_SESSION_FRAME);
    CHECK(video_valid && first_pixel == 0x00ffffff);
    CHECK(tetracheilostoma_session_stop(session) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
    CHECK(result == TETRACHEILOSTOMA_INTERRUPTED);
    CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_OK);
    return 0;
}
