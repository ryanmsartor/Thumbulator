// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "libretro.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static const char *system_dir;
static uint8_t font[480];
static unsigned title_frames, shutdowns;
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
        if (strcmp(variable->key, "thumbulator_approximate_boot") != 0) return false;
        variable->value = "Enabled";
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
    static const char prompt[] = "Press Start";
    const uint32_t *pixels = data;
    unsigned c, x, y;
    if (pixels == NULL || width != 72 || height != 40 || pitch != 72 * sizeof(*pixels)) return;
    for (c = 0; c < sizeof(prompt) - 1; ++c) {
        for (x = 0; x < 5; ++x) {
            uint8_t column = font[((unsigned char)prompt[c] - 32u) * 5u + x];
            for (y = 0; y < 7; ++y) {
                if ((column & (1u << y)) != 0 && pixels[(25u + y) * 72u + 5u + c * 6u + x] != 0x00ffffffu)
                    return;
            }
        }
    }
    ++title_frames;
}

static size_t RETRO_CALLCONV audio(const int16_t *samples, size_t frames)
{
    return samples != NULL ? frames : 0;
}

static void RETRO_CALLCONV poll(void) {}
static int16_t RETRO_CALLCONV input(unsigned port, unsigned device, unsigned index, unsigned id)
{
    (void)port; (void)device; (void)index; (void)id;
    return 0;
}

int main(int argc, char **argv)
{
    struct retro_game_info game = { 0 };
    FILE *file;
    long length;
    char *source;
    unsigned i;
    CHECK(argc == 4);
    system_dir = argv[1];
    file = fopen(argv[3], "rb");
    CHECK(file != NULL && fread(font, 1, sizeof(font), file) == sizeof(font));
    CHECK(fgetc(file) == EOF && !ferror(file) && fclose(file) == 0);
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
    CHECK(retro_load_game(&game));
    for (i = 0; i < 4000 && title_frames == 0 && shutdowns == 0; ++i) retro_run();
    if (title_frames == 0 || shutdowns != 0)
        fprintf(stderr, "1nvader trace: frames %u, shutdowns %u, %s\n", i, shutdowns, last_error);
    CHECK(title_frames != 0 && shutdowns == 0);
    retro_unload_game();
    retro_deinit();
    free(source);
    return 0;
}
