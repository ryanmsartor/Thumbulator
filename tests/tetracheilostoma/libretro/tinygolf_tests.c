// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#define _POSIX_C_SOURCE 200809L
#include "libretro.h"
#include "worker_files.h"
#include "../file_helpers.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
static const char *system_directory;
static char save_directory[] = "/tmp/tetra-tinygolf-XXXXXX";
static unsigned frames, changes, audio_calls, shutdowns, phase;
static bool settings_mode, expose_marker;
static uint64_t last_hash, nonzero;
static bool have_hash, positive, negative;
static bool RETRO_CALLCONV environment(unsigned command, void *data)
{
    if (command == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY) { *(const char **)data = system_directory; return true; }
    if (command == RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY) { *(const char **)data = save_directory; return true; }
    if (command == RETRO_ENVIRONMENT_GET_VARIABLE) {
        struct retro_variable *var = data;
        if (strcmp(var->key, "tetracheilostoma_mask_emulator") == 0) {
            var->value = expose_marker ? "Disabled" : "Enabled";
            return true;
        }
    }
    if (command == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT) return *(const enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_XRGB8888;
    if (command == RETRO_ENVIRONMENT_SHUTDOWN) { ++shutdowns; return true; }
    return false;
}
static void RETRO_CALLCONV video(const void *data, unsigned width, unsigned height, size_t pitch)
{
    if (!data || width != 72 || height != 40 || pitch != 72 * sizeof(uint32_t)) return;
    const uint32_t *pixels = data; uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < 72 * 40; ++i) { hash ^= pixels[i]; hash *= UINT64_C(1099511628211); }
    if (have_hash && hash != last_hash) ++changes;
    have_hash = true; last_hash = hash; ++frames;
}
static size_t RETRO_CALLCONV audio(const int16_t *samples, size_t count)
{
    ++audio_calls;
    for (size_t i = 0; samples && i < count * 2; ++i) {
        if (samples[i]) ++nonzero;
        positive |= samples[i] > 0; negative |= samples[i] < 0;
    }
    return count;
}
static void RETRO_CALLCONV poll_input(void) {}
static int16_t RETRO_CALLCONV input(unsigned p, unsigned d, unsigned i, unsigned id)
{
    if (p != 0 || d != RETRO_DEVICE_JOYPAD || i != 0) return 0;
    if (settings_mode && phase == 0) {
        if (id == RETRO_DEVICE_ID_JOYPAD_DOWN) return frames >= 100 && frames < 106;
        if (id == RETRO_DEVICE_ID_JOYPAD_A) return frames >= 200 && frames < 206;
        return 0;
    }
    return id == RETRO_DEVICE_ID_JOYPAD_A && frames > 90 && frames % 120 < 5;
}

int main(int argc, char **argv)
{
    unsigned char *source; size_t length;
    CHECK(argc == 4);
    CHECK(strcmp(argv[3], "masked") == 0 || strcmp(argv[3], "exposed") == 0 ||
          strcmp(argv[3], "settings") == 0);
    settings_mode = strcmp(argv[3], "settings") == 0;
    expose_marker = strcmp(argv[3], "exposed") == 0;
    CHECK(mkdtemp(save_directory) != NULL);
    system_directory = argv[1]; source = read_file(argv[2], &length);
    CHECK(source && length);
    struct retro_game_info game = { .path = argv[2], .data = source, .size = length };
    retro_set_environment(environment); retro_set_video_refresh(video); retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll_input); retro_set_input_state(input); retro_init();
    CHECK(retro_load_game(&game));
    const struct timespec delay = { 0, 16666667 };
    if (settings_mode) {
        char path[512];
        unsigned char bytes[12];
        for (unsigned i = 0; i < 300 && !shutdowns; ++i) { retro_run(); nanosleep(&delay, NULL); }
        CHECK(!shutdowns && frames == 300);
        CHECK(snprintf(path, sizeof(path), "%s/tetracheilostoma/Saves/TinyGolf.bin", save_directory) < (int)sizeof(path));
        FILE *file = fopen(path, "rb");
        CHECK(file && fread(bytes, 1, sizeof(bytes), file) == sizeof(bytes));
        CHECK(fclose(file) == 0 && bytes[0] == 1 && bytes[1] == 0);
        retro_unload_game();
        phase = 1; frames = changes = audio_calls = shutdowns = 0; have_hash = false;
        CHECK(retro_load_game(&game));
    }
    unsigned target = expose_marker ? 720 : 960;
    for (unsigned i = 0; i < target && !shutdowns; ++i) { retro_run(); nanosleep(&delay, NULL); }
    CHECK(!shutdowns && frames == target && changes > 10 && audio_calls == target);
    retro_unload_game(); retro_deinit(); free(source);
    tetracheilostoma_worker_files_remove_directory(save_directory);
    return 0;
}
