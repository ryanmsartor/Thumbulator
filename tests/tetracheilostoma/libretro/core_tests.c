// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "libretro.h"
#include "../file_helpers.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

#ifdef THUMBULATOR_TEST_WRAP_MALLOC
static int allocations_before_failure = -1;
void *__real_malloc(size_t size);
void *__wrap_malloc(size_t size)
{
    if (allocations_before_failure == 0) {
        allocations_before_failure = -1;
        errno = ENOMEM;
        return NULL;
    }
    if (allocations_before_failure > 0) --allocations_before_failure;
    return __real_malloc(size);
}
#endif

static char system_dir[] = "/tmp/thumbulator-core-XXXXXX";
static bool physical_x, first, second, pixels_valid, audio_valid, game_mode, sound, controller_info_valid;
static bool invader_mode, enable_save_directory;
static bool accept_format = true, single_positive, single_negative, single_stereo = true;
static bool variable_changed, modern_options_valid, legacy_options_valid;
static bool hold_audio, held_tone, audio_drained, silence_after_drain;
static bool hold_r2, fastforwarding;
static unsigned shutdowns, polls, errors, warnings, videos, audio_calls, single_samples, options_version;
static unsigned descriptor_updates, fastforward_updates;
static unsigned physical_binding_a = RETRO_DEVICE_ID_JOYPAD_A;
static unsigned system_dir_mode;
static const char *palette_value = "Default";
static uint32_t first_pixel, second_pixel;
static char last_message[512];
static struct retro_netpacket_callback netpacket_callback;
static bool netpacket_registered;

static void RETRO_CALLCONV log_message(enum retro_log_level level, const char *format, ...)
{
    (void)format;
    if (level == RETRO_LOG_ERROR) ++errors;
    if (level == RETRO_LOG_WARN) ++warnings;
}

static void RETRO_CALLCONV netpacket_send_test(int flags, const void *data,
                                               size_t length, uint16_t client_id)
{
    (void)flags; (void)data; (void)length; (void)client_id;
}

static void RETRO_CALLCONV netpacket_poll_test(void) {}

