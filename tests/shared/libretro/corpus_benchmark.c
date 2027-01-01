// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "libretro.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static const char *system_dir, *backend;
static bool shutdown_requested;
static volatile sig_atomic_t stop_requested;

static void request_stop(int signal_number)
{
    (void)signal_number;
    stop_requested = 1;
}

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

static bool read_clock(clockid_t clock, uint64_t *value)
{
    struct timespec now;
    if (clock_gettime(clock, &now) != 0) return false;
    *value = (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec;
    return true;
}

#if defined(TETRACHEILOSTOMA_CORPUS_BENCHMARK)
/* The benchmark process owns exactly one child: the production worker. */
static bool worker_cpu_clock(clockid_t *clock)
{
    char path[80];
    long child;
    FILE *file;
    if (snprintf(path, sizeof(path), "/proc/%ld/task/%ld/children", (long)getpid(), (long)getpid()) >= (int)sizeof(path))
        return false;
    file = fopen(path, "r");
    if (file == NULL) return false;
    bool found = fscanf(file, "%ld", &child) == 1 && child > 0;
    fclose(file);
    return found && clock_getcpuclockid((pid_t)child, clock) == 0;
}
#endif

#ifdef TETRACHEILOSTOMA_CORPUS_BENCHMARK
/* Drive a production Tetra core at its advertised 60 Hz. */
static bool run_frames(unsigned long count, uint64_t *deadline, unsigned long *done)
{
    const uint64_t hz = 60;
    uint64_t start = *deadline;
    for (*done = 0; *done < count && !shutdown_requested && !stop_requested; ++*done) {
        struct timespec target;
        int error;
        uint64_t next = start + ((uint64_t)(*done + 1) * UINT64_C(1000000000)) / hz;
        uint64_t now;
        retro_run();
        if (!read_clock(CLOCK_MONOTONIC, &now)) return false;
        /* Do not replay a burst of frontend ticks after a long scheduling gap. */
        if (now > next && now - next > UINT64_C(1000000000) / hz) {
            start += now - next;
            next = now;
        }
        target.tv_sec = (time_t)(next / UINT64_C(1000000000));
        target.tv_nsec = (long)(next % UINT64_C(1000000000));
        do { error = clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &target, NULL); }
        while (error == EINTR && !stop_requested);
        if (stop_requested) break;
        if (error != 0) return false;
    }
    *deadline = start + (uint64_t)(*done) * UINT64_C(1000000000) / hz;
    return !shutdown_requested && !stop_requested && *done == count;
}
#else
static bool run_frames(unsigned long count, uint64_t *deadline, unsigned long *done)
{
    (void)deadline;
    for (*done = 0; *done < count && !shutdown_requested && !stop_requested; ++*done) retro_run();
    return !shutdown_requested && !stop_requested && *done == count;
}
#endif

