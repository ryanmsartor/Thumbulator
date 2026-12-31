// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
/* Synthetic firmware probe; the caller supplies the local, unmodified game and
 * its native library. The test does not contain or write either asset. */
#include "libretro.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
static const char *system_directory;
static bool ready, correct;
static unsigned observed[5];

static bool RETRO_CALLCONV environment(unsigned command, void *data)
{
    if (command == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY) {
        *(const char **)data = system_directory; return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT)
        return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_XRGB8888;
    if (command == RETRO_ENVIRONMENT_GET_VARIABLE) {
        struct retro_variable *value = data;
        if (strcmp(value->key, "thumbulator_execution_backend") == 0) {
            value->value = "JIT"; return true;
        }
    }
    return false;
}

static void RETRO_CALLCONV video(const void *data, unsigned width, unsigned height, size_t pitch)
{
    if (!data || width != 72 || height != 40 || pitch != 72 * sizeof(uint32_t)) return;
    const uint32_t *pixels = data;
    if (!pixels[0] || !pixels[71]) return;
    ready = true;
    for (unsigned row = 0; row < 5; ++row)
        for (unsigned bit = 0; bit < 16; ++bit)
            if (pixels[(row + 1) * 72 + bit]) observed[row] |= 1u << bit;
    correct = !pixels[70] && observed[0] == 661 && observed[1] == 9747 &&
              observed[2] == 638 && observed[3] == 44833 && observed[4] == 0;
}
static size_t RETRO_CALLCONV audio(const int16_t *samples, size_t count)
{ (void)samples; return count; }
static void RETRO_CALLCONV poll_input(void) {}
static int16_t RETRO_CALLCONV input(unsigned port, unsigned device, unsigned index, unsigned id)
{ (void)port; (void)device; (void)index; (void)id; return 0; }

int main(int argc, char **argv)
{
    static const char source[] =
        "import sys, thumby, array\n"
        "sys.path.append('/Games/DemoRT')\n"
        "thumby.display.fill(0)\n"
        "try:\n"
        " import thumbyrt\n"
        " a=array.array('B',[42]*2881)\n"
        " results=[]\n"
        " for x in (0,-400):\n"
        "  thumbyrt.productf(x,-800,-1500,a)\n"
        "  results.extend((sum(a[:2880]) & 65535, sum((i+1)*v for i,v in enumerate(a[:2880])) & 65535))\n"
        "  if a[2880] != 42 or any(v>1 for v in a[:2880]): raise ValueError()\n"
        " results.append(0)\n"
        " for row in range(5):\n"
        "  for bit in range(16):\n"
        "   if results[row] & (1<<bit): thumby.display.setPixel(bit,row+1,1)\n"
        "except Exception:\n"
        " thumby.display.setPixel(70,0,1)\n"
        "thumby.display.setPixel(0,0,1)\n"
        "thumby.display.setPixel(71,0,1)\n"
        "while True: thumby.display.update()\n";
    CHECK(argc == 3);
    system_directory = argv[1];
    struct retro_game_info game = { .path = argv[2], .data = source, .size = sizeof(source)-1 };
    retro_set_environment(environment); retro_set_video_refresh(video); retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll_input); retro_set_input_state(input); retro_init();
    CHECK(retro_load_game(&game));
    for (unsigned i = 0; i < 180000 && !ready; ++i) retro_run();
    retro_unload_game(); retro_deinit();
    if (!correct) fprintf(stderr, "raytrace probe: ready=%d, results=%u,%u,%u,%u,%u\n",
                          ready, observed[0], observed[1], observed[2], observed[3], observed[4]);
    CHECK(correct);
    return 0;
}
