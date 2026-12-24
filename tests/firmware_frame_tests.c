// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "libretro.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static char system_dir[] = "/tmp/thumbulator-firmware-XXXXXX";
static unsigned videos, polls, reads, audio_frames, errors, shutdowns;
static uint8_t uf2[4u * 1024u * 1024u];

static void RETRO_CALLCONV log_message(enum retro_log_level level, const char *format, ...)
{
    (void)format;
    if (level == RETRO_LOG_ERROR) ++errors;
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
    if (command == RETRO_ENVIRONMENT_SHUTDOWN) {
        ++shutdowns;
        return true;
    }
    return false;
}

static void RETRO_CALLCONV video(const void *data, unsigned width, unsigned height, size_t pitch)
{
    const uint32_t *pixels = data;
    size_t i;
    if (pixels == NULL || width != 72 || height != 40 || pitch != 72 * sizeof(*pixels)) return;
    for (i = 0; i < 72 * 40; ++i) if (pixels[i] != 0) return;
    ++videos;
}

static size_t RETRO_CALLCONV audio(const int16_t *samples, size_t frames)
{
    size_t i;
    if (samples == NULL) return 0;
    for (i = 0; i < 2 * frames; ++i) if (samples[i] != 0) return 0;
    audio_frames += (unsigned)frames;
    return frames;
}

static void RETRO_CALLCONV poll(void) { ++polls; }
static int16_t RETRO_CALLCONV input(unsigned port, unsigned device, unsigned index, unsigned id)
{
    (void)port; (void)device; (void)index; (void)id;
    ++reads;
    return 0;
}

int main(int argc, char **argv)
{
    static const char python[] = "while True: pass\n";
    uint8_t rom[16u * 1024u] = { 0 };
    struct retro_game_info game = { NULL, uf2, sizeof(uf2), NULL };
    char path[128];
    FILE *file;
    CHECK(argc == 2 && mkdtemp(system_dir) != NULL);
    CHECK(snprintf(path, sizeof(path), "%s/bootrom.bin", system_dir) > 0);
    rom[2] = 4; rom[3] = 0x20;
    rom[4] = 1; rom[5] = 1;
    rom[0x100] = 0xfe; rom[0x101] = 0xe7;
    file = fopen(path, "wb");
    CHECK(file != NULL && fwrite(rom, 1, sizeof(rom), file) == sizeof(rom) && fclose(file) == 0);
    file = fopen(argv[1], "rb");
    CHECK(file != NULL && fread(uf2, 1, sizeof(uf2), file) == sizeof(uf2) &&
          fgetc(file) == EOF && !ferror(file) && fclose(file) == 0);
    retro_set_environment(environment);
    retro_set_video_refresh(video);
    retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll);
    retro_set_input_state(input);
    retro_init();
    CHECK(retro_load_game(&game));
    retro_run();
    CHECK(videos == 1 && polls == 1 && reads == 6 && audio_frames == 800);
    retro_set_controller_port_device(0, RETRO_DEVICE_NONE);
    retro_run();
    CHECK(videos == 2 && polls == 2 && reads == 6 && audio_frames == 1600);
    retro_reset();
    retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    retro_run();
    CHECK(videos == 3 && polls == 3 && reads == 12 && audio_frames == 2400);
    CHECK(errors == 0 && shutdowns == 0);
    retro_unload_game();
    retro_run();
    CHECK(videos == 3 && polls == 3);
    rom[0x100] = 0x40; rom[0x101] = 0xbf;
    rom[0x102] = 0x20; rom[0x103] = 0xbf;
    rom[0x104] = 0x20; rom[0x105] = 0xbf;
    rom[0x106] = 0x00; rom[0x107] = 0xde;
    file = fopen(path, "wb");
    CHECK(file != NULL && fwrite(rom, 1, sizeof(rom), file) == sizeof(rom) && fclose(file) == 0);
    CHECK(retro_load_game(&game));
    retro_run();
    retro_run();
    CHECK(videos == 5 && polls == 5 && reads == 24 && audio_frames == 4000);
    CHECK(errors == 0 && shutdowns == 0);
    retro_unload_game();
    game.path = "game.py";
    game.data = python;
    game.size = sizeof(python) - 1;
    CHECK(!retro_load_game(&game));
    CHECK(errors == 1 && shutdowns == 0);
    retro_deinit();
    CHECK(unlink(path) == 0 && rmdir(system_dir) == 0);
    return 0;
}
