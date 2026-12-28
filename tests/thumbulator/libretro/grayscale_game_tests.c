// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "libretro.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s (%s)\n", __FILE__, __LINE__, #condition, last_error); \
        return 1; \
    } \
} while (0)

static const char *system_dir;
static unsigned frame_number, rich_frames, invalid_frames, shutdowns;
static const char *palette_value = "Default";
static const char *execution_backend_option = "Interpreter";
static bool variable_changed;
static char last_error[256];

static void RETRO_CALLCONV log_message(enum retro_log_level level, const char *format, ...)
{
    va_list args;
    if (level != RETRO_LOG_ERROR) return;
    va_start(args, format);
    vsnprintf(last_error, sizeof(last_error), format, args);
    va_end(args);
}

static bool RETRO_CALLCONV environment(unsigned command, void *data)
{
    if (command == RETRO_ENVIRONMENT_GET_LOG_INTERFACE) {
        ((struct retro_log_callback *)data)->log = log_message;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY) {
        *(const char **)data = system_dir;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT)
        return *(const enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_XRGB8888;
    if (command == RETRO_ENVIRONMENT_GET_VARIABLE) {
        struct retro_variable *variable = data;
        if (strcmp(variable->key, "thumbulator_palette") == 0) variable->value = palette_value;
        else if (strcmp(variable->key, "thumbulator_execution_backend") == 0)
            variable->value = execution_backend_option;
        else return false;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE) {
        *(bool *)data = variable_changed;
        variable_changed = false;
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
    bool shades[256] = { false };
    unsigned i, distinct = 0, gray_pixels = 0;
    if (pixels == NULL || width != 72 || height != 40 || pitch != width * sizeof(*pixels)) {
        ++invalid_frames;
        return;
    }
    for (i = 0; i < width * height; ++i) {
        uint32_t value = pixels[i];
        unsigned intensity;
        uint32_t expected;
        if (strcmp(palette_value, "Terminal") == 0) {
            intensity = (value >> 8) & 255u;
            expected = intensity << 8;
        } else if (strcmp(palette_value, "Virtual") == 0) {
            intensity = (value >> 16) & 255u;
            expected = intensity << 16;
        } else if (strcmp(palette_value, "Blue Raspberry") == 0) {
            intensity = value & 255u;
            expected = intensity;
        } else if (strcmp(palette_value, "Light Mode") == 0) {
            intensity = 255u - (value & 255u);
            expected = (255u - intensity) * UINT32_C(0x00010101);
        } else {
            intensity = value & 255u;
            expected = intensity * UINT32_C(0x00010101);
        }
        if (value != expected) {
            ++invalid_frames;
            return;
        }
        if (intensity != 0 && intensity != 255) {
            shades[intensity] = true;
            ++gray_pixels;
        }
    }
    for (i = 1; i < 255; ++i) if (shades[i]) ++distinct;
    if (distinct >= 3 && gray_pixels >= 50) ++rich_frames;
}

static size_t RETRO_CALLCONV audio(const int16_t *samples, size_t frames)
{
    return samples != NULL ? frames : 0;
}

static uint64_t monotonic_nanoseconds(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec;
}

static void RETRO_CALLCONV poll(void) {}

static int16_t RETRO_CALLCONV input(unsigned port, unsigned device, unsigned index, unsigned id)
{
    if (port != 0 || device != RETRO_DEVICE_JOYPAD || index != 0) return 0;
    return frame_number >= 3750 && (frame_number / 30) % 4 == 0 &&
           (id == RETRO_DEVICE_ID_JOYPAD_A || id == RETRO_DEVICE_ID_JOYPAD_RIGHT);
}

int main(int argc, char **argv)
{
    struct retro_game_info game = { 0 };
    FILE *file;
    char *source;
    long length;
    uint64_t started, elapsed;
    CHECK(argc == 3 || argc == 4);
    if (argc == 4) {
        CHECK(strcmp(argv[3], "Interpreter") == 0 ||
              strcmp(argv[3], "JIT (experimental)") == 0);
        execution_backend_option = argv[3];
    }
    system_dir = argv[1];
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
    retro_set_input_poll(poll);
    retro_set_input_state(input);
    retro_init();
    started = monotonic_nanoseconds();
    CHECK(retro_load_game(&game));
    for (frame_number = 0; frame_number < 5500 && rich_frames < 10 && shutdowns == 0; ++frame_number)
        retro_run();
    CHECK(shutdowns == 0 && invalid_frames == 0 && rich_frames >= 10);
    palette_value = "Terminal";
    variable_changed = true;
    rich_frames = 0;
    for (; frame_number < 5600 && rich_frames < 10 && shutdowns == 0; ++frame_number)
        retro_run();
    CHECK(shutdowns == 0 && invalid_frames == 0 && rich_frames >= 10);
    palette_value = "Virtual";
    variable_changed = true;
    rich_frames = 0;
    for (; frame_number < 5650 && rich_frames < 10 && shutdowns == 0; ++frame_number)
        retro_run();
    CHECK(shutdowns == 0 && invalid_frames == 0 && rich_frames >= 10);
    palette_value = "Blue Raspberry";
    variable_changed = true;
    rich_frames = 0;
    for (; frame_number < 5700 && rich_frames < 10 && shutdowns == 0; ++frame_number)
        retro_run();
    CHECK(shutdowns == 0 && invalid_frames == 0 && rich_frames >= 10);
    palette_value = "Light Mode";
    variable_changed = true;
    rich_frames = 0;
    for (; frame_number < 5750 && rich_frames < 10 && shutdowns == 0; ++frame_number)
        retro_run();
    CHECK(shutdowns == 0 && invalid_frames == 0 && rich_frames >= 10);
    retro_reset();
    retro_run();
    CHECK(shutdowns == 0 && invalid_frames == 0);
    retro_unload_game();
    retro_deinit();
    elapsed = monotonic_nanoseconds() - started;
    printf("thumbdoku cpu_backend=%s elapsed_ns=%llu\n", execution_backend_option,
           (unsigned long long)elapsed);
    free(source);
    return 0;
}
