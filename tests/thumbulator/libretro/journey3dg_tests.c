// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "libretro.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s (%s)\n", __FILE__, __LINE__, #condition, last_error); \
        return 1; \
    } \
} while (0)

static const char *system_directory;
static const char *audio_model = "LLE";
static const char *execution_backend = "Interpreter";
static unsigned video_frames, audio_frames, shutdowns, button_reads, button_pressed_reads;
static bool visible_pixels, audible_samples, press_a;
static char last_error[256];
static uint32_t last_frame[72 * 40];

static void RETRO_CALLCONV log_message(enum retro_log_level level, const char *format, ...)
{
    (void)level;
    va_list args;
    va_start(args, format);
    vsnprintf(last_error, sizeof(last_error), format, args);
    va_end(args);
    fprintf(stderr, "Thumbulator log: %s", last_error);
}

static bool RETRO_CALLCONV environment(unsigned command, void *data)
{
    if (command == RETRO_ENVIRONMENT_GET_LOG_INTERFACE) {
        ((struct retro_log_callback *)data)->log = log_message;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY) {
        *(const char **)data = system_directory;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT)
        return *(const enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_XRGB8888;
    if (command == RETRO_ENVIRONMENT_GET_VARIABLE) {
        struct retro_variable *variable = data;
        if (strcmp(variable->key, "thumbulator_audio_model") == 0) variable->value = audio_model;
        else if (strcmp(variable->key, "thumbulator_execution_backend") == 0)
            variable->value = execution_backend;
        else return false;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SHUTDOWN) {
        ++shutdowns;
        return true;
    }
    return false;
}

static void RETRO_CALLCONV video(const void *data, unsigned width, unsigned height, size_t pitch)
{
    const uint32_t *pixels = data;
    if (pixels == NULL || width != 72 || height != 40 || pitch != width * sizeof(*pixels)) return;
    ++video_frames;
    memcpy(last_frame, pixels, sizeof(last_frame));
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
{
    bool pressed = port == 0 && device == RETRO_DEVICE_JOYPAD && index == 0 &&
                   id == RETRO_DEVICE_ID_JOYPAD_A && press_a;
    ++button_reads;
    if (pressed) ++button_pressed_reads;
    return pressed;
}

int main(int argc, char **argv)
{
    struct retro_game_info game = { 0 };
    FILE *file;
    long length;
    char *source;
    CHECK(argc == 3 || argc == 4);
    if (argc == 4) {
        if (strcmp(argv[3], "LLE") == 0 || strcmp(argv[3], "HLE") == 0) audio_model = argv[3];
        else execution_backend = argv[3];
    }
    system_directory = argv[1];
    file = fopen(argv[2], "rb");
    CHECK(file != NULL && fseek(file, 0, SEEK_END) == 0);
    length = ftell(file);
    CHECK(length > 0 && length <= 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0);
    source = malloc((size_t)length);
    CHECK(source != NULL && fread(source, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    game.path = argv[2];
    game.data = source;
    game.size = (size_t)length;
    retro_set_environment(environment);
    retro_set_video_refresh(video);
    retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll_input);
    retro_set_input_state(input);
    retro_init();
    retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    CHECK(retro_load_game(&game));
    for (unsigned i = 0; i < 5000 && shutdowns == 0; ++i) {
        press_a = i >= 120 && i < 4000 && i % 120 < 60;
        retro_run();
    }
    fprintf(stderr, "Journey3Dg Thumbulator: video=%u audio=%u visible=%d audible=%d input=%u/%u shutdown=%u %s\n",
            video_frames, audio_frames, visible_pixels, audible_samples, button_pressed_reads,
            button_reads, shutdowns, last_error);
    CHECK(shutdowns == 0 && video_frames >= 5000 && visible_pixels);
    if (audio_frames < 5000 || !audible_samples) {
        FILE *image = fopen("/tmp/journey3dg-thumbulator-last.ppm", "wb");
        if (image != NULL) {
            fputs("P6\n72 40\n255\n", image);
            for (size_t i = 0; i < 72 * 40; ++i) {
                uint8_t rgb[3] = { (uint8_t)(last_frame[i] >> 16),
                                   (uint8_t)(last_frame[i] >> 8),
                                   (uint8_t)last_frame[i] };
                fwrite(rgb, 1, sizeof(rgb), image);
            }
            fclose(image);
        }
    }
    CHECK(audio_frames >= 5000 && audible_samples);
    retro_unload_game();
    retro_deinit();
    free(source);
    return 0;
}
