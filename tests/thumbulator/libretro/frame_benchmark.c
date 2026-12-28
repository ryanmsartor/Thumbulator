// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#include "libretro.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static const char *system_dir, *backend;
static bool shutdown_requested;
static bool RETRO_CALLCONV environment(unsigned cmd, void *data)
{
    if (cmd == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY) { *(const char **)data = system_dir; return true; }
    if (cmd == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT) return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_XRGB8888;
    if (cmd == RETRO_ENVIRONMENT_GET_VARIABLE) {
        struct retro_variable *v = data;
        if (strcmp(v->key, "thumbulator_execution_backend") == 0) { v->value = backend; return true; }
        if (strcmp(v->key, "thumbulator_audio_model") == 0) { v->value = "LLE"; return true; }
        return false;
    }
    if (cmd == RETRO_ENVIRONMENT_SHUTDOWN) { shutdown_requested = true; return true; }
    return false;
}
static void RETRO_CALLCONV video(const void *data, unsigned w, unsigned h, size_t pitch)
{ (void)data; (void)w; (void)h; (void)pitch; }
static size_t RETRO_CALLCONV audio(const int16_t *samples, size_t frames)
{ (void)samples; return frames; }
static void RETRO_CALLCONV poll_input(void) {}
static int16_t RETRO_CALLCONV input(unsigned p, unsigned d, unsigned i, unsigned id)
{ (void)p; (void)d; (void)i; (void)id; return 0; }
static unsigned long long now_ns(void)
{ struct timespec t; if (clock_gettime(CLOCK_MONOTONIC, &t)) return 0; return (unsigned long long)t.tv_sec * 1000000000ull + t.tv_nsec; }
int main(int argc, char **argv)
{
    if (argc != 6 || (strcmp(argv[3], "Interpreter") && strcmp(argv[3], "JIT (experimental)"))) {
        fprintf(stderr, "usage: %s SYSTEM_DIR GAME.py 'Interpreter|JIT (experimental)' WARMUP_FRAMES FRAMES\n", argv[0]); return 2;
    }
    char *end; errno = 0; unsigned long warmup = strtoul(argv[4], &end, 10);
    if (errno || *end || argv[4][0] == '-' || warmup > 10000000) { fprintf(stderr, "invalid warmup frame count\n"); return 2; }
    errno = 0; unsigned long frames = strtoul(argv[5], &end, 10);
    if (errno || *end || argv[5][0] == '-' || frames == 0 || frames > 10000000) { fprintf(stderr, "invalid frame count\n"); return 2; }
    FILE *file = fopen(argv[2], "rb");
    if (!file || fseek(file, 0, SEEK_END)) { fprintf(stderr, "cannot open game\n"); return 1; }
    long size = ftell(file);
    if (size <= 0 || size > 1024 * 1024 || fseek(file, 0, SEEK_SET)) { fclose(file); fprintf(stderr, "invalid game size\n"); return 1; }
    char *source = malloc((size_t)size);
    if (!source || fread(source, 1, (size_t)size, file) != (size_t)size) { fclose(file); free(source); return 1; }
    fclose(file); system_dir = argv[1]; backend = argv[3];
    struct retro_game_info game = { .path = argv[2], .data = source, .size = (size_t)size };
    retro_set_environment(environment); retro_set_video_refresh(video); retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll_input); retro_set_input_state(input); retro_init();
    if (!retro_load_game(&game)) { fprintf(stderr, "content load failed\n"); retro_deinit(); free(source); return 1; }
    unsigned long warmed = 0;
    while (warmed < warmup && !shutdown_requested) { retro_run(); ++warmed; }
    if (shutdown_requested) {
        fprintf(stderr, "content stopped during warmup after %lu frames\n", warmed);
        retro_unload_game(); retro_deinit(); free(source); return 1;
    }
    unsigned long long start = now_ns();
    if (!start) { fprintf(stderr, "clock failed\n"); retro_unload_game(); retro_deinit(); free(source); return 1; }
    unsigned long done = 0;
    while (done < frames && !shutdown_requested) { retro_run(); ++done; }
    unsigned long long end_ns = now_ns();
    retro_unload_game(); retro_deinit(); free(source);
    if (!end_ns || shutdown_requested || done != frames) { fprintf(stderr, "content stopped after %lu timed frames\n", done); return 1; }
    printf("%llu\n", end_ns - start); return 0;
}
