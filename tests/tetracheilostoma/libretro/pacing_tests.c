// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "libretro.h"
#include "../../../src/tetracheilostoma/libretro/pacing.h"
#include "../../../src/tetracheilostoma/runtime/worker_clock.h"
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
static char system_dir[] = "/tmp/tetra-pacing-XXXXXX";
static bool fastforward, shutdown_requested, bad_audio;
static float requested_rate;
static unsigned frames, changes, audio_calls;
static uint32_t last_pixel;
static uint64_t monotonic_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) return 0;
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}
static bool RETRO_CALLCONV environment(unsigned command, void *data)
{
    if (command == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY) { *(const char **)data = system_dir; return true; }
    if (command == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT) return *(const enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_XRGB8888;
    if (command == RETRO_ENVIRONMENT_GET_FASTFORWARDING) { *(bool *)data = fastforward; return true; }
    if (command == RETRO_ENVIRONMENT_GET_THROTTLE_STATE && requested_rate > 0) {
        struct retro_throttle_state *state = data;
        state->mode = RETRO_THROTTLE_FAST_FORWARD;
        state->rate = requested_rate;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SHUTDOWN) { shutdown_requested = true; return true; }
    return false;
}
static void RETRO_CALLCONV video(const void *data, unsigned width, unsigned height, size_t pitch)
{
    if (data == NULL || width != 72 || height != 40 || pitch != 72 * sizeof(uint32_t)) return;
    uint32_t pixel = *(const uint32_t *)data;
    if (pixel != last_pixel) { ++changes; last_pixel = pixel; }
    ++frames;
}
static size_t RETRO_CALLCONV audio(const int16_t *data, size_t count)
{
    if (data == NULL || count != 800) bad_audio = true;
    else for (size_t i = 0; i < count * 2; ++i)
        if (data[i] > 8192 || data[i] < -8192) bad_audio = true;
    ++audio_calls;
    return count;
}
static void RETRO_CALLCONV poll_input(void) {}
static int16_t RETRO_CALLCONV input(unsigned port, unsigned device, unsigned index, unsigned id)
{ (void)port; (void)device; (void)index; (void)id; return 0; }
static void sleep_ns(uint64_t ns)
{
    struct timespec delay = { (time_t)(ns / 1000000000u), (long)(ns % 1000000000u) };
    while (nanosleep(&delay, &delay) != 0 && errno == EINTR) {}
}
static void run_for_interval(uint64_t duration, uint64_t interval)
{
    uint64_t start = monotonic_ns(), next = start;
    while (monotonic_ns() - start < duration && !shutdown_requested) {
        retro_run();
        if (interval != 0) {
            uint64_t now;
            next += interval;
            now = monotonic_ns();
            if (next > now) sleep_ns(next - now);
        }
    }
}
static void run_for(uint64_t duration, bool paced)
{
    run_for_interval(duration, paced ? UINT64_C(16666667) : 0);
}

static int test_observed_clock_rate(void)
{
    tetracheilostoma_pacing pacing = { 0 };
    uint64_t start = monotonic_ns(), next = start;
    uint32_t rate = 0;
    fastforward = true;
    requested_rate = 120; /* Observed cadence, not this hint, controls the clock. */
    while (monotonic_ns() - start < UINT64_C(350000000)) {
        rate = tetracheilostoma_pacing_update(&pacing, environment, 60);
        next += UINT64_C(2083333);
        uint64_t now = monotonic_ns();
        if (next > now) sleep_ns(next - now);
    }
    CHECK(rate > 6 * TETRACHEILOSTOMA_CLOCK_ONE && rate < 10 * TETRACHEILOSTOMA_CLOCK_ONE);
    fastforward = false;
    CHECK(tetracheilostoma_pacing_update(&pacing, environment, 60) == TETRACHEILOSTOMA_CLOCK_ONE);
    return 0;
}

int main(int argc, char **argv)
{
    static const char source[] =
        "import thumby\n"
        "thumby.display.setFPS(60)\n"
        "thumby.audio.play(440, 10000)\n"
        "i=0\n"
        "while True:\n"
        "    thumby.display.setPixel(0,0,i & 1)\n"
        "    thumby.display.update()\n"
        "    i+=1\n";
    struct retro_game_info game = { "pacing.py", source, sizeof(source) - 1, NULL };
    char directory[256], worker[320];
    unsigned normal_frames, normal_changes, fast_frames, fast_changes, normal_audio, fast_audio;
    CHECK(argc == 2 && test_observed_clock_rate() == 0 && mkdtemp(system_dir) != NULL);
    CHECK(snprintf(directory, sizeof(directory), "%s/thumby", system_dir) < (int)sizeof(directory));
    CHECK(snprintf(worker, sizeof(worker), "%s/tetracheilostoma_worker", directory) < (int)sizeof(worker));
    CHECK(mkdir(directory, 0700) == 0 && symlink(argv[1], worker) == 0);
    retro_set_environment(environment);
    retro_set_video_refresh(video);
    retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll_input);
    retro_set_input_state(input);
    retro_init();
    CHECK(retro_load_game(&game));
    run_for(200000000u, true);
    CHECK(!shutdown_requested);
    frames = changes = audio_calls = 0;
    run_for(500000000u, true);
    normal_frames = frames; normal_changes = changes; normal_audio = audio_calls;
    fastforward = true;
    requested_rate = 120;
    frames = changes = audio_calls = 0;
    run_for_interval(500000000u, 8333333u);
    CHECK(frames >= 50 && frames <= 65 && audio_calls == frames);
    requested_rate = 480;
    run_for_interval(300000000u, 2083333u);
    frames = changes = audio_calls = 0;
    run_for_interval(500000000u, 2083333u);
    fast_frames = frames; fast_changes = changes; fast_audio = audio_calls;
    CHECK(!shutdown_requested && !bad_audio);
    CHECK(normal_frames >= 25 && normal_frames <= 35 && normal_audio == normal_frames);
    CHECK(fast_frames >= 200 && fast_frames <= 260 && fast_audio == fast_frames);
    CHECK(normal_changes >= 15 && fast_changes >= normal_changes * 2);
    requested_rate = 0; /* Unlimited frontend: the core must not sleep to throttle it. */
    frames = changes = audio_calls = 0;
    run_for(350000000u, false);
    CHECK(frames > 350 && changes >= 2 && audio_calls == frames && !shutdown_requested);
    fastforward = false;
    sleep_ns(250000000u); /* Frontend pause while the worker waits at a frame. */
    frames = changes = audio_calls = 0;
    run_for(150000000u, true);
    CHECK(!shutdown_requested && !bad_audio && frames <= 12 && audio_calls == frames);
    retro_unload_game();
    {
        static const char sleeping_source[] =
            "import thumby, time\n"
            "thumby.display.setPixel(0,0,1)\n"
            "thumby.display.update()\n"
            "time.sleep_ms(800)\n"
            "thumby.display.setPixel(0,0,0)\n"
            "while True: thumby.display.update()\n";
        static const char sleeping_us_source[] =
            "import thumby, time\n"
            "thumby.display.setPixel(0,0,1)\n"
            "thumby.display.update()\n"
            "time.sleep_us(800000)\n"
            "thumby.display.setPixel(0,0,0)\n"
            "while True: thumby.display.update()\n";
        static const char threaded_source[] =
            "import thumby, time, _thread\n"
            "def audio_thread():\n"
            "    while True: time.ticks_us()\n"
            "_thread.start_new_thread(audio_thread, ())\n"
            "thumby.display.setPixel(0,0,1)\n"
            "thumby.display.update()\n"
            "time.sleep_ms(800)\n"
            "thumby.display.setPixel(0,0,0)\n"
            "while True: thumby.display.update()\n";
        struct retro_game_info sleeping[] = {
            { "sleep.py", sleeping_source, sizeof(sleeping_source) - 1, NULL },
            { "sleep_us.py", sleeping_us_source, sizeof(sleeping_us_source) - 1, NULL },
            { "threads.py", threaded_source, sizeof(threaded_source) - 1, NULL }
        };
        for (unsigned i = 0; i < sizeof(sleeping) / sizeof(sleeping[0]); ++i) {
            fastforward = false;
            CHECK(retro_load_game(&sleeping[i]));
            run_for(150000000u, true);
            CHECK(last_pixel == 0x00ffffff);
            sleep_ns(1000000000u);
            run_for(150000000u, true);
            CHECK(!shutdown_requested && last_pixel == 0x00ffffff);
            fastforward = true;
            run_for(400000000u, false);
            CHECK(!shutdown_requested && last_pixel == 0);
            retro_unload_game();
        }
        fastforward = false;
        CHECK(retro_load_game(&sleeping[0]));
        run_for_interval(1200000000u, 33333333u);
        CHECK(!shutdown_requested && last_pixel == 0x00ffffff);
        run_for_interval(700000000u, 33333333u);
        CHECK(!shutdown_requested && last_pixel == 0);
        retro_unload_game();
    }
    retro_deinit();
    CHECK(unlink(worker) == 0 && rmdir(directory) == 0 && rmdir(system_dir) == 0);
    return 0;
}
