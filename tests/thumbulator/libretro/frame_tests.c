// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "libretro.h"

#include <stdarg.h>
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
static unsigned videos, polls, reads, audio_frames, errors, warnings, shutdowns;
static unsigned fastforward_updates;
static bool hold_r2, fastforwarding, partial_audio;
static bool variable_changed;
static const char *palette_value = "Light Mode";
static uint32_t expected_pixel = 0x00ffffff;
static uint8_t uf2[4u * 1024u * 1024u];
static char last_error[256];

static void put16(uint8_t *data, size_t offset, uint16_t value)
{
    data[offset] = (uint8_t)value;
    data[offset + 1] = (uint8_t)(value >> 8);
}

static void put32(uint8_t *data, size_t offset, uint32_t value)
{
    put16(data, offset, (uint16_t)value);
    put16(data, offset + 2, (uint16_t)(value >> 16));
}

static void emit_write(uint8_t *rom, size_t *pc, size_t *literals, uint32_t address, uint32_t value)
{
    put16(rom, *pc, (uint16_t)(0x4800u | ((*literals - ((*pc + 4) & ~3u)) / 4)));
    *pc += 2;
    put16(rom, *pc, (uint16_t)(0x4900u | ((*literals + 4 - ((*pc + 4) & ~3u)) / 4)));
    *pc += 2;
    put16(rom, *pc, 0x6001);
    *pc += 2;
    put32(rom, *literals, address);
    put32(rom, *literals + 4, value);
    *literals += 8;
}

static void RETRO_CALLCONV log_message(enum retro_log_level level, const char *format, ...)
{
    if (level == RETRO_LOG_ERROR) {
        va_list args;
        va_start(args, format);
        vsnprintf(last_error, sizeof(last_error), format, args);
        va_end(args);
        ++errors;
    }
    if (level == RETRO_LOG_WARN) ++warnings;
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
    if (command == RETRO_ENVIRONMENT_GET_VARIABLE) {
        struct retro_variable *variable = data;
        if (strcmp(variable->key, "thumbulator_palette") != 0) return false;
        variable->value = palette_value;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE) {
        *(bool *)data = variable_changed;
        variable_changed = false;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_GET_FASTFORWARDING) {
        *(bool *)data = fastforwarding;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_FASTFORWARDING_OVERRIDE) {
        const struct retro_fastforwarding_override *override = data;
        fastforwarding = override->fastforward;
        ++fastforward_updates;
        return true;
    }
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
    for (i = 0; i < 72 * 40; ++i) if (pixels[i] != expected_pixel) return;
    ++videos;
}

static size_t RETRO_CALLCONV audio(const int16_t *samples, size_t frames)
{
    size_t i;
    if (samples == NULL) return 0;
    for (i = 0; i < 2 * frames; ++i) if (samples[i] != 0) return 0;
    audio_frames += (unsigned)frames;
    return partial_audio ? frames / 2 : frames;
}

