// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "thread_bridge.h"
#include "../game_helpers.h"

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static bool pressed;
static unsigned polls, frames;
static bool video_valid;
static uint32_t first_pixel, second_pixel;

static void RETRO_CALLCONV poll_input(void) { ++polls; }
static int16_t RETRO_CALLCONV input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
    return port == 0 && device == RETRO_DEVICE_JOYPAD && index == 0 &&
           id == RETRO_DEVICE_ID_JOYPAD_A && pressed;
}
static void RETRO_CALLCONV video(const void *data, unsigned width, unsigned height, size_t pitch)
{
    const uint32_t *pixels = data;
    ++frames;
    video_valid = data != NULL && width == THUMBY_WIDTH && height == THUMBY_HEIGHT &&
                  pitch == THUMBY_WIDTH * sizeof(*pixels);
    if (video_valid) {
        first_pixel = pixels[0];
        second_pixel = pixels[1];
    }
}

int main(void)
{
    static const char source[] =
        "import thumby\n"
        "x = 0\n"
        "while True:\n"
        "    if thumby.buttonA.pressed(): x = 1\n"
        "    thumby.display.fill(0)\n"
        "    thumby.display.setPixel(x, 0, 1)\n"
        "    thumby.display.update()\n";
    tetracheilostoma_session *session;
    tetracheilostoma_status result;
    tetracheilostoma_session_state state;
    thumbulator_libretro_bridge bridge;
    CHECK(tetracheilostoma_session_create("bridge.py", source, sizeof(source) - 1, &session) ==
          TETRACHEILOSTOMA_SESSION_OK);
    CHECK(thumbulator_libretro_bridge_init(&bridge, session));
    CHECK(thumbulator_libretro_bridge_step(&bridge, poll_input, input_state, video, &state, &result) ==
          TETRACHEILOSTOMA_SESSION_OK && state == TETRACHEILOSTOMA_SESSION_READY);
    CHECK(video_valid && first_pixel == 0 && second_pixel == 0);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    pressed = true;
    CHECK(thumbulator_libretro_bridge_step(&bridge, poll_input, input_state, video, &state, &result) ==
          TETRACHEILOSTOMA_SESSION_OK && state == TETRACHEILOSTOMA_SESSION_FRAME);
    CHECK(first_pixel == 0x00ffffff && second_pixel == 0);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FRAME, &result) == 0);
    CHECK(thumbulator_libretro_bridge_step(&bridge, poll_input, input_state, video, &state, &result) ==
          TETRACHEILOSTOMA_SESSION_OK && state == TETRACHEILOSTOMA_SESSION_FRAME);
    CHECK(first_pixel == 0 && second_pixel == 0x00ffffff);
    CHECK(polls == 3 && frames == 3);
    CHECK(tetracheilostoma_session_stop(session) == TETRACHEILOSTOMA_SESSION_OK);
    CHECK(wait_for(session, TETRACHEILOSTOMA_SESSION_FINISHED, &result) == 0);
    CHECK(tetracheilostoma_session_destroy(session) == TETRACHEILOSTOMA_SESSION_OK);
    return 0;
}