int main(int argc, char **argv)
{
    char *end, *source = NULL;
    FILE *file = NULL;
    long size;
    unsigned long warmup, frames, done;
    uint64_t start_self, end_self, start_worker = 0, end_worker = 0, start_wall = 0, end_wall = 0, deadline = 0;
    int result_fd = -1, null_fd = -1, result = 1;
    bool loaded = false;
    struct sigaction action = { 0 };
#if defined(TETRACHEILOSTOMA_CORPUS_BENCHMARK) || defined(TETRACHEILOSTOMA_WALL_BENCHMARK)
#ifdef TETRACHEILOSTOMA_CORPUS_BENCHMARK
    clockid_t child_clock;
#endif
    const char *required_backend = "Tetracheilostoma";
#else
    const char *required_backend = NULL;
#endif
    if (argc != 6 || (required_backend != NULL ? strcmp(argv[3], required_backend) != 0 :
                      strcmp(argv[3], "Interpreter") != 0 && strcmp(argv[3], "JIT") != 0 &&
                      strcmp(argv[3], "JIT (experimental)") != 0)) {
        fprintf(stderr, "usage: %s SYSTEM_DIR GAME.py BACKEND WARMUP_FRAMES FRAMES\n", argv[0]); return 2;
    }
    action.sa_handler = request_stop;
    if (sigemptyset(&action.sa_mask) != 0 || sigaction(SIGTERM, &action, NULL) != 0) {
        fprintf(stderr, "cannot configure timeout handling\n"); return 1;
    }
    errno = 0; warmup = strtoul(argv[4], &end, 10);
    if (errno || *end || argv[4][0] == '-' || warmup > 10000000) { fprintf(stderr, "invalid warmup frame count\n"); return 2; }
    errno = 0; frames = strtoul(argv[5], &end, 10);
    if (errno || *end || argv[5][0] == '-' || frames == 0 || frames > 10000000) { fprintf(stderr, "invalid frame count\n"); return 2; }
    file = fopen(argv[2], "rb");
    if (file == NULL || fseek(file, 0, SEEK_END) != 0) { fprintf(stderr, "cannot open game\n"); goto cleanup; }
    size = ftell(file);
    if (size <= 0 || size > 1024 * 1024 || fseek(file, 0, SEEK_SET) != 0) { fprintf(stderr, "invalid game size\n"); goto cleanup; }
    source = malloc((size_t)size);
    if (source == NULL || fread(source, 1, (size_t)size, file) != (size_t)size) { fprintf(stderr, "could not read game\n"); goto cleanup; }
    fclose(file); file = NULL;
    /* Game code and workers may print; reserve stdout for the numeric result. */
    result_fd = dup(STDOUT_FILENO);
    null_fd = open("/dev/null", O_WRONLY);
    if (result_fd < 0 || null_fd < 0 || fcntl(result_fd, F_SETFD, FD_CLOEXEC) != 0 ||
        dup2(null_fd, STDOUT_FILENO) < 0) { fprintf(stderr, "cannot reserve benchmark output\n"); goto cleanup; }
    close(null_fd); null_fd = -1;
    system_dir = argv[1]; backend = argv[3];
    struct retro_game_info game = { .path = argv[2], .data = source, .size = (size_t)size };
    retro_set_environment(environment); retro_set_video_refresh(video); retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll_input); retro_set_input_state(input); retro_init();
    if (!retro_load_game(&game)) { fprintf(stderr, "content load failed\n"); goto deinit; }
    loaded = true;
#ifdef TETRACHEILOSTOMA_CORPUS_BENCHMARK
    if (!worker_cpu_clock(&child_clock)) { fprintf(stderr, "cannot read worker CPU clock\n"); goto deinit; }
    if (!read_clock(CLOCK_MONOTONIC, &deadline)) { fprintf(stderr, "cannot read monotonic clock\n"); goto deinit; }
#endif
    if (!run_frames(warmup, &deadline, &done)) { fprintf(stderr, "content stopped during warmup after %lu frames\n", done); goto deinit; }
#if defined(TETRACHEILOSTOMA_WALL_BENCHMARK)
    if (!read_clock(CLOCK_MONOTONIC, &start_wall)) { fprintf(stderr, "cannot read monotonic clock\n"); goto deinit; }
#else
    if (!read_clock(CLOCK_PROCESS_CPUTIME_ID, &start_self)) { fprintf(stderr, "cannot read process CPU clock\n"); goto deinit; }
#ifdef TETRACHEILOSTOMA_CORPUS_BENCHMARK
    if (!read_clock(child_clock, &start_worker)) { fprintf(stderr, "cannot read worker CPU clock\n"); goto deinit; }
#endif
#endif
    if (!run_frames(frames, &deadline, &done)) { fprintf(stderr, "content stopped after %lu measured frames\n", done); goto deinit; }
#if defined(TETRACHEILOSTOMA_WALL_BENCHMARK)
    if (!read_clock(CLOCK_MONOTONIC, &end_wall) || end_wall < start_wall) {
        fprintf(stderr, "invalid wall clock reading\n"); goto deinit;
    }
#else
#ifdef TETRACHEILOSTOMA_CORPUS_BENCHMARK
    if (!read_clock(child_clock, &end_worker)) { fprintf(stderr, "worker stopped before measurement ended\n"); goto deinit; }
#endif
    if (!read_clock(CLOCK_PROCESS_CPUTIME_ID, &end_self) || end_self < start_self || end_worker < start_worker) {
        fprintf(stderr, "invalid CPU clock reading\n"); goto deinit;
    }
#endif
#if defined(TETRACHEILOSTOMA_WALL_BENCHMARK)
    if (dprintf(result_fd, "%llu\n", (unsigned long long)(end_wall - start_wall)) < 0) goto deinit;
#else
    if (dprintf(result_fd, "%llu\n", (unsigned long long)(end_self - start_self + end_worker - start_worker)) < 0) goto deinit;
#endif
    result = 0;
deinit:
    if (loaded) retro_unload_game();
    retro_deinit();
cleanup:
    if (file != NULL) fclose(file);
    if (null_fd >= 0) close(null_fd);
    if (result_fd >= 0) close(result_fd);
    free(source);
    return result;
}
