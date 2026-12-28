// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "libretro.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static const char *system_dir;
static const char *audio_model_option = "LLE";
static const char *execution_backend_option = "Interpreter";
static uint8_t font[480];
static unsigned title_frames, gameplay_frames, move_frames, shutdowns;
static unsigned move_audio_frames, move_silent_frames;
static unsigned game_over_frames, restart_frames;
static uint32_t title_pixels[72 * 40];
static bool physical_x, press_left, press_right, press_down, check_gameplay, check_move, check_game_over;
static bool check_restart, fifteen, tinyblocks;
static unsigned blank_tile, expected_tile;
static unsigned physical_binding_a = RETRO_DEVICE_ID_JOYPAD_A;
static char last_error[256];
enum { LATENCY_FRAMES = 180, LATENCY_PIXELS = 72 * 40 };
static uint32_t *latency_reference;
static unsigned latency_frame, latency_first_difference;
static bool latency_record, latency_compare;

static void RETRO_CALLCONV log_message(enum retro_log_level level, const char *format, ...)
{
    va_list args;
    if (level != RETRO_LOG_ERROR) return;
    va_start(args, format);
    vsnprintf(last_error, sizeof(last_error), format, args);
    va_end(args);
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
        if (strcmp(variable->key, "thumbulator_audio_model") == 0) {
            variable->value = audio_model_option;
            return true;
        }
        if (strcmp(variable->key, "thumbulator_execution_backend") == 0) {
            variable->value = execution_backend_option;
            return true;
        }
        return false;
    }
    if (command == RETRO_ENVIRONMENT_SHUTDOWN) {
        ++shutdowns;
        return true;
    }
    return false;
}

static bool has_text(const uint32_t *pixels, const char *text, unsigned left, unsigned top)
{
    unsigned c, x, y;
    for (c = 0; text[c] != '\0'; ++c) {
        for (x = 0; x < 5; ++x) {
            uint8_t column = font[((unsigned char)text[c] - 32u) * 5u + x];
            for (y = 0; y < 7; ++y) {
                if ((column & (1u << y)) != 0 &&
                    pixels[(top + y) * 72u + left + c * 6u + x] != 0x00ffffffu)
                    return false;
            }
        }
    }
    return true;
}

static bool tinyblocks_score_nonzero(const uint32_t *pixels)
{
    unsigned digit, candidate, x, y;
    bool nonzero = false;
    for (digit = 0; digit < 5; ++digit) {
        for (candidate = 0; candidate < 10; ++candidate) {
            bool match = true;
            for (x = 0; x < 5 && match; ++x) {
                uint8_t column = font[('0' + candidate - 32u) * 5u + x];
                for (y = 0; y < 7; ++y) {
                    bool expected = (column & (1u << y)) != 0;
                    if ((pixels[(4 + y) * 72u + 38 + digit * 6 + x] != 0) != expected) {
                        match = false;
                        break;
                    }
                }
            }
            if (match) break;
        }
        if (candidate == 10) return false;
        nonzero |= candidate != 0;
    }
    return nonzero;
}

static bool has_fifteen_grid(const uint32_t *pixels)
{
    unsigned x, y;
    for (y = 0; y < 40; ++y) {
        for (x = 0; x < 72; ++x) {
            if ((y % 10 == 0 || y % 10 == 9 || x % 18 == 0 || x % 18 == 17) &&
                pixels[y * 72 + x] != 0x00ffffffu)
                return false;
        }
    }
    return true;
}

static unsigned fifteen_blank_tile(const uint32_t *pixels)
{
    unsigned tile, x, y, blank = 16;
    for (tile = 0; tile < 16; ++tile) {
        bool empty = true;
        for (y = 1; y < 9 && empty; ++y) {
            for (x = 1; x < 17; ++x) {
                if (pixels[((tile / 4) * 10 + y) * 72 + (tile % 4) * 18 + x] != 0) {
                    empty = false;
                    break;
                }
            }
        }
        if (empty) {
            if (blank != 16) return 16;
            blank = tile;
        }
    }
    return blank;
}

