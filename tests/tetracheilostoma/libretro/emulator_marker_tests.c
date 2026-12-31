// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#define _POSIX_C_SOURCE 200809L
#include "libretro.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
static const char *marker_option;
static unsigned seen_hidden, seen_exposed, shutdowns;
static bool RETRO_CALLCONV environment(unsigned cmd, void *data)
{
    if (cmd == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT) return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_XRGB8888;
    if (cmd == RETRO_ENVIRONMENT_GET_VARIABLE) {
        struct retro_variable *v = data;
        if (strcmp(v->key, "tetracheilostoma_mask_emulator") == 0 && marker_option != NULL) {
            v->value = marker_option; return true;
        }
    }
    if (cmd == RETRO_ENVIRONMENT_SHUTDOWN) { ++shutdowns; return true; }
    return false;
}
static void RETRO_CALLCONV video(const void *data, unsigned w, unsigned h, size_t pitch)
{
    if (!data || w != 72 || h != 40 || pitch != 72 * sizeof(uint32_t)) return;
    const uint32_t *pixels = data;
    if (pixels[0] && !pixels[1]) ++seen_exposed;
    if (!pixels[0] && pixels[1]) ++seen_hidden;
}
static size_t RETRO_CALLCONV audio(const int16_t *data, size_t frames) { (void)data; return frames; }
static void RETRO_CALLCONV poll_input(void) {}
static int16_t RETRO_CALLCONV input(unsigned p, unsigned d, unsigned i, unsigned id)
{ (void)p; (void)d; (void)i; (void)id; return 0; }
static int wait_for(unsigned *count)
{
    const struct timespec delay = { 0, 1000000 };
    *count = 0;
    for (unsigned i = 0; i < 3000 && !*count && !shutdowns; ++i) { retro_run(); nanosleep(&delay, NULL); }
    return *count && !shutdowns;
}
int main(void)
{
    static const char source[] =
        "import thumby\n"
        "try:\n"
        "    import emulator\n"
        "    x = 0\n"
        "except ImportError:\n"
        "    x = 1\n"
        "thumby.display.setPixel(x, 0, 1)\n"
        "while True: thumby.display.update()\n";
    struct retro_game_info game = { .path = "BadApple.py", .data = source, .size = sizeof(source) - 1 };
    retro_set_environment(environment); retro_set_video_refresh(video); retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll_input); retro_set_input_state(input); retro_init();
    CHECK(retro_load_game(&game));
    CHECK(wait_for(&seen_hidden)); /* Missing frontend option means masked. */
    marker_option = "Disabled";
    seen_exposed = 0;
    for (unsigned i = 0; i < 10; ++i) retro_run();
    CHECK(seen_exposed == 0); /* Running game retains its original setting. */
    retro_reset();
    CHECK(wait_for(&seen_exposed)); /* No special handling for BadApple.py. */
    marker_option = "Enabled";
    retro_reset();
    CHECK(wait_for(&seen_hidden));
    retro_unload_game(); retro_deinit();
    return 0;
}