static void RETRO_CALLCONV poll(void) { ++polls; }
static int16_t RETRO_CALLCONV input(unsigned port, unsigned device, unsigned index, unsigned id)
{
    (void)port; (void)device; (void)index;
    ++reads;
    return id == RETRO_DEVICE_ID_JOYPAD_R2 && hold_r2;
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
    CHECK(videos == 1 && polls == 1 && reads == 7 && audio_frames == 800);
    palette_value = "invalid";
    variable_changed = true;
    retro_set_controller_port_device(0, RETRO_DEVICE_NONE);
    retro_run();
    CHECK(videos == 2 && polls == 2 && reads == 7 && audio_frames == 1600 && warnings == 1);
    palette_value = "Terminal";
    variable_changed = true;
    expected_pixel = 0;
    retro_reset();
    retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    retro_run();
    CHECK(videos == 3 && polls == 3 && reads == 14 && audio_frames == 2400);
    CHECK(errors == 0 && shutdowns == 0);
    palette_value = "Default";
    variable_changed = true;
    hold_r2 = true;
    retro_run();
    CHECK(fastforwarding && fastforward_updates == 1);
    retro_run();
    CHECK(fastforwarding && fastforward_updates == 1);
    hold_r2 = false;
    retro_run();
    CHECK(!fastforwarding && fastforward_updates == 2);
    hold_r2 = true;
    retro_run();
    CHECK(fastforwarding && fastforward_updates == 3);
    retro_set_controller_port_device(0, RETRO_DEVICE_NONE);
    CHECK(!fastforwarding && fastforward_updates == 4);
    retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    retro_run();
    CHECK(fastforwarding && fastforward_updates == 5);
    retro_unload_game();
    CHECK(!fastforwarding && fastforward_updates == 6);
    hold_r2 = false;
    retro_run();
    CHECK(videos == 8 && polls == 8);
    rom[0x100] = 0x40; rom[0x101] = 0xbf;
    rom[0x102] = 0x20; rom[0x103] = 0xbf;
    rom[0x104] = 0x20; rom[0x105] = 0xbf;
    rom[0x106] = 0x00; rom[0x107] = 0xde;
    file = fopen(path, "wb");
    CHECK(file != NULL && fwrite(rom, 1, sizeof(rom), file) == sizeof(rom) && fclose(file) == 0);
    CHECK(retro_load_game(&game));
    partial_audio = true;
    retro_run();
    retro_run();
    CHECK(warnings == 2 && shutdowns == 0);
    partial_audio = false;
    CHECK(videos == 10 && polls == 10 && reads == 63 && audio_frames == 8000);
    CHECK(errors == 0 && shutdowns == 0);
    retro_unload_game();
    game.path = "game.py";
    game.data = python;
    game.size = sizeof(python) - 1;
    CHECK(!retro_load_game(&game));
    CHECK(errors == 1 && shutdowns == 0);
    put32(rom, 0x40, 0x181);
    put16(rom, 0x100, 0x480b); put16(rom, 0x102, 0x490c);
    put16(rom, 0x104, 0x6001); put16(rom, 0x106, 0x480c);
    put16(rom, 0x108, 0x2101); put16(rom, 0x10a, 0x6001);
    put16(rom, 0x10c, 0x480b); put16(rom, 0x10e, 0x6001);
    put16(rom, 0x110, 0x480b); put16(rom, 0x112, 0x21c8);
    put16(rom, 0x114, 0x6001); put16(rom, 0x116, 0xbf40);
    put16(rom, 0x118, 0xbf20); put16(rom, 0x11a, 0xbf20);
    put16(rom, 0x11c, 0xe7fe); put16(rom, 0x180, 0xde00);
    put32(rom, 0x130, UINT32_C(0x4000f000));
    put32(rom, 0x134, UINT32_C(0x00200000));
    put32(rom, 0x138, UINT32_C(0x40054038));
    put32(rom, 0x13c, UINT32_C(0xe000e100));
    put32(rom, 0x140, UINT32_C(0x40054010));
    file = fopen(path, "wb");
    CHECK(file != NULL && fwrite(rom, 1, sizeof(rom), file) == sizeof(rom) && fclose(file) == 0);
    game.path = NULL;
    game.data = uf2;
    game.size = sizeof(uf2);
    CHECK(retro_load_game(&game));
    retro_run();
    CHECK(errors == 2 && shutdowns == 1 && strstr(last_error, "PC 00000180") != NULL);
    retro_unload_game();
    put16(rom, 0x100, 0x4817); put16(rom, 0x102, 0x4918);
    put16(rom, 0x104, 0x6001); put16(rom, 0x106, 0x4818);
    put16(rom, 0x108, 0x2107); put16(rom, 0x10a, 0x6001);
    put16(rom, 0x10c, 0x4817); put16(rom, 0x10e, 0x2102);
    put16(rom, 0x110, 0x6001); put16(rom, 0x112, 0x4817);
    put16(rom, 0x114, 0x6001); put16(rom, 0x116, 0x4817);
    put16(rom, 0x118, 0x21af); put16(rom, 0x11a, 0x6001);
    put16(rom, 0x11c, 0xe7fe);
    put32(rom, 0x160, UINT32_C(0x4000f000));
    put32(rom, 0x164, UINT32_C(0x00010000));
    put32(rom, 0x168, UINT32_C(0x4003c000));
    put32(rom, 0x16c, UINT32_C(0x4003c010));
    put32(rom, 0x170, UINT32_C(0x4003c004));
    put32(rom, 0x174, UINT32_C(0x4003c008));
    file = fopen(path, "wb");
    CHECK(file != NULL && fwrite(rom, 1, sizeof(rom), file) == sizeof(rom) && fclose(file) == 0);
    CHECK(retro_load_game(&game));
    retro_run();
    CHECK(errors == 3 && shutdowns == 2 && strstr(last_error, "display 2") != NULL &&
          strstr(last_error, "CPU") == NULL && strstr(last_error, "address") == NULL);
    retro_unload_game();
    {
        size_t pc = 0x100, literals = 0x300;
        unsigned pin;
        memset(rom + 0x100, 0, sizeof(rom) - 0x100);
        emit_write(rom, &pc, &literals, UINT32_C(0x40012004), UINT32_C(0x00010000));
        emit_write(rom, &pc, &literals, UINT32_C(0x4000f000), UINT32_C(0x00010120));
        emit_write(rom, &pc, &literals, UINT32_C(0x4003c000), 7);
        emit_write(rom, &pc, &literals, UINT32_C(0x4003c010), 2);
        emit_write(rom, &pc, &literals, UINT32_C(0x4003c004), 2);
        for (pin = 16; pin <= 20; ++pin)
            emit_write(rom, &pc, &literals, UINT32_C(0x40014004) + pin * 8,
                       pin == 18 || pin == 19 ? 1 : 5);
        emit_write(rom, &pc, &literals, UINT32_C(0xd0000024), UINT32_C(0x00130000));
        emit_write(rom, &pc, &literals, UINT32_C(0xd0000014), UINT32_C(0x00100000));
        emit_write(rom, &pc, &literals, UINT32_C(0x4003c008), 0xda);
        emit_write(rom, &pc, &literals, UINT32_C(0x4003c008), 0x02);
        emit_write(rom, &pc, &literals, UINT32_C(0x4003c008), 0xaf);
        put16(rom, pc, 0xe7fe);
        file = fopen(path, "wb");
        CHECK(file != NULL && fwrite(rom, 1, sizeof(rom), file) == sizeof(rom) && fclose(file) == 0);
        CHECK(retro_load_game(&game));
        retro_run();
        if (errors != 4 || shutdowns != 3 ||
            strstr(last_error, "display snapshot unsupported (mux 63, offset 0, start 0, COM 02") == NULL)
            fprintf(stderr, "display snapshot trace: errors %u shutdowns %u %s\n", errors, shutdowns, last_error);
        CHECK(errors == 4 && shutdowns == 3 &&
              strstr(last_error, "display snapshot unsupported (mux 63, offset 0, start 0, COM 02") != NULL);
        retro_unload_game();
    }
    retro_deinit();
    CHECK(unlink(path) == 0 && rmdir(system_dir) == 0);
    return 0;
}