static void RETRO_CALLCONV video(const void *data, unsigned width, unsigned height, size_t pitch)
{
    const uint32_t *pixels = data;
    unsigned i, changed = 0, lit = 0;
    if (pixels == NULL || width != 72 || height != 40 || pitch != 72 * sizeof(*pixels)) return;
    if (latency_record || latency_compare) {
        if (latency_frame < LATENCY_FRAMES) {
            uint32_t *reference = latency_reference + (size_t)latency_frame * LATENCY_PIXELS;
            if (latency_record) memcpy(reference, pixels, LATENCY_PIXELS * sizeof(*pixels));
            else if (latency_first_difference == 0 && memcmp(reference, pixels, LATENCY_PIXELS * sizeof(*pixels)) != 0)
                latency_first_difference = latency_frame + 1;
            ++latency_frame;
        }
        return;
    }
    if (check_restart) {
        if (memcmp(pixels, title_pixels, 24 * 72 * sizeof(*pixels)) == 0) ++restart_frames;
        return;
    }
    if (check_game_over) {
        if (has_text(pixels, "G", 11, 3) && has_text(pixels, "A", 11, 11) &&
            has_text(pixels, "M", 11, 19) && has_text(pixels, "E", 11, 27) &&
            has_text(pixels, "O", 20, 7) && has_text(pixels, "V", 20, 15) &&
            has_text(pixels, "E", 20, 23) && has_text(pixels, "R", 20, 31))
            ++game_over_frames;
        return;
    }
    if (check_move) {
        if (tinyblocks) {
            move_frames = tinyblocks_score_nonzero(pixels) ? move_frames + 1 : 0;
        } else {
            move_frames = has_fifteen_grid(pixels) && fifteen_blank_tile(pixels) == expected_tile ?
                          move_frames + 1 : 0;
        }
        return;
    }
    if (check_gameplay) {
        for (i = 0; i < 72 * 40; ++i) {
            if (pixels[i] != title_pixels[i]) ++changed;
            if (pixels[i] != 0) ++lit;
        }
        if (fifteen && has_fifteen_grid(pixels)) blank_tile = fifteen_blank_tile(pixels);
        gameplay_frames = (fifteen ? has_fifteen_grid(pixels) && blank_tile < 16 :
                           tinyblocks ? has_text(pixels, "00000", 38, 4) :
                           changed >= 100 && lit >= 50) ? gameplay_frames + 1 : 0;
        return;
    }
    if (fifteen) {
        if (!has_text(pixels, "Fifteen", 15, 2) ||
            !has_text(pixels, "A Start", 15, 24) ||
            !has_text(pixels, "B Reset", 15, 32)) return;
    } else if (tinyblocks ? !has_text(pixels, "START", 22, 26) :
               !has_text(pixels, "Press Start", 5, 25)) {
        return;
    }
    ++title_frames;
    memcpy(title_pixels, pixels, sizeof(title_pixels));
}

static size_t RETRO_CALLCONV audio(const int16_t *samples, size_t frames)
{
    size_t i;
    if (samples != NULL && check_move) {
        for (i = 0; i < frames * 2 && samples[i] == 0; ++i) {}
        if (i != frames * 2) {
            ++move_audio_frames;
            move_silent_frames = 0;
        } else if (move_audio_frames != 0) {
            ++move_silent_frames;
        }
    }
    return samples != NULL ? frames : 0;
}

static uint64_t monotonic_nanoseconds(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) +
           (uint64_t)now.tv_nsec;
}

static void RETRO_CALLCONV poll(void) {}
static int16_t RETRO_CALLCONV input(unsigned port, unsigned device, unsigned index, unsigned id)
{
    if (port != 0 || device != RETRO_DEVICE_JOYPAD || index != 0) return 0;
    return (physical_x && physical_binding_a == RETRO_DEVICE_ID_JOYPAD_X && id == RETRO_DEVICE_ID_JOYPAD_A) ||
           (press_left && id == RETRO_DEVICE_ID_JOYPAD_LEFT) ||
           (press_right && id == RETRO_DEVICE_ID_JOYPAD_RIGHT) ||
           (press_down && id == RETRO_DEVICE_ID_JOYPAD_DOWN);
}

