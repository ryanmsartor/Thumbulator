// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "process_bridge.h"
#include <stdio.h>
#include <time.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static bool first, second, sound;
static void RETRO_CALLCONV poll_input(void) {}
static int16_t RETRO_CALLCONV input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
    return port == 0 && device == RETRO_DEVICE_JOYPAD && index == 0 && id == RETRO_DEVICE_ID_JOYPAD_A;
}
static void RETRO_CALLCONV video(const void *data, unsigned width, unsigned height, size_t pitch)
{
    const uint32_t *pixels = data;
    if (data == NULL || width != THUMBY_WIDTH || height != THUMBY_HEIGHT ||
        pitch != THUMBY_WIDTH * sizeof(*pixels)) return;
    if (pixels[0] == 0x00ffffff) first = true;
    if (pixels[1] == 0x00ffffff) second = true;
}
static size_t RETRO_CALLCONV output(const int16_t *samples, size_t frames)
{
    sound = frames == 4 && samples[0] == 8192 && samples[4] == -8192;
    return frames;
}
static size_t RETRO_CALLCONV partial(const int16_t *samples, size_t frames)
{
    sound = frames == 4 && samples[0] == 8192 && samples[4] == -8192;
    return 2;
}
static size_t RETRO_CALLCONV accept_remaining(const int16_t *samples, size_t frames)
{
    sound = frames == 2 && samples[0] == -8192 && samples[2] == -8192;
    return frames;
}

int main(int argc, char **argv)
{
    static const char source[] =
        "import thumby\n"
        "thumby.audio.play(250, 4)\n"
        "thumby.display.setPixel(0, 0, 1)\n"
        "thumby.display.update()\n"
        "if thumby.buttonA.pressed():\n"
        "    thumby.display.setPixel(0, 0, 0)\n"
        "    thumby.display.setPixel(1, 0, 1)\n"
        "    thumby.display.update()\n";
    thumbulator_process_start start = { "bridge.py", source, sizeof(source) - 1, NULL, 0 };
    thumbulator_process_session *session;
    thumbulator_libretro_process_bridge bridge;
    const struct timespec delay = { 0, 1000000 };
    bool done = false;
    int status;
    unsigned i;
    CHECK(argc == 2);
    CHECK(thumbulator_process_session_create(argv[1], &start, &session) == 0);
    CHECK(thumbulator_libretro_process_bridge_init(&bridge, session, 1000));
    for (i = 0; i < 3000 && !first; ++i) {
        CHECK(thumbulator_libretro_process_bridge_step(&bridge, poll_input, input_state, video) == 0);
        if (!first) nanosleep(&delay, NULL);
    }
    CHECK(first);
    CHECK(thumbulator_libretro_process_bridge_audio(&bridge, partial, 4) ==
          THUMBULATOR_LIBRETRO_AUDIO_BACKPRESSURE && sound);
    CHECK(thumbulator_libretro_process_bridge_audio(&bridge, output, 4) == THUMBULATOR_LIBRETRO_AUDIO_PENDING);
    CHECK(thumbulator_libretro_audio_flush(&bridge.audio, accept_remaining) == THUMBULATOR_LIBRETRO_AUDIO_OK && sound);
    for (i = 0; i < 3000 && !second; ++i) {
        CHECK(thumbulator_libretro_process_bridge_step(&bridge, poll_input, input_state, video) == 0);
        if (!second) nanosleep(&delay, NULL);
    }
    CHECK(second);
    CHECK(thumbulator_libretro_process_bridge_stop(&bridge) == 0);
    for (i = 0; i < 3000 && !done; ++i) {
        CHECK(thumbulator_process_session_reap(session, &done, &status) == 0);
        if (!done) nanosleep(&delay, NULL);
    }
    CHECK(done && thumbulator_process_session_close(session) == 0);
    return 0;
}
