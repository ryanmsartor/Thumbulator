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
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
static const char *system_directory;
static char save_directory[] = "/tmp/tetra-compat-games-XXXXXX";
static unsigned frames, shutdowns, changes;
static uint64_t last_frame;
static bool have_frame;
static bool audio_mode, psdemo_mode, tinymine_mode, umby_mode, visible, positive, negative;
static uint64_t nonzero;
static bool RETRO_CALLCONV environment(unsigned cmd, void *data)
{
    if (cmd == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY) { *(const char **)data = system_directory; return true; }
    if (cmd == RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY) { *(const char **)data = save_directory; return true; }
    if (cmd == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT) return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_XRGB8888;
    if (cmd == RETRO_ENVIRONMENT_SHUTDOWN) { ++shutdowns; return true; }
    return false;
}
static void RETRO_CALLCONV video(const void *data, unsigned w, unsigned h, size_t pitch)
{
    if (!data || w != 72 || h != 40 || pitch != 72 * sizeof(uint32_t)) return;
    const uint32_t *pixels = data;
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < 72 * 40; ++i) { if (pixels[i]) visible = true; hash = (hash ^ pixels[i]) * UINT64_C(1099511628211); }
    if (have_frame && hash != last_frame) ++changes;
    last_frame = hash; have_frame = true;
    ++frames;
}
static size_t RETRO_CALLCONV audio(const int16_t *samples, size_t count)
{
    for (size_t i = 0; samples && i < count * 2; ++i) {
        if (samples[i]) ++nonzero;
        positive |= samples[i] > 0;
        negative |= samples[i] < 0;
    }
    return count;
}
static void RETRO_CALLCONV poll_input(void) {}
static int16_t RETRO_CALLCONV input(unsigned port, unsigned device, unsigned index, unsigned id)
{
    if (port != 0 || device != RETRO_DEVICE_JOYPAD || index != 0 || id != RETRO_DEVICE_ID_JOYPAD_A)
        return 0;
    if (psdemo_mode) return frames >= 300 && frames < 306;
    if (tinymine_mode) return frames >= 120 && frames % 240 < 120;
    return audio_mode && frames > 90 && frames % 120 < 5;
}
int main(int argc, char **argv)
{
    size_t length;
    unsigned char *source;
    FILE *diagnostics = NULL;
    int saved_stderr = -1;
    CHECK(argc == 4 && mkdtemp(save_directory) != NULL);
    CHECK(strcmp(argv[3], "audio") == 0 || strcmp(argv[3], "startup") == 0 ||
          strcmp(argv[3], "psdemo") == 0 || strcmp(argv[3], "tinymine") == 0 || strcmp(argv[3], "umby") == 0);
    audio_mode = strcmp(argv[3], "audio") == 0;
    psdemo_mode = strcmp(argv[3], "psdemo") == 0;
    tinymine_mode = strcmp(argv[3], "tinymine") == 0;
    umby_mode = strcmp(argv[3], "umby") == 0;
    system_directory = argv[1];
    source = read_file(argv[2], &length);
    CHECK(source && length);
    struct retro_game_info game = { .path = argv[2], .data = source, .size = length };
    retro_set_environment(environment); retro_set_video_refresh(video); retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll_input); retro_set_input_state(input); retro_init();
    if (psdemo_mode) {
        diagnostics = tmpfile();
        saved_stderr = dup(STDERR_FILENO);
        CHECK(diagnostics && saved_stderr >= 0 && dup2(fileno(diagnostics), STDERR_FILENO) >= 0);
    }
    CHECK(retro_load_game(&game));
    const struct timespec delay = { 0, 16666667 };
    unsigned target = tinymine_mode ? 900 : psdemo_mode ? 720 : audio_mode ? 420 : 180;
    for (unsigned i = 0; i < target && !shutdowns; ++i) { retro_run(); nanosleep(&delay, NULL); }
    retro_unload_game(); retro_deinit(); free(source);
    if (psdemo_mode) {
        char output[16384];
        fflush(stderr);
        CHECK(dup2(saved_stderr, STDERR_FILENO) >= 0 && close(saved_stderr) == 0);
        CHECK(fseek(diagnostics, 0, SEEK_SET) == 0);
        size_t n = fread(output, 1, sizeof(output) - 1, diagnostics);
        CHECK(!ferror(diagnostics) && fclose(diagnostics) == 0);
        output[n] = '\0';
        if (strstr(output, "Unhandled exception in thread") != NULL) {
            fprintf(stderr, "%s", output);
            CHECK(false);
        }
    }
    CHECK(!shutdowns && frames == target && visible);
    if (psdemo_mode || tinymine_mode || umby_mode) CHECK(changes > 10);
    if (tinymine_mode) {
        char path[512], content[512];
        CHECK(snprintf(path, sizeof(path), "%s/tetracheilostoma/Saves/Tinymine/persistent.json", save_directory) < (int)sizeof(path));
        FILE *file = fopen(path, "rb");
        CHECK(file != NULL);
        size_t n = fread(content, 1, sizeof(content) - 1, file);
        CHECK(!ferror(file) && fclose(file) == 0);
        content[n] = '\0';
        CHECK(strstr(content, "\"levelNumber\"") != NULL);
    }
    if (audio_mode || psdemo_mode) CHECK(nonzero > 1000 && positive && negative);
    tetracheilostoma_worker_files_remove_directory(save_directory);
    return 0;
}