int main(int argc, char **argv)
{
    struct retro_game_info game = { 0 };
    FILE *file;
    long length;
    char *source;
    unsigned i;
    bool measure_latency = false;
    uint64_t started, elapsed;
    CHECK(argc >= 5 && argc <= 7 &&
          (strcmp(argv[4], "1nvader") == 0 || strcmp(argv[4], "fifteen") == 0 ||
           strcmp(argv[4], "tinyblocks") == 0));
    for (i = 5; i < (unsigned)argc; ++i) {
        if (strcmp(argv[i], "LLE") == 0 || strcmp(argv[i], "HLE") == 0)
            audio_model_option = argv[i];
        else if (strcmp(argv[i], "Interpreter") == 0 ||
                 strcmp(argv[i], "JIT (experimental)") == 0)
            execution_backend_option = argv[i];
        else if (strcmp(argv[i], "latency") == 0)
            measure_latency = true;
        else
            CHECK(false);
    }
    fifteen = strcmp(argv[4], "fifteen") == 0;
    tinyblocks = strcmp(argv[4], "tinyblocks") == 0;
    system_dir = argv[1];
    file = fopen(argv[3], "rb");
    CHECK(file != NULL && fread(font, 1, sizeof(font), file) == sizeof(font));
    CHECK(fgetc(file) == EOF && !ferror(file) && fclose(file) == 0);
    file = fopen(argv[2], "rb");
    CHECK(file != NULL && fseek(file, 0, SEEK_END) == 0);
    length = ftell(file);
    CHECK(length > 0 && length <= 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0);
    source = malloc((size_t)length);
    CHECK(source != NULL && fread(source, 1, (size_t)length, file) == (size_t)length);
    CHECK(fclose(file) == 0);
    game.path = argv[2];
    game.data = source;
    game.size = (size_t)length;
    retro_set_environment(environment);
    retro_set_video_refresh(video);
    retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll);
    retro_set_input_state(input);
    retro_init();
    started = monotonic_nanoseconds();
    CHECK(retro_load_game(&game));
    for (i = 0; i < 4000 && title_frames == 0 && shutdowns == 0; ++i) retro_run();
    if (title_frames == 0 || shutdowns != 0)
        fprintf(stderr, "%s trace: frames %u, shutdowns %u, %s\n", argv[4], i, shutdowns, last_error);
    CHECK(title_frames != 0 && shutdowns == 0);
    physical_x = true;
    title_frames = 0;
    for (i = 0; i < 30 && shutdowns == 0; ++i) retro_run();
    CHECK(title_frames != 0 && shutdowns == 0);
    physical_binding_a = RETRO_DEVICE_ID_JOYPAD_X;
    check_gameplay = true;
    for (i = 0; i < 1000 && gameplay_frames < 6 && shutdowns == 0; ++i) {
        physical_x = i < 12;
        retro_run();
    }
    if (gameplay_frames < 6 || shutdowns != 0)
        fprintf(stderr, "%s start trace: frames %u, shutdowns %u, %s\n", argv[4], i, shutdowns, last_error);
    CHECK(gameplay_frames >= 6 && shutdowns == 0);
    if (measure_latency) {
        static const unsigned offsets[] = { 0, 7, 31, 63 };
        size_t state_size = retro_serialize_size();
        void *state = malloc(state_size);
        void *base_state = malloc(state_size);
        latency_reference = malloc((size_t)LATENCY_FRAMES * LATENCY_PIXELS * sizeof(uint32_t));
        CHECK(tinyblocks && state_size != 0 && state != NULL && base_state != NULL && latency_reference != NULL);
        physical_x = false;
        check_gameplay = false;
        CHECK(retro_serialize(base_state, state_size));
        for (unsigned trial = 0; trial < sizeof(offsets) / sizeof(offsets[0]); ++trial) {
            CHECK(retro_unserialize(base_state, state_size));
            press_left = false;
            for (i = 0; i < offsets[trial]; ++i) retro_run();
            CHECK(retro_serialize(state, state_size));
            latency_frame = 0;
            latency_record = true;
            for (i = 0; i < LATENCY_FRAMES && shutdowns == 0; ++i) retro_run();
            latency_record = false;
            CHECK(shutdowns == 0 && latency_frame == LATENCY_FRAMES);
            CHECK(retro_unserialize(state, state_size));
            latency_frame = latency_first_difference = 0;
            latency_compare = true;
            for (i = 0; i < LATENCY_FRAMES && shutdowns == 0; ++i) retro_run();
            latency_compare = false;
            CHECK(shutdowns == 0 && latency_frame == LATENCY_FRAMES && latency_first_difference == 0);
            CHECK(retro_unserialize(state, state_size));
            unsigned long_responses = 0;
            for (unsigned direction = 0; direction < 2; ++direction) {
                for (unsigned duration_index = 0; duration_index < 2; ++duration_index) {
                    unsigned hold = duration_index == 0 ? 12 : 120;
                    latency_frame = latency_first_difference = 0;
                    latency_compare = true;
                    for (i = 0; i < LATENCY_FRAMES && shutdowns == 0; ++i) {
                        press_left = direction == 0 && i < hold;
                        press_right = direction == 1 && i < hold;
                        retro_run();
                    }
                    latency_compare = false;
                    press_left = press_right = false;
                    CHECK(shutdowns == 0 && latency_frame == LATENCY_FRAMES);
                    printf("tinyblocks backend=%s offset=%u direction=%s press_frames=%u first_difference_frames=%u\n",
                           execution_backend_option, offsets[trial], direction == 0 ? "left" : "right",
                           hold, latency_first_difference);
                    if (hold == 120 && latency_first_difference != 0) ++long_responses;
                    CHECK(retro_unserialize(state, state_size));
                }
            }
            CHECK(long_responses != 0);
        }
        retro_unload_game();
        retro_deinit();
        free(latency_reference);
        free(base_state);
        free(state);
        free(source);
        return 0;
    }
    if (fifteen) {
        unsigned previous_tile = blank_tile;
        expected_tile = blank_tile % 4 == 0 ? blank_tile + 1 : blank_tile - 1;
        check_move = true;
        for (i = 0; i < 1000 && move_frames < 6 && shutdowns == 0; ++i) {
            physical_x = false;
            press_left = i < 12 && previous_tile % 4 != 0;
            press_right = i < 12 && previous_tile % 4 == 0;
            retro_run();
        }
        if (move_frames < 6 || shutdowns != 0)
            fprintf(stderr, "Fifteen move trace: frames %u, shutdowns %u, %s\n", i, shutdowns, last_error);
        CHECK(move_frames >= 6 && shutdowns == 0);
        for (i = 0; i < 200 && move_silent_frames < 3 && shutdowns == 0; ++i) {
            press_left = press_right = false;
            retro_run();
        }
        CHECK(move_audio_frames != 0 && move_silent_frames >= 3 && shutdowns == 0);
    }
    if (tinyblocks) {
        check_move = true;
        physical_x = false;
        press_down = true;
        for (i = 0; i < 1000 && (move_frames < 6 || move_audio_frames == 0) && shutdowns == 0; ++i)
            retro_run();
        if (move_frames < 6 || move_audio_frames == 0 || shutdowns != 0)
            fprintf(stderr, "TinyBlocks drop trace: frames %u, shutdowns %u, %s\n", i, shutdowns, last_error);
        CHECK(move_frames >= 6 && move_audio_frames != 0 && shutdowns == 0);
        check_game_over = true;
        for (i = 0; i < 10000 && game_over_frames == 0 && shutdowns == 0; ++i)
            retro_run();
        if (game_over_frames == 0 || shutdowns != 0)
            fprintf(stderr, "TinyBlocks game-over trace: frames %u, shutdowns %u, %s\n", i, shutdowns, last_error);
        CHECK(game_over_frames != 0 && shutdowns == 0);
        press_down = false;
        check_game_over = false;
        check_move = false;
        check_gameplay = false;
        check_restart = true;
        for (i = 0; i < 2000 && restart_frames == 0 && shutdowns == 0; ++i) {
            physical_x = i % 20 >= 10;
            retro_run();
        }
        if (restart_frames == 0 || shutdowns != 0)
            fprintf(stderr, "TinyBlocks restart trace: frames %u, shutdowns %u, %s\n", i, shutdowns, last_error);
        CHECK(restart_frames != 0 && shutdowns == 0);
        check_restart = false;
    }
    physical_x = false;
    press_left = false;
    press_right = false;
    press_down = false;
    check_gameplay = false;
    check_move = false;
    title_frames = 0;
    retro_reset();
    for (i = 0; i < 4000 && title_frames == 0 && shutdowns == 0; ++i) retro_run();
    if (title_frames == 0 || shutdowns != 0)
        fprintf(stderr, "%s reset trace: frames %u, shutdowns %u, %s\n", argv[4], i, shutdowns, last_error);
    CHECK(title_frames != 0 && shutdowns == 0);
    retro_unload_game();
    retro_deinit();
    elapsed = monotonic_nanoseconds() - started;
    printf("%s audio_model=%s cpu_backend=%s elapsed_ns=%llu move_audio_frames=%u\n",
           argv[4], audio_model_option, execution_backend_option,
           (unsigned long long)elapsed, move_audio_frames);
    free(source);
    return 0;
}
