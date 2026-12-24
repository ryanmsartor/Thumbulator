// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "process_bridge.h"
#include "../file_helpers.h"
#include <time.h>
#include <sys/wait.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static bool pressed, title, gameplay, sound;
static void RETRO_CALLCONV poll_input(void) {}
static int16_t RETRO_CALLCONV input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
    return port == 0 && device == RETRO_DEVICE_JOYPAD && index == 0 &&
           id == RETRO_DEVICE_ID_JOYPAD_A && pressed;
}
static void RETRO_CALLCONV video(const void *data, unsigned width, unsigned height, size_t pitch)
{
    const uint32_t *pixels = data;
    if (data == NULL || width != THUMBY_WIDTH || height != THUMBY_HEIGHT ||
        pitch != THUMBY_WIDTH * sizeof(*pixels)) return;
    if (pixels[14 * THUMBY_WIDTH + 18] == 0x00ffffff) title = true;
    if (pixels[0] == 0x00ffffff) gameplay = true;
}
static size_t RETRO_CALLCONV output(const int16_t *samples, size_t frames)
{
    sound = frames == 800 && samples[0] == 8192 && samples[1] == 8192 &&
            samples[40] == -8192 && samples[41] == -8192;
    return frames;
}

int main(int argc, char **argv)
{
    tetracheilostoma_process_session *session;
    tetracheilostoma_libretro_process_bridge bridge;
    tetracheilostoma_process_start start;
    unsigned char *source, *font;
    size_t length, font_length;
    const struct timespec delay = { 0, 1000000 };
    bool done = false;
    int status;
    unsigned i;
    CHECK(argc == 4);
    source = read_file(argv[2], &length);
    font = read_file(argv[3], &font_length);
    CHECK(source != NULL && font != NULL);
    start = (tetracheilostoma_process_start){ argv[2], (const char *)source, length, font, font_length };
    CHECK(tetracheilostoma_process_session_create(argv[1], &start, &session) == 0);
    free(source);
    free(font);
    CHECK(tetracheilostoma_libretro_process_bridge_init(&bridge, session, 48000));
    for (i = 0; i < 3000 && !title; ++i) {
        CHECK(tetracheilostoma_libretro_process_bridge_step(&bridge, poll_input, input_state, video) == 0);
        if (!title) nanosleep(&delay, NULL);
    }
    CHECK(title && !gameplay);
    CHECK(tetracheilostoma_libretro_process_bridge_audio(&bridge, output, 800) ==
          THUMBULATOR_LIBRETRO_AUDIO_OK && sound);
    pressed = true;
    for (i = 0; i < 3000 && !gameplay; ++i) {
        CHECK(tetracheilostoma_libretro_process_bridge_step(&bridge, poll_input, input_state, video) == 0);
        if (!gameplay) nanosleep(&delay, NULL);
    }
    CHECK(gameplay);
    CHECK(tetracheilostoma_libretro_process_bridge_stop(&bridge) == 0);
    for (i = 0; i < 3000 && !done; ++i) {
        CHECK(tetracheilostoma_process_session_reap(session, &done, &status) == 0);
        if (!done) nanosleep(&delay, NULL);
    }
    CHECK(done && WIFSIGNALED(status));
    CHECK(tetracheilostoma_process_session_close(session) == 0);
    return 0;
}
