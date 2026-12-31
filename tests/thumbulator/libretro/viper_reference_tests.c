// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#define _POSIX_C_SOURCE 200809L
#include "libretro.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
static const char *system_dir;
static unsigned matching_frames;
static unsigned observed_results;
static bool results_ready;
static bool RETRO_CALLCONV environment(unsigned command, void *data)
{
    if (command == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY) { *(const char **)data = system_dir; return true; }
    if (command == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT) return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_XRGB8888;
    if (command == RETRO_ENVIRONMENT_GET_VARIABLE) {
        struct retro_variable *v = data;
        if (strcmp(v->key, "thumbulator_execution_backend") == 0) { v->value = "JIT"; return true; }
    }
    return false;
}
static void RETRO_CALLCONV video(const void *data, unsigned w, unsigned h, size_t pitch)
{
    if (!data || w != 72 || h != 40 || pitch != 72 * sizeof(uint32_t)) return;
    const uint32_t *p = data;
    /* Markers at both ends avoid mistaking an initial display for the result. */
    if (!p[0] || !p[71]) return;
    results_ready = true;
    observed_results = 0;
    for (unsigned i = 1; i <= 14; ++i)
        if (p[i]) observed_results |= 1u << i;
    if (p[1] && !p[2] && !p[3] && p[4] && !p[5] && p[6] && p[7] &&
        p[8] && p[9] && !p[10] && p[11] && p[12] && p[13] && p[14])
        ++matching_frames;
}
static size_t RETRO_CALLCONV audio(const int16_t *samples, size_t count) { (void)samples; return count; }
static void RETRO_CALLCONV poll_input(void) {}
static int16_t RETRO_CALLCONV input(unsigned port, unsigned device, unsigned index, unsigned id)
{ (void)port; (void)device; (void)index; (void)id; return 0; }
int main(int argc, char **argv)
{
    static const char source[] =
        "import thumby, micropython\n"
        "class X: pass\n"
        "x=X()\n"
        "@micropython.viper\n"
        "def store(o):\n"
        "    o.value = 0 << 1 | 1\n"
        "@micropython.viper\n"
        "def shift(n:int) -> int:\n"
        "    return 1 << n\n"
        "@micropython.viper\n"
        "def signed_right(n:int, amount:int) -> int:\n"
        "    return n >> amount\n"
        "@micropython.viper\n"
        "def unsigned_right(n:uint, amount:int) -> uint:\n"
        "    return n >> amount\n"
        "@micropython.viper\n"
        "def add(a:int, b:int) -> int:\n"
        "    return a + b\n"
        "thumby.display.fill(0)\n"
        "try:\n"
        "    store(x)\n"
        "    if x.value == 0: thumby.display.setPixel(1,0,1)\n"
        "    elif x.value == 1: thumby.display.setPixel(2,0,1)\n"
        "    else: thumby.display.setPixel(3,0,1)\n"
        "    if shift(-1) == 0: thumby.display.setPixel(4,0,1)\n"
        "    else: thumby.display.setPixel(5,0,1)\n"
        "    if shift(0) == 1: thumby.display.setPixel(6,0,1)\n"
        "    if shift(32) == 0: thumby.display.setPixel(7,0,1)\n"
        "    if shift(256) == 1: thumby.display.setPixel(8,0,1)\n"
        "    if signed_right(-2, 1) == -1: thumby.display.setPixel(9,0,1)\n"
        "    if unsigned_right(4294967294, 1) == 2147483647: thumby.display.setPixel(11,0,1)\n"
        "    if signed_right(-2, 32) == -1: thumby.display.setPixel(12,0,1)\n"
        "    if unsigned_right(4294967294, 32) == 0: thumby.display.setPixel(13,0,1)\n"
        "    if add(2147483647, 1) == -2147483648: thumby.display.setPixel(14,0,1)\n"
        "except Exception:\n"
        "    thumby.display.setPixel(10,0,1)\n"
        "thumby.display.setPixel(0,0,1)\n"
        "thumby.display.setPixel(71,0,1)\n"
        "while True: thumby.display.update()\n";
    char directory[] = "/tmp/thumbulator-viper-reference-XXXXXX", path[128];
    CHECK(argc == 2 && mkdtemp(directory) != NULL);
    CHECK(snprintf(path, sizeof(path), "%s/ViperProbe.py", directory) < (int)sizeof(path));
    struct retro_game_info game = { .path = path, .data = source, .size = sizeof(source) - 1 };
    system_dir = argv[1];
    retro_set_environment(environment); retro_set_video_refresh(video); retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll_input); retro_set_input_state(input); retro_init();
    CHECK(retro_load_game(&game));
    for (unsigned i = 0; i < 12000 && !results_ready; ++i) retro_run();
    retro_unload_game(); retro_deinit();
    CHECK(rmdir(directory) == 0);
    if (!matching_frames) fprintf(stderr, "Viper result pixels: 0x%04x%s\n", observed_results,
                                  results_ready ? "" : " (no result frame)");
    CHECK(matching_frames != 0);
    return 0;
}
