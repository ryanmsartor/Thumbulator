// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "libretro.h"
#include "../file_helpers.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static const char *system_directory;
static unsigned video_frames, audio_frames, shutdowns;
static bool visible_pixels, audible_samples;

static bool RETRO_CALLCONV environment(unsigned command, void *data)
{
    if (command == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY) {
        *(const char **)data = system_directory;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT)
        return *(const enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_XRGB8888;
    if (command == RETRO_ENVIRONMENT_SHUTDOWN) {
        ++shutdowns;
        return true;
    }
    return false;
}

static void RETRO_CALLCONV video(const void *data, unsigned width, unsigned height, size_t pitch)
{
    const uint32_t *pixels = data;
    if (data == NULL || width != 72 || height != 40 || pitch != 72 * sizeof(*pixels)) return;
    ++video_frames;
    for (size_t i = 0; i < width * height; ++i)
        if (pixels[i] != 0) visible_pixels = true;
}

static size_t RETRO_CALLCONV audio(const int16_t *samples, size_t frames)
{
    ++audio_frames;
    for (size_t i = 0; samples != NULL && i < frames * 2; ++i)
        if (samples[i] != 0) audible_samples = true;
    return frames;
}

static void RETRO_CALLCONV poll_input(void) {}
static int16_t RETRO_CALLCONV input(unsigned port, unsigned device, unsigned index, unsigned id)
{ (void)port; (void)device; (void)index; (void)id; return 0; }

int main(int argc, char **argv)
{
    unsigned char *source;
    size_t source_length;
    struct retro_game_info game;
    CHECK(argc == 3);
    source = read_file(argv[2], &source_length);
    CHECK(source != NULL && source_length != 0);
    system_directory = argv[1];
    game = (struct retro_game_info){ .path = argv[2], .data = source, .size = source_length };
    retro_set_environment(environment);
    retro_set_video_refresh(video);
    retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll_input);
    retro_set_input_state(input);
    retro_init();
    CHECK(retro_load_game(&game));
    const struct timespec frame_delay = { .tv_sec = 0, .tv_nsec = 16666667 };
    for (unsigned i = 0; i < 600 && shutdowns == 0; ++i) {
        retro_run();
        nanosleep(&frame_delay, NULL);
    }
    fprintf(stderr, "Journey3Dg: video=%u audio=%u visible=%d audible=%d shutdown=%u\n",
            video_frames, audio_frames, visible_pixels, audible_samples, shutdowns);
    CHECK(shutdowns == 0 && video_frames >= 600 && visible_pixels);
    CHECK(audio_frames >= 600 && audible_samples);
    retro_unload_game();
    retro_deinit();
    free(source);
    return 0;
}
