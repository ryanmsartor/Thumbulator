// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
/* The authentic game and audio assets are supplied by the caller. */
#include "libretro.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
static const char *system_directory;
static unsigned frames, menu_frame, shutdowns;
static uint64_t sound_samples;
static bool saw_menu, positive, negative;

static unsigned char *read_file(const char *path, size_t *length)
{
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    if (fseek(file, 0, SEEK_END) != 0) { fclose(file); return NULL; }
    long size = ftell(file);
    if (size <= 0 || fseek(file, 0, SEEK_SET) != 0) { fclose(file); return NULL; }
    unsigned char *data = malloc((size_t)size);
    if (!data) { fclose(file); return NULL; }
    size_t read = fread(data, 1, (size_t)size, file);
    int close_status = fclose(file);
    if (read != (size_t)size || close_status != 0) {
        free(data); return NULL;
    }
    *length = (size_t)size;
    return data;
}

static bool RETRO_CALLCONV environment(unsigned command, void *data)
{
    if (command == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY) {
        *(const char **)data = system_directory; return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT)
        return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_XRGB8888;
    if (command == RETRO_ENVIRONMENT_SHUTDOWN) { ++shutdowns; return true; }
    if (command == RETRO_ENVIRONMENT_GET_VARIABLE) {
        struct retro_variable *value = data;
        if (strcmp(value->key, "thumbulator_execution_backend") == 0) {
            value->value = "JIT"; return true;
        }
        if (strcmp(value->key, "thumbulator_use_parent") == 0) {
            value->value = "Enabled"; return true;
        }
    }
    return false;
}

static void RETRO_CALLCONV video(const void *data, unsigned width, unsigned height, size_t pitch)
{
    if (!data || width != 72 || height != 40 || pitch != 72 * sizeof(uint32_t)) return;
    const uint32_t *pixels = data;
    if (!saw_menu) {
        /* The first selection's rectangular outline identifies the menu, not
         * merely a visible boot or splash screen. */
        bool outline = true;
        for (unsigned x = 0; x < 18; ++x)
            outline &= pixels[2 * 72 + x] != 0 && pixels[19 * 72 + x] != 0;
        for (unsigned y = 2; y < 20; ++y)
            outline &= pixels[y * 72] != 0 && pixels[y * 72 + 17] != 0;
        if (outline && pixels[3 * 72 + 1] == 0) {
            saw_menu = true;
            menu_frame = frames;
        }
    }
    ++frames;
}
static size_t RETRO_CALLCONV audio(const int16_t *samples, size_t count)
{
    if (saw_menu && frames >= menu_frame + 30)
        for (size_t i = 0; samples && i < count * 2; ++i) {
            if (samples[i]) ++sound_samples;
            positive |= samples[i] > 0;
            negative |= samples[i] < 0;
        }
    return count;
}
static void RETRO_CALLCONV poll_input(void) {}
static int16_t RETRO_CALLCONV input(unsigned port, unsigned device, unsigned index, unsigned id)
{
    if (port || device != RETRO_DEVICE_JOYPAD || index || id != RETRO_DEVICE_ID_JOYPAD_A) return 0;
    if (!saw_menu) return frames >= 180 && frames % 120 < 8;
    return frames >= menu_frame + 20 && frames < menu_frame + 30;
}

int main(int argc, char **argv)
{
    CHECK(argc == 3);
    size_t length;
    unsigned char *source = read_file(argv[2], &length);
    CHECK(source && length);
    system_directory = argv[1];
    struct retro_game_info game = { .path = argv[2], .data = source, .size = length };
    retro_set_environment(environment); retro_set_video_refresh(video); retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll_input); retro_set_input_state(input); retro_init();
    CHECK(retro_load_game(&game));
    for (unsigned i = 0; i < 1200 && !shutdowns; ++i) {
        retro_run();
        if (saw_menu && frames >= menu_frame + 120 && sound_samples > 1000 && positive && negative) break;
    }
    retro_unload_game(); retro_deinit(); free(source);
    if (!saw_menu || sound_samples <= 1000 || !positive || !negative || shutdowns)
        fprintf(stderr, "Thexecutor: frames=%u menu=%d menu_frame=%u sound_samples=%llu signs=%d/%d shutdowns=%u\n",
                frames, saw_menu, menu_frame, (unsigned long long)sound_samples, positive, negative, shutdowns);
    CHECK(!shutdowns && saw_menu && sound_samples > 1000 && positive && negative);
    return 0;
}