static bool RETRO_CALLCONV environment(unsigned command, void *data)
{
    if (command == RETRO_ENVIRONMENT_SET_NETPACKET_INTERFACE) {
        netpacket_callback = *(const struct retro_netpacket_callback *)data;
        netpacket_registered = true;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION) {
        *(unsigned *)data = options_version;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2) {
        const struct retro_core_options_v2 *options = data;
        const struct retro_core_option_v2_definition *definition = options->definitions;
        modern_options_valid = strcmp(definition->key, "thumbulator_palette") == 0 &&
            strcmp(definition->desc, "Palette") == 0 &&
            strcmp(definition->default_value, "Default") == 0 &&
            strcmp(definition->values[0].value, "Default") == 0 &&
            strcmp(definition->values[1].value, "Light Mode") == 0 &&
            strcmp(definition->values[2].value, "Terminal") == 0 &&
            strcmp(definition->values[3].value, "Virtual") == 0 &&
            strcmp(definition->values[4].value, "Blue Raspberry") == 0 &&
            strcmp(definition->values[5].value, "Low Contrast") == 0 &&
            definition->values[6].value == NULL &&
            strcmp(definition[1].key, "thumbulator_audio_filter_cutoff") == 0 &&
            strcmp(definition[2].key, "thumbulator_audio_filter_mix") == 0 &&
            strcmp(definition[3].key, "tetracheilostoma_mask_emulator") == 0 &&
            strcmp(definition[3].default_value, "Enabled") == 0 &&
            strcmp(definition[3].values[0].value, "Enabled") == 0 &&
            strcmp(definition[3].values[1].value, "Disabled") == 0 &&
            strcmp(definition[4].key, "tetracheilostoma_empty_font_fallback") == 0 &&
            strcmp(definition[4].default_value, "Enabled") == 0 &&
            strcmp(definition[4].values[0].value, "Enabled") == 0 &&
            strcmp(definition[4].values[1].value, "Disabled") == 0 &&
            definition[5].key == NULL;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_VARIABLES) {
        const struct retro_variable *variables = data;
        legacy_options_valid = strcmp(variables[0].key, "thumbulator_palette") == 0 &&
            strcmp(variables[0].value, "Palette; Default|Light Mode|Terminal|Virtual|Blue Raspberry|Low Contrast") == 0 &&
            strcmp(variables[1].key, "thumbulator_audio_filter_cutoff") == 0 &&
            strcmp(variables[2].key, "thumbulator_audio_filter_mix") == 0 &&
            strcmp(variables[3].key, "tetracheilostoma_mask_emulator") == 0 &&
            strcmp(variables[4].key, "tetracheilostoma_empty_font_fallback") == 0 &&
            variables[5].key == NULL;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_GET_VARIABLE) {
        struct retro_variable *variable = data;
        if (strcmp(variable->key, "thumbulator_palette") != 0) return false;
        variable->value = palette_value;
        variable_changed = false;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE) {
        *(bool *)data = variable_changed;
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
    if (command == RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY && enable_save_directory) {
        *(const char **)data = system_dir;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY) {
        *(const char **)data = system_dir_mode == 2 ? NULL : system_dir_mode == 3 ? "" : system_dir;
        return system_dir_mode != 1;
    }
    if (command == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT)
        return accept_format && *(const enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_XRGB8888;
    if (command == RETRO_ENVIRONMENT_GET_LOG_INTERFACE) {
        ((struct retro_log_callback *)data)->log = log_message;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_CONTROLLER_INFO) {
        const struct retro_controller_info *ports = data;
        controller_info_valid = ports[0].num_types == 1 && ports[0].types != NULL &&
            ports[0].types[0].id == RETRO_DEVICE_JOYPAD &&
            strcmp(ports[0].types[0].desc, "Thumby") == 0 &&
            ports[1].types == NULL && ports[1].num_types == 0;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS) {
        const struct retro_input_descriptor *descriptors = data;
        if (descriptors != NULL && descriptors[0].id == RETRO_DEVICE_ID_JOYPAD_A &&
            descriptors[0].description != NULL && strcmp(descriptors[0].description, "A") == 0)
            ++descriptor_updates;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_MESSAGE) {
        const struct retro_message *message = data;
        if (message->frames != 0 && message->msg != NULL)
            snprintf(last_message, sizeof(last_message), "%s", message->msg);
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
    ++videos;
    pixels_valid = data != NULL && width == 72 && height == 40 && pitch == 72 * sizeof(*pixels);
    if (pixels_valid) {
        first_pixel = pixels[0];
        second_pixel = pixels[1];
    }
    if (pixels_valid && pixels[invader_mode ? 7 * 72 + 16 : game_mode ? 14 * 72 + 18 : 0] == 0x00ffffff)
        first = true;
    if (pixels_valid && pixels[invader_mode ? 36 * 72 + 32 : game_mode ? 0 : 1] == 0x00ffffff)
        second = true;
}
static size_t RETRO_CALLCONV audio(const int16_t *samples, size_t frames)
{
    ++audio_calls;
    if (frames == 800 && samples != NULL) audio_valid = true;
    if (frames == 800 && samples[0] == 8192 && samples[40] == -8192) sound = true;
    return frames;
}
static void RETRO_CALLCONV single_audio(int16_t left, int16_t right)
{
    if (left != right) single_stereo = false;
    if (left == 8192) single_positive = true;
    if (left == -8192) single_negative = true;
    ++single_samples;
}
static size_t RETRO_CALLCONV invalid_audio(const int16_t *samples, size_t frames)
{
    (void)samples;
    return frames + 1;
}
static size_t RETRO_CALLCONV backpressured_audio(const int16_t *samples, size_t frames)
{
    size_t i;
    if (hold_audio && samples[0] != 0) held_tone = true;
    if (held_tone && hold_audio) return 0;
    if (held_tone && !audio_drained) {
        audio_drained = true;
    } else if (audio_drained) {
        silence_after_drain = true;
        for (i = 0; i < frames * 2; ++i)
            if (samples[i] != 0) silence_after_drain = false;
    }
    return frames;
}
static void RETRO_CALLCONV poll_input(void) { ++polls; }
static int16_t RETRO_CALLCONV input(unsigned port, unsigned device, unsigned index, unsigned id)
{
    return port == 0 && device == RETRO_DEVICE_JOYPAD && index == 0 &&
           ((id == RETRO_DEVICE_ID_JOYPAD_R2 && hold_r2) ||
            (id == RETRO_DEVICE_ID_JOYPAD_A && physical_binding_a == RETRO_DEVICE_ID_JOYPAD_X && physical_x));
}

static int check_loaded_font(const uint8_t glyph[5], const uint8_t arrow[5], bool reset)
{
    char source[1024];
    struct retro_game_info game;
    const struct timespec delay = { 0, 1000000 };
    unsigned i, pass;
    int length = snprintf(source, sizeof(source),
        "import thumby\n"
        "thumby.display.brightness(50)\n"
        "thumby.display.setFont('/lib/font3x5.bin', 3, 5, 0)\n"
        "assert thumby.display.textCharCount == 96\n"
        "thumby.display.setFont('/lib/font8x8.bin', 8, 8, 0)\n"
        "assert thumby.display.textCharCount == 96\n"
        "thumby.display.brightness(127)\n"
        "thumby.display.setFont('/lib/font5x7.bin', 5, 7, 1)\n"
        "f = thumby.display.textBitmapFile\n"
        "f.seek(165)\n"
        "assert f.read(5) == bytes([%u,%u,%u,%u,%u])\n"
        "f.seek(475)\n"
        "assert f.read(5) == bytes([%u,%u,%u,%u,%u])\n"
        "thumby.display.drawText('A', 0, 0, 1)\n"
        "assert thumby.display.getPixel(0, 0) == %u\n"
        "thumby.display.setPixel(0, 0, 1)\n"
        "while True: thumby.display.update()\n",
        glyph[0], glyph[1], glyph[2], glyph[3], glyph[4],
        arrow[0], arrow[1], arrow[2], arrow[3], arrow[4], glyph[0] & 1u);
    CHECK(length > 0 && (size_t)length < sizeof(source));
    game = (struct retro_game_info){ "font.py", source, (size_t)length, NULL };
    CHECK(retro_load_game(&game));
    for (pass = 0; pass < (reset ? 2u : 1u); ++pass) {
        if (pass != 0) retro_reset();
        first = false;
        for (i = 0; i < 3000 && !first && shutdowns == 0; ++i) {
            retro_run();
            if (!first) nanosleep(&delay, NULL);
        }
        CHECK(first && shutdowns == 0);
    }
    retro_unload_game();
    return 0;
}

int main(int argc, char **argv)
{
    static const char source[] =
        "import thumby\n"
        "thumby.display.setPixel(0, 0, 1)\n"
        "thumby.display.update()\n"
        "while not thumby.buttonA.pressed(): thumby.display.update()\n"
        "thumby.display.setPixel(0, 0, 0)\n"
        "thumby.display.setPixel(1, 0, 1)\n"
        "while True: thumby.display.update()\n";
    struct retro_game_info game = { "test.py", source, sizeof(source) - 1, NULL };
    struct retro_system_info info;
    struct retro_system_av_info av;
    char directory[256], worker[256], font_path[256], root_font_path[256];
    uint8_t font[480] = { 0 };
    unsigned char *game_source = NULL, *game_font = NULL;
    size_t game_length, font_length;
    FILE *file;
    const struct timespec delay = { 0, 1000000 };
    unsigned i;
    CHECK((argc == 2 || argc == 4 || (argc == 5 && strcmp(argv[4], "1nvader") == 0)) &&
          mkdtemp(system_dir) != NULL);
    invader_mode = argc == 5;
    game_mode = argc >= 4;
    if (game_mode) {
        game_source = read_file(argv[2], &game_length);
        game_font = read_file(argv[3], &font_length);
        CHECK(game_source != NULL && game_font != NULL && font_length == sizeof(font));
        memcpy(font, game_font, sizeof(font));
        game = (struct retro_game_info){ argv[2], game_source, game_length, NULL };
    }
    CHECK(snprintf(directory, sizeof(directory), "%s/thumby", system_dir) < (int)sizeof(directory));
    CHECK(snprintf(worker, sizeof(worker), "%s/tetracheilostoma_worker", directory) < (int)sizeof(worker));
    CHECK(snprintf(font_path, sizeof(font_path), "%s/font5x7.bin", directory) < (int)sizeof(font_path));
    CHECK(snprintf(root_font_path, sizeof(root_font_path), "%s/font5x7.bin", system_dir) < (int)sizeof(root_font_path));
    CHECK(mkdir(directory, 0700) == 0);
#ifndef THUMBULATOR_EMBEDDED_WORKER
    CHECK(symlink(argv[1], worker) == 0);
#else
    CHECK(access(worker, F_OK) == -1 && errno == ENOENT);
#endif
    file = fopen(font_path, "wb");
    CHECK(file != NULL && fwrite(font, 1, sizeof(font), file) == sizeof(font) && fclose(file) == 0);
    retro_set_environment(environment);
    CHECK(legacy_options_valid);
    CHECK(netpacket_registered && netpacket_callback.start != NULL &&
          netpacket_callback.receive != NULL && netpacket_callback.stop != NULL &&
          netpacket_callback.poll != NULL && netpacket_callback.connected != NULL &&
          netpacket_callback.disconnected != NULL &&
          strcmp(netpacket_callback.protocol_version, "Thumbulator-Link/1") == 0);
    netpacket_callback.start(0, netpacket_send_test, netpacket_poll_test);
    {
        static const uint8_t late_packet[] = { 0x54, 0x4c, 1, 0, 42 };
        netpacket_callback.receive(late_packet, sizeof(late_packet), 1);
    }
    CHECK(netpacket_callback.connected(2));
    CHECK(!netpacket_callback.connected(3));
    netpacket_callback.disconnected(2);
    CHECK(netpacket_callback.connected(3));
    netpacket_callback.stop();
    options_version = 2;
    retro_set_environment(environment);
    CHECK(modern_options_valid);
    retro_set_video_refresh(video);
    retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll_input);
    retro_set_input_state(input);
    retro_init();
    CHECK(descriptor_updates == 1);
    retro_set_controller_port_device(1, RETRO_DEVICE_NONE);
    CHECK(descriptor_updates == 1);
    retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    CHECK(descriptor_updates == 2);
    CHECK(retro_api_version() == RETRO_API_VERSION);
    retro_get_system_info(&info);
    CHECK(strcmp(info.library_name, "Tetracheilostoma") == 0);
    CHECK(strcmp(info.library_version, TETRACHEILOSTOMA_TEST_VERSION) == 0);
    CHECK(strcmp(info.valid_extensions, "py") == 0 && !info.need_fullpath);
    if (!game_mode) {
        struct retro_game_info invalid = { "bad.py", "x\0y", 3, NULL };
        accept_format = false;
        CHECK(!retro_load_game(&game));
        accept_format = true;
        CHECK(!retro_load_game(&invalid));
        {
            size_t length = 1024 * 1024;
            char *large_source = malloc(length);
            struct retro_game_info large_game = { "large.py", large_source, length, NULL };
            CHECK(large_source != NULL);
            memset(large_source, ' ', length);
            CHECK(!retro_load_game(&large_game));
            CHECK(strstr(last_message, "oversized Python source") != NULL);
            free(large_source);
        }
        {
            static const uint8_t empty[5] = { 0 };
            static const uint8_t fallback_a[5] = { 0x3e, 0x09, 0x09, 0x3e, 0x00 };
            static const uint8_t fallback_arrow[5] = { 0x08, 0x1c, 0x08, 0x08, 0x00 };
            static const uint8_t override_a[5] = { 1, 0, 0, 0, 0 };
            static const uint8_t override_arrow[5] = { 2, 0, 0, 0, 0 };
#ifdef THUMBULATOR_EMBEDDED_WORKER
            for (system_dir_mode = 1; system_dir_mode <= 3; ++system_dir_mode)
                CHECK(check_loaded_font(fallback_a, fallback_arrow, true) == 0);
            system_dir_mode = 0;
#endif
            CHECK(check_loaded_font(empty, empty, false) == 0);
            CHECK(unlink(font_path) == 0);
            CHECK(check_loaded_font(fallback_a, fallback_arrow, true) == 0);
            file = fopen(font_path, "wb");
            CHECK(file != NULL && fwrite(font, 1, sizeof(font), file) == sizeof(font) && fclose(file) == 0);
            font[165] = 1;
            font[475] = 2;
            CHECK(unlink(font_path) == 0);
            file = fopen(root_font_path, "wb");
            CHECK(file != NULL && fwrite(font, 1, sizeof(font), file) == sizeof(font) && fclose(file) == 0);
            CHECK(check_loaded_font(override_a, override_arrow, false) == 0);
            file = fopen(root_font_path, "wb");
            CHECK(file != NULL && fwrite(font, 1, 1, file) == 1 && fclose(file) == 0);
            CHECK(!retro_load_game(&game));
            CHECK(strstr(last_message, "could not load system font5x7.bin") != NULL);
            CHECK(unlink(root_font_path) == 0);
            CHECK(symlink("missing-font", root_font_path) == 0);
            CHECK(!retro_load_game(&game));
            CHECK(strstr(last_message, "could not load system font5x7.bin") != NULL);
            CHECK(unlink(root_font_path) == 0);
            file = fopen(font_path, "wb");
            CHECK(file != NULL && fwrite(font, 1, 1, file) == 1 && fclose(file) == 0);
            CHECK(!retro_load_game(&game));
            CHECK(strstr(last_message, "could not load system font5x7.bin") != NULL);
            memset(font, 0, sizeof(font));
            first = second = false;
        }
        file = fopen(font_path, "wb");
        CHECK(file != NULL && fwrite(font, 1, sizeof(font), file) == sizeof(font) && fclose(file) == 0);
#ifdef THUMBULATOR_EMBEDDED_WORKER
        CHECK(retro_load_game(&game));
        retro_unload_game();
#else
        CHECK(unlink(worker) == 0);
        CHECK(!retro_load_game(&game));
        CHECK(strstr(last_message, "could not start native worker") != NULL);
        CHECK(symlink(argv[1], worker) == 0);
#endif
        CHECK(errors >= 3);
    }
#ifdef THUMBULATOR_TEST_WRAP_MALLOC
    {
        int status;
        /* Three font name/data pairs and the game name/source precede worker staging. */
        allocations_before_failure = 8;
        CHECK(!retro_load_game(&game));
        CHECK(allocations_before_failure == -1);
        CHECK(strstr(last_message, "could not start native worker") != NULL);
        CHECK(waitpid(-1, &status, WNOHANG) == -1 && errno == ECHILD);
    }
    {
        int status;
        unsigned old_polls, old_videos, old_audio;
        CHECK(retro_load_game(&game));
        allocations_before_failure = 1;
        retro_reset();
        CHECK(allocations_before_failure == -1 && shutdowns == 1);
        CHECK(strstr(last_message, "could not start native worker") != NULL);
        old_polls = polls;
        old_videos = videos;
        old_audio = audio_calls;
        retro_run();
        CHECK(polls == old_polls + 1 && videos == old_videos + 1 && audio_calls == old_audio + 1);
        retro_unload_game();
        CHECK(waitpid(-1, &status, WNOHANG) == -1 && errno == ECHILD);
        shutdowns = 0;
    }
#endif
    descriptor_updates = 0;
    CHECK(retro_load_game(&game));
    CHECK(controller_info_valid && descriptor_updates == 1);
    free(game_source);
    free(game_font);
    retro_get_system_av_info(&av);
    CHECK(av.geometry.base_width == 72 && av.geometry.base_height == 40 &&
          av.timing.fps == 60.0 && av.timing.sample_rate == 48000.0);
    for (i = 0; i < 3000 && !first; ++i) {
        retro_run();
        if (!first) nanosleep(&delay, NULL);
    }
    CHECK(first && pixels_valid && audio_valid && polls != 0 && shutdowns == 0 &&
          (!game_mode || invader_mode || sound));
    {
        netpacket_callback.start(0, netpacket_send_test, netpacket_poll_test);
        CHECK(netpacket_callback.connected(1));
        CHECK(retro_serialize_size() == 0);
        netpacket_callback.stop();
        size_t checkpoint_size = retro_serialize_size();
        uint8_t *checkpoint = malloc(checkpoint_size);
        CHECK(checkpoint_size != 0 && checkpoint != NULL);
        CHECK(retro_serialize(checkpoint, checkpoint_size));
        checkpoint[0] ^= 1;
        CHECK(!retro_unserialize(checkpoint, checkpoint_size));
        checkpoint[0] ^= 1;
        CHECK(retro_unserialize(checkpoint, checkpoint_size));
        first = false;
        for (i = 0; i < 3000 && !first; ++i) {
            retro_run();
            if (!first) nanosleep(&delay, NULL);
        }
        CHECK(first && shutdowns == 0);
        free(checkpoint);
    }
    hold_r2 = true;
    retro_run();
    CHECK(fastforwarding && fastforward_updates == 1);
    retro_run();
    CHECK(fastforwarding && fastforward_updates == 1);
    hold_r2 = false;
    retro_run();
    CHECK(!fastforwarding && fastforward_updates == 2);
    if (!game_mode) {
        unsigned previous_warnings = warnings;
        palette_value = "Light Mode";
        variable_changed = true;
        retro_run();
        CHECK(first_pixel == 0x00000000 && second_pixel == 0x00ffffff);
        palette_value = "Terminal";
        variable_changed = true;
        retro_run();
        CHECK(first_pixel == 0x0000ff00 && second_pixel == 0x00000000);
        palette_value = "Virtual";
        variable_changed = true;
        retro_run();
        CHECK(first_pixel == 0x00ff0000 && second_pixel == 0x00000000);
        palette_value = "Blue Raspberry";
        variable_changed = true;
        retro_run();
        CHECK(first_pixel == 0x000000ff && second_pixel == 0x00000000);
        palette_value = "invalid";
        variable_changed = true;
        retro_run();
        CHECK(first_pixel == 0x000000ff && second_pixel == 0x00000000 && warnings == previous_warnings + 1);
        palette_value = "Default";
        variable_changed = true;
        retro_run();
        CHECK(first_pixel == 0x00ffffff && second_pixel == 0x00000000);
        second = false;
        retro_set_audio_sample(single_audio);
        retro_set_audio_sample_batch(NULL);
        retro_run();
        CHECK(single_samples == 800 && shutdowns == 0);
        retro_set_audio_sample_batch(audio);
    }
    physical_x = true;
    for (i = 0; i < 30; ++i) {
        retro_run();
        nanosleep(&delay, NULL);
    }
    CHECK(!second && shutdowns == 0);
    physical_x = false;
    physical_binding_a = RETRO_DEVICE_ID_JOYPAD_X;
    hold_r2 = true;
    retro_run();
    CHECK(fastforwarding && fastforward_updates == 3);
    retro_set_controller_port_device(0, RETRO_DEVICE_NONE);
    CHECK(descriptor_updates == 2 && !fastforwarding && fastforward_updates == 4);
    hold_r2 = false;
    for (i = 0; i < 30; ++i) {
        retro_run();
        nanosleep(&delay, NULL);
    }
    CHECK(!second && shutdowns == 0);
    retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    CHECK(descriptor_updates == 3);
    physical_x = true;
    for (i = 0; i < 3000 && !second; ++i) {
        retro_run();
        if (!second) nanosleep(&delay, NULL);
    }
    CHECK(second && shutdowns == 0);
    physical_x = false;
    first = second = sound = false;
    if (game_mode && !invader_mode) {
        retro_set_audio_sample(single_audio);
        retro_set_audio_sample_batch(NULL);
    }
    retro_reset();
    for (i = 0; i < 3000 && !first; ++i) {
        retro_run();
        if (!first) nanosleep(&delay, NULL);
    }
    CHECK(first && !second && shutdowns == 0);
    if (game_mode && !invader_mode) {
        CHECK(single_positive && single_negative && single_stereo);
        retro_set_audio_sample_batch(audio);
    }
    hold_r2 = true;
    retro_run();
    CHECK(fastforwarding && fastforward_updates == 5);
    if (!game_mode) {
        struct sigaction action = { 0 }, previous;
        unsigned previous_errors = errors;
        action.sa_handler = SIG_IGN;
        CHECK(sigemptyset(&action.sa_mask) == 0 && sigaction(SIGCHLD, &action, &previous) == 0);
        retro_unload_game();
        CHECK(sigaction(SIGCHLD, &previous, NULL) == 0);
        CHECK(errors > previous_errors);
    } else {
        retro_unload_game();
    }
    CHECK(!fastforwarding && fastforward_updates == 6);
    hold_r2 = false;
    if (!game_mode) {
        unsigned old_polls, old_videos, old_audio;
#ifdef THUMBULATOR_EMBEDDED_WORKER
        struct sigaction action = { 0 }, previous;
#endif
        palette_value = "Light Mode";
        CHECK(retro_load_game(&game));
        for (i = 0; i < 3000; ++i) {
            retro_run();
            if (first_pixel == 0x00000000 && second_pixel == 0x00ffffff) break;
            nanosleep(&delay, NULL);
        }
        CHECK(i < 3000);
#ifdef THUMBULATOR_EMBEDDED_WORKER
        action.sa_handler = SIG_IGN;
        CHECK(sigemptyset(&action.sa_mask) == 0 && sigaction(SIGCHLD, &action, &previous) == 0);
#else
        CHECK(unlink(worker) == 0);
#endif
        retro_reset();
#ifdef THUMBULATOR_EMBEDDED_WORKER
        CHECK(sigaction(SIGCHLD, &previous, NULL) == 0);
#endif
#ifdef THUMBULATOR_EMBEDDED_WORKER
        CHECK(shutdowns == 0);
#else
        CHECK(shutdowns == 1);
        CHECK(strstr(last_message, "could not start native worker") != NULL);
#endif
        old_polls = polls;
        old_videos = videos;
        old_audio = audio_calls;
        retro_set_audio_sample_batch(NULL);
        single_samples = 0;
        retro_run();
        CHECK(polls == old_polls + 1 && videos == old_videos + 1 && audio_calls == old_audio &&
              single_samples == 800);
        retro_set_audio_sample_batch(audio);
        retro_unload_game();
#ifndef THUMBULATOR_EMBEDDED_WORKER
        CHECK(symlink(argv[1], worker) == 0);
#endif
        shutdowns = 0;
        palette_value = "Default";
    }
    if (!game_mode) {
        static const char tone_game[] =
            "import thumby\n"
            "thumby.audio.play(250, 20)\n"
            "while True: thumby.display.update()\n";
        struct retro_game_info game_with_tone = { "tone.py", tone_game, sizeof(tone_game) - 1, NULL };
        CHECK(retro_load_game(&game_with_tone));
        hold_audio = true;
        retro_set_audio_sample_batch(backpressured_audio);
        for (i = 0; i < 3000 && !held_tone; ++i) {
            retro_run();
            if (!held_tone) nanosleep(&delay, NULL);
        }
        CHECK(held_tone && shutdowns == 0);
        for (i = 0; i < 3; ++i) retro_run();
        hold_audio = false;
        retro_run();
        CHECK(audio_drained && silence_after_drain && shutdowns == 0);
        retro_set_audio_sample_batch(audio);
        retro_unload_game();
    }
    if (!game_mode) {
        static const char busy[] = "while True: pass\n";
        struct retro_game_info busy_game = { "busy.py", busy, sizeof(busy) - 1, NULL };
        siginfo_t status = { 0 };
        CHECK(retro_load_game(&busy_game));
        retro_set_audio_sample_batch(invalid_audio);
        retro_run();
        CHECK(shutdowns == 1);
        for (i = 0; i < 3000 && status.si_pid == 0; ++i) {
            CHECK(waitid(P_ALL, 0, &status, WEXITED | WNOHANG | WNOWAIT) == 0);
            if (status.si_pid == 0) nanosleep(&delay, NULL);
        }
        CHECK(status.si_pid != 0 && status.si_code == CLD_KILLED && status.si_status == SIGKILL);
        retro_set_audio_sample_batch(audio);
        retro_unload_game();
        shutdowns = 0;
    }
    if (!game_mode) {
        static const char threaded[] =
            "import _thread, time, thumby\n"
            "def background():\n"
            "    time.sleep(60)\n"
            "_thread.start_new_thread(background, ())\n"
            "thumby.display.setPixel(0,0,1)\n"
            "while True: thumby.display.update()\n";
        struct retro_game_info threaded_game = {
            "threaded.py", threaded, sizeof(threaded) - 1, NULL
        };
        CHECK(retro_load_game(&threaded_game));
        first = false;
        for (i = 0; i < 3000 && !first; ++i) {
            retro_run();
            if (!first) nanosleep(&delay, NULL);
        }
        CHECK(first && shutdowns == 0 && retro_serialize_size() == 0);
        retro_unload_game();
        shutdowns = 0;
    }
    if (!game_mode) {
        static const char failure[] =
            "import thumby\n"
            "thumby.display.setPixel(0, 0, 1)\n"
            "thumby.display.update()\n"
            "raise RuntimeError('expected test failure')\n";
        struct retro_game_info bad_game = { "failure.py", failure, sizeof(failure) - 1, NULL };
        unsigned previous_errors = errors;
        CHECK(retro_load_game(&bad_game));
        for (i = 0; i < 3000 && shutdowns == 0; ++i) {
            retro_run();
            if (shutdowns == 0) nanosleep(&delay, NULL);
        }
        CHECK(shutdowns == 1 && errors > previous_errors);
        {
            unsigned old_polls = polls, old_videos = videos, old_audio = audio_calls;
            palette_value = "Light Mode";
            variable_changed = true;
            retro_run();
            CHECK(polls == old_polls + 1 && videos == old_videos + 1 && audio_calls == old_audio + 1 &&
                  shutdowns == 1 && first_pixel == 0x00000000 && second_pixel == 0x00ffffff);
        }
        retro_unload_game();
    }
    if (!game_mode) {
        static const char companion_source[] =
            "import thumby\n"
            "from sys import path\n"
            "path.append('/Games/companion')\n"
            "import events\n"
            "with open('asset.bin', 'rb') as asset: assert asset.read() == b'\\x00\\xff'\n"
            "with open('/Games/companion/assets/asset.bin', 'rb') as asset: assert asset.read() == b'nested'\n"
            "with open('/Games/companion/other/asset.bin', 'rb') as asset: assert asset.read() == b'other'\n"
            "thumby.display.setFont('lib/font5x7.bin', 5, 7, 1)\n"
            "thumby.display.setPixel(events.X, 0, 1)\n"
            "thumby.display.update()\n"
            "while True: thumby.display.update()\n";
        static const char event_source[] = "X = 0\n";
        static const uint8_t asset[] = { 0, 255 };
        char game_directory[256], main_path[256], event_path[256], asset_path[256];
        char assets_dir[256], other_dir[256], nested_path[256], other_path[256];
        FILE *fixture;
        struct retro_game_info companion_game;
        CHECK(snprintf(game_directory, sizeof(game_directory), "%s/companion", system_dir) <
              (int)sizeof(game_directory));
        CHECK(mkdir(game_directory, 0700) == 0);
        CHECK(snprintf(main_path, sizeof(main_path), "%s/main.py", game_directory) < (int)sizeof(main_path));
        CHECK(snprintf(event_path, sizeof(event_path), "%s/events.py", game_directory) < (int)sizeof(event_path));
        CHECK(snprintf(asset_path, sizeof(asset_path), "%s/asset.bin", game_directory) < (int)sizeof(asset_path));
        fixture = fopen(main_path, "wb");
        CHECK(fixture != NULL && fwrite(companion_source, 1, sizeof(companion_source) - 1, fixture) ==
              sizeof(companion_source) - 1 && fclose(fixture) == 0);
        fixture = fopen(event_path, "wb");
        CHECK(fixture != NULL && fwrite(event_source, 1, sizeof(event_source) - 1, fixture) ==
              sizeof(event_source) - 1 && fclose(fixture) == 0);
        fixture = fopen(asset_path, "wb");
        CHECK(fixture != NULL && fwrite(asset, 1, sizeof(asset), fixture) == sizeof(asset) && fclose(fixture) == 0);
        CHECK(snprintf(assets_dir, sizeof(assets_dir), "%s/assets", game_directory) < (int)sizeof(assets_dir));
        CHECK(snprintf(other_dir, sizeof(other_dir), "%s/other", game_directory) < (int)sizeof(other_dir));
        CHECK(mkdir(assets_dir, 0700) == 0 && mkdir(other_dir, 0700) == 0);
        CHECK(snprintf(nested_path, sizeof(nested_path), "%s/asset.bin", assets_dir) < (int)sizeof(nested_path));
        CHECK(snprintf(other_path, sizeof(other_path), "%s/asset.bin", other_dir) < (int)sizeof(other_path));
        fixture = fopen(nested_path, "wb"); CHECK(fixture != NULL && fwrite("nested", 1, 6, fixture) == 6 && fclose(fixture) == 0);
        fixture = fopen(other_path, "wb"); CHECK(fixture != NULL && fwrite("other", 1, 5, fixture) == 5 && fclose(fixture) == 0);
        companion_game = (struct retro_game_info){ main_path, companion_source, sizeof(companion_source) - 1, NULL };
        palette_value = "Default";
        shutdowns = 0;
        first = false;
        CHECK(retro_load_game(&companion_game));
        for (i = 0; i < 3000 && !first && shutdowns == 0; ++i) {
            retro_run();
            if (!first) nanosleep(&delay, NULL);
        }
        CHECK(first && shutdowns == 0);
        retro_unload_game();
        CHECK(unlink(nested_path) == 0 && unlink(other_path) == 0 && rmdir(assets_dir) == 0 && rmdir(other_dir) == 0);
        CHECK(unlink(main_path) == 0 && unlink(event_path) == 0 && unlink(asset_path) == 0 &&
              rmdir(game_directory) == 0);
    }
    if (!game_mode) {
        static const char source[] =
            "import thumby, thumbySaves\n"
            "s=thumby.saveData\n"
            "assert s is thumbySaves.saveData\n"
            "s.setName('frontend-test')\n"
            "if s.hasItem('counter'): s.setItem('counter', s.getItem('counter') + 1)\n"
            "else: s.setItem('counter', 1)\n"
            "s.save()\n"
            "try:\n"
            "    with open('/Games/savetest/score.sav', 'r') as f: n = int(f.read())\n"
            "except OSError: n = 0\n"
            "n += 1\n"
            "assert n == s.getItem('counter')\n"
            "with open('/Games/savetest/score.sav', 'w') as f: f.write(str(n))\n"
            "thumby.display.setPixel(0,0,1)\n"
            "while True: thumby.display.update()\n";
        struct retro_game_info save_game = { "savetest.py", source, sizeof(source) - 1, NULL };
        char save_path[512], text[128];
        unsigned pass;
        enable_save_directory = true;
        for (pass = 0; pass < 3; ++pass) {
            if (pass == 0 || pass == 2) CHECK(retro_load_game(&save_game));
            else retro_reset();
            first = false;
            for (i = 0; i < 3000 && !first; ++i) { retro_run(); nanosleep(&delay, NULL); }
            CHECK(first);
            if (pass == 0) {
                for (unsigned restore = 0; restore < 2; ++restore) {
                    size_t checkpoint_size = retro_serialize_size();
                    uint8_t *checkpoint = malloc(checkpoint_size);
                    CHECK(checkpoint_size != 0 && checkpoint != NULL);
                    CHECK(retro_serialize(checkpoint, checkpoint_size));
                    CHECK(retro_unserialize(checkpoint, checkpoint_size));
                    first = false;
                    for (i = 0; i < 3000 && !first; ++i) {
                        retro_run();
                        nanosleep(&delay, NULL);
                    }
                    CHECK(first && shutdowns == 0);
                    free(checkpoint);
                }
            }
            if (pass != 0) retro_unload_game();
        }
        snprintf(save_path, sizeof(save_path), "%s/tetracheilostoma/Saves/frontend-test/persistent.json", system_dir);
        file = fopen(save_path, "r"); CHECK(file != NULL);
        CHECK(fgets(text, sizeof(text), file) != NULL && strstr(text, "3") != NULL && fclose(file) == 0);
        CHECK(unlink(save_path) == 0);
        snprintf(save_path, sizeof(save_path), "%s/tetracheilostoma/Saves/frontend-test", system_dir); CHECK(rmdir(save_path) == 0);
        snprintf(save_path, sizeof(save_path), "%s/tetracheilostoma/Saves", system_dir); CHECK(rmdir(save_path) == 0);
        snprintf(save_path, sizeof(save_path), "%s/tetracheilostoma/Games/savetest/data/score.sav", system_dir);
        file = fopen(save_path, "r"); CHECK(file != NULL);
        CHECK(fgets(text, sizeof(text), file) != NULL && strcmp(text, "3") == 0 && fclose(file) == 0);
        CHECK(unlink(save_path) == 0);
        snprintf(save_path, sizeof(save_path), "%s/tetracheilostoma/Games/savetest/data", system_dir); CHECK(rmdir(save_path) == 0);
        snprintf(save_path, sizeof(save_path), "%s/tetracheilostoma/Games/savetest/baseline", system_dir); CHECK(rmdir(save_path) == 0);
        snprintf(save_path, sizeof(save_path), "%s/tetracheilostoma/Games/savetest", system_dir); CHECK(rmdir(save_path) == 0);
        snprintf(save_path, sizeof(save_path), "%s/tetracheilostoma/Games", system_dir); CHECK(rmdir(save_path) == 0);
        snprintf(save_path, sizeof(save_path), "%s/tetracheilostoma", system_dir); CHECK(rmdir(save_path) == 0);
        enable_save_directory = false;
        first = false;
    }
    retro_deinit();
#ifndef THUMBULATOR_EMBEDDED_WORKER
    CHECK(unlink(worker) == 0);
#else
    CHECK(access(worker, F_OK) == -1 && errno == ENOENT);
#endif
    CHECK(unlink(font_path) == 0 && rmdir(directory) == 0 && rmdir(system_dir) == 0);
    return 0;
}
