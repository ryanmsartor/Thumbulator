// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "libretro.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__unix__) || defined(__APPLE__)
#include <sys/stat.h>
#include <unistd.h>
#endif

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static unsigned errors, messages, warnings, shutdowns, videos, polls, input_reads, logo_frames, menu_frames, menu_start_frames, tinyblocks_title_frames, tinyblocks_gameplay_frames, white_frames;
static unsigned saved_frames, restored_frames;
static unsigned descriptor_updates;
static bool controller_info_valid, core_options_valid;
static bool modern_options_valid;
static unsigned options_version;
static unsigned obsolete_multicore_queries;
static bool measure_audio, audio_stereo = true, press_a;
static unsigned audio_samples, audio_nonzero, audio_transitions;
static int16_t last_audio_sample;
static const char *system_dir;
static bool accept_format = true;
static const char *parent_option = "Disabled";
static char last_message[512];
static char last_warning[512];
static uint8_t uf2[4u * 1024u * 1024u];
static uint8_t logo[72 * 3];
static uint8_t font[480];

static void RETRO_CALLCONV log_message(enum retro_log_level level, const char *format, ...)
{
    va_list args;
    if (level == RETRO_LOG_ERROR) ++errors;
    if (level == RETRO_LOG_WARN) {
        va_start(args, format);
        vsnprintf(last_warning, sizeof(last_warning), format, args);
        va_end(args);
        ++warnings;
    }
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

static bool RETRO_CALLCONV environment(unsigned command, void *data)
{
    if (command == RETRO_ENVIRONMENT_GET_LOG_INTERFACE) {
        ((struct retro_log_callback *)data)->log = log_message;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS) {
        const struct retro_input_descriptor *descriptors = data;
        if (descriptors != NULL && descriptors[0].id == RETRO_DEVICE_ID_JOYPAD_A &&
            descriptors[0].description != NULL && strcmp(descriptors[0].description, "A") == 0)
            ++descriptor_updates;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION) {
        *(unsigned *)data = options_version;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2) {
        const struct retro_core_option_v2_definition *definition =
            ((const struct retro_core_options_v2 *)data)->definitions;
        modern_options_valid =
            strcmp(definition[0].key, "thumbulator_palette") == 0 &&
            strcmp(definition[0].default_value, "Default") == 0 &&
            strcmp(definition[0].values[1].value, "Light Mode") == 0 &&
            strcmp(definition[0].values[2].value, "Terminal") == 0 &&
            strcmp(definition[0].values[3].value, "Virtual") == 0 &&
            strcmp(definition[0].values[4].value, "Blue Raspberry") == 0 &&
            strcmp(definition[1].key, "thumbulator_audio_filter_cutoff") == 0 &&
            strcmp(definition[1].default_value, "Off") == 0 &&
            strcmp(definition[2].key, "thumbulator_audio_filter_mix") == 0 &&
            strcmp(definition[2].default_value, "50%") == 0 &&
            strcmp(definition[3].key, "thumbulator_use_parent") == 0 &&
            strcmp(definition[3].default_value, "Disabled") == 0 &&
            strcmp(definition[4].key, "thumbulator_audio_model") == 0 &&
            strcmp(definition[4].default_value, "LLE") == 0 &&
            strcmp(definition[5].key, "thumbulator_execution_backend") == 0 &&
            strcmp(definition[5].default_value, "JIT") == 0 &&
            definition[6].key == NULL;
        return true;
    }
    if (command == RETRO_ENVIRONMENT_SET_VARIABLES) {
        const struct retro_variable *variable = data;
        bool parent = false, palette = false, audio_model = false, multicore = false;
        for (; variable != NULL && variable->key != NULL; ++variable) {
            if (strcmp(variable->key, "thumbulator_use_parent") == 0) parent = true;
            if (strcmp(variable->key, "thumbulator_palette") == 0 &&
                strcmp(variable->value,
                       "Palette; Default|Light Mode|Terminal|Virtual|Blue Raspberry|Low Contrast") == 0)
                palette = true;
            if (strcmp(variable->key, "thumbulator_audio_model") == 0 &&
                strcmp(variable->value, "Audio Model; LLE|HLE") == 0) audio_model = true;
            if (strcmp(variable->key, "thumbulator_multicore") == 0) multicore = true;
        }
        core_options_valid = parent && palette && audio_model && !multicore;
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
    if (command == RETRO_ENVIRONMENT_SET_MESSAGE) {
        const struct retro_message *message = data;
        if (message->msg != NULL && message->frames != 0) {
            ++messages;
            snprintf(last_message, sizeof(last_message), "%s", message->msg);
        }
        return true;
    }
    if (command == RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY) {
        *(const char **)data = system_dir;
        return system_dir != NULL;
    }
    if (command == RETRO_ENVIRONMENT_SET_PIXEL_FORMAT)
        return accept_format && *(const enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_XRGB8888;
    if (command == RETRO_ENVIRONMENT_GET_VARIABLE) {
        struct retro_variable *variable = data;
        if (strcmp(variable->key, "thumbulator_multicore") == 0) {
            ++obsolete_multicore_queries;
            return false;
        }
        else if (strcmp(variable->key, "thumbulator_use_parent") == 0) variable->value = parent_option;
        else return false;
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
    unsigned x, y;
    if (pixels == NULL || width != 72 || height != 40 || pitch != 72 * sizeof(uint32_t)) return;
    ++videos;
    for (y = 0; y < 40; ++y) {
        for (x = 0; x < 72; ++x) if (pixels[y * 72 + x] != 0x00ffffffu) break;
        if (x != 72) break;
    }
    if (y == 40) ++white_frames;
    if (pixels[0] == 0) {
        for (y = 0; y < 40; ++y) {
            for (x = y == 0 ? 1 : 0; x < 72; ++x)
                if (pixels[y * 72 + x] != 0x00ffffffu) break;
            if (x != 72) break;
        }
        if (y == 40) ++saved_frames;
    }
    if (pixels[0] == 0x00ffffffu && pixels[1] == 0) {
        for (y = 0; y < 40; ++y) {
            for (x = y == 0 ? 2 : 0; x < 72; ++x)
                if (pixels[y * 72 + x] != 0x00ffffffu) break;
            if (x != 72) break;
        }
        if (y == 40) ++restored_frames;
    }
    {
        bool exact_logo = true;
        bool has_black = false, has_white = false;
        for (y = 0; y < 40; ++y) {
            for (x = 0; x < 72; ++x) {
                if (pixels[y * 72 + x] == 0) has_black = true;
                if (pixels[y * 72 + x] == 0x00ffffffu) has_white = true;
            }
        }
        for (y = 0; y < 24; ++y) {
            for (x = 0; x < 72; ++x) {
                uint32_t expected = (logo[(y / 8) * 72 + x] & (1u << (y % 8))) != 0 ? 0x00ffffffu : 0;
                if (pixels[y * 72 + x] != expected) {
                    exact_logo = false;
                    break;
                }
            }
            if (!exact_logo) break;
        }
        if (exact_logo) ++logo_frames;
        else if (has_black && has_white) ++menu_frames;
    }
    if (has_text(pixels, "START", 22, 26)) ++tinyblocks_title_frames;
    if (has_text(pixels, "00000", 38, 4)) ++tinyblocks_gameplay_frames;
    if (has_text(pixels, "Start", 22, 30)) ++menu_start_frames;
}

static void record_audio(int16_t left, int16_t right)
{
    if (!measure_audio) return;
    if (left != right) audio_stereo = false;
    if (left != 0) ++audio_nonzero;
    if (last_audio_sample != 0 && left != 0 && left != last_audio_sample) ++audio_transitions;
    last_audio_sample = left;
    ++audio_samples;
}

static void RETRO_CALLCONV single_audio(int16_t left, int16_t right)
{
    record_audio(left, right);
}

static size_t RETRO_CALLCONV audio(const int16_t *samples, size_t frames)
{
    size_t i;
    if (measure_audio && samples != NULL) {
        for (i = 0; i < frames; ++i) record_audio(samples[2 * i], samples[2 * i + 1]);
    }
    return samples != NULL ? frames : 0;
}

static void RETRO_CALLCONV poll(void) { ++polls; }
static int16_t RETRO_CALLCONV input(unsigned port, unsigned device, unsigned index, unsigned id)
{
    (void)port; (void)device; (void)index;
    ++input_reads;
    if (id == RETRO_DEVICE_ID_JOYPAD_A) return press_a;
    return 0;
}

int main(int argc, char **argv)
{
    static const char python[] = "import os\nos.stat('/Games/test/test.py')\nimport thumby\n"
                                 "thumby.display.fill(1)\nthumby.display.update()\nwhile True: pass\n";
    static const char python_save[] =
        "import thumby\n"
        "s = thumby.saveData\n"
        "s.setName('ThumbulatorSaveTest')\n"
        "saved = s.hasItem('number') and s.getItem('number') == 37\n"
        "if not saved:\n"
        " s.setItem('number', 37)\n"
        " s.save()\n"
        "s.setName('ThumbulatorSaveTest')\n"
        "if s.getItem('number') == 37:\n"
        " thumby.display.fill(1)\n"
        " if saved: thumby.display.setPixel(0, 0, 0)\n"
        " thumby.display.update()\n"
        "while True: pass\n";
    static const char python_audio[] =
        "import thumby\nthumby.audio.set(1200)\n"
        "thumby.display.fill(1)\n"
        "while not thumby.buttonA.pressed(): thumby.display.update()\n"
        "thumby.audio.stop()\nwhile True: pass\n";
    static const char python_thread[] =
        "import _thread, thumby\n"
        "lock = _thread.allocate_lock()\n"
        "lock.acquire()\n"
        "ready = False\n"
        "done = False\n"
        "def worker():\n"
        " global ready, done\n"
        " ready = True\n"
        " lock.acquire()\n"
        " done = True\n"
        " lock.release()\n"
        "_thread.start_new_thread(worker, ())\n"
        "while not ready: pass\n"
        "if done:\n"
        " while True: pass\n"
        "lock.release()\n"
        "while not done: pass\n"
        "thumby.display.fill(1)\n"
        "thumby.display.update()\n"
        "while True: pass\n";
    static const char python_restored[] =
        "import thumby\n"
        "s = thumby.saveData\n"
        "s.setName('ThumbulatorSaveTest')\n"
        "if s.getItem('number') == 37:\n"
        " thumby.display.fill(1)\n"
        " thumby.display.setPixel(1, 0, 0)\n"
        " thumby.display.update()\n"
        "while True: pass\n";
#if defined(__unix__) || defined(__APPLE__)
    static const char python_companions[] =
        "import sys, os\n"
        "os.stat('/Games/Probe/entry.py')\n"
        "sys.path.append('/Games/Probe')\n"
        "import helper\n"
        "import thumby\n"
        "with open('/Games/Probe/data.bin', 'rb') as f: data = f.read()\n"
        "if helper.VALUE == 37 and data in (b'asset', b'new'):\n"
        " thumby.display.fill(1)\n"
        " if data == b'new': thumby.display.setPixel(0, 0, 0)\n"
        " thumby.display.update()\n"
        "while True: pass\n";
    char temporary[] = "/tmp/thumbulator-companions-XXXXXX";
    char directory[256], content_path[256], helper_path[256], asset_path[256], link_path[256];
#endif
    static const char invalid_python[] = "bad\0source";
    struct retro_system_info info;
    struct retro_system_av_info av;
    struct retro_game_info game = { NULL, uf2, sizeof(uf2), NULL };
    FILE *file;
    uint8_t *save;
    size_t save_size;
    unsigned i, old_shutdowns;
    CHECK(argc == 5);
    file = fopen(argv[3], "rb");
    CHECK(file != NULL && fread(logo, 1, sizeof(logo), file) == sizeof(logo));
    CHECK(fgetc(file) == EOF && !ferror(file) && fclose(file) == 0);
    file = fopen(argv[4], "rb");
    CHECK(file != NULL && fread(font, 1, sizeof(font), file) == sizeof(font));
    CHECK(fgetc(file) == EOF && !ferror(file) && fclose(file) == 0);
    file = fopen(argv[2], "rb");
    CHECK(file != NULL && fread(uf2, 1, sizeof(uf2), file) == sizeof(uf2));
    CHECK(fgetc(file) == EOF && !ferror(file) && fclose(file) == 0);
    retro_set_environment(environment);
    CHECK(core_options_valid);
    options_version = 2;
    retro_set_environment(environment);
    CHECK(modern_options_valid);
    retro_set_video_refresh(video);
    retro_set_audio_sample_batch(audio);
    retro_set_input_poll(poll);
    retro_set_input_state(input);
    retro_init();
    CHECK(descriptor_updates == 1 && core_options_valid);
    retro_set_controller_port_device(1, RETRO_DEVICE_NONE);
    CHECK(descriptor_updates == 1);
    retro_set_controller_port_device(0, RETRO_DEVICE_JOYPAD);
    CHECK(descriptor_updates == 2);
    CHECK(retro_api_version() == RETRO_API_VERSION);
    retro_get_system_info(&info);
    CHECK(strcmp(info.library_name, "Thumbulator") == 0);
    CHECK(strcmp(info.library_version, THUMBULATOR_TEST_VERSION) == 0);
    CHECK(strcmp(info.valid_extensions, "uf2|py") == 0 && !info.need_fullpath);
    retro_get_system_av_info(&av);
    CHECK(av.geometry.base_width == 72 && av.geometry.base_height == 40);
    CHECK(!retro_load_game(&game) && errors == 1 && messages == 1);
    system_dir = argv[1];
    accept_format = false;
    CHECK(!retro_load_game(&game) && errors == 2);
    accept_format = true;
    game.size--;
    CHECK(!retro_load_game(&game) && errors == 3);
    game.size++;
    CHECK(retro_load_game(&game));
    CHECK(retro_get_memory_data(RETRO_MEMORY_SAVE_RAM) != NULL &&
          retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) != 0);
    CHECK(controller_info_valid && descriptor_updates == 3);
    CHECK(!retro_load_game(&game) && errors == 4);
    for (i = 0; i < 100 && shutdowns == 0; ++i) retro_run();
    CHECK(shutdowns == 0 && polls != 0 && input_reads == polls * 7);
    retro_run();
    CHECK(shutdowns == 0);
    old_shutdowns = shutdowns;
    {
        size_t state_size = retro_serialize_size();
        uint8_t *state, *expected, *replay;
        CHECK(state_size != 0);
        state = malloc(state_size);
        expected = malloc(state_size);
        replay = malloc(state_size);
        CHECK(state != NULL && expected != NULL && replay != NULL);
        CHECK(retro_serialize(state, state_size));
        state[36] ^= 0x5a;
        CHECK(!retro_unserialize(state, state_size));
        state[36] ^= 0x5a;
        CHECK(retro_unserialize(state, state_size));
        retro_run();
        CHECK(retro_serialize(expected, state_size));
        CHECK(retro_unserialize(state, state_size));
        retro_run();
        CHECK(retro_serialize(replay, state_size));
        CHECK(memcmp(expected, replay, state_size) == 0);
        free(state);
        free(expected);
        free(replay);
    }
    save_size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    save = malloc(save_size);
    CHECK(save != NULL);
    memcpy(save, retro_get_memory_data(RETRO_MEMORY_SAVE_RAM), save_size);
    save[save_size - 1] ^= 0x5a;
    retro_unload_game();
    CHECK(retro_load_game(&game));
    CHECK(retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) == save_size);
    memcpy(retro_get_memory_data(RETRO_MEMORY_SAVE_RAM), save, save_size);
    retro_reset();
    CHECK(((const uint8_t *)retro_get_memory_data(RETRO_MEMORY_SAVE_RAM))[save_size - 1] ==
          save[save_size - 1]);
    retro_unload_game();
    free(save);
    uf2[32] ^= 1;
    CHECK(retro_load_game(&game));
    CHECK(retro_get_memory_data(RETRO_MEMORY_SAVE_RAM) == NULL &&
          retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) == 0);
    retro_unload_game();
    uf2[32] ^= 1;
    CHECK(retro_load_game(&game));
    for (i = 0; i < 1000 && shutdowns == old_shutdowns && logo_frames == 0; ++i) retro_run();
    if (shutdowns != old_shutdowns || logo_frames == 0)
        fprintf(stderr, "firmware logo trace: frames %u, shutdowns %u, message %s\n",
                i, shutdowns, last_message);
    CHECK(shutdowns == old_shutdowns && logo_frames != 0);
    menu_frames = 0;
    menu_start_frames = 0;
    for (i = 0; i < 5000 && menu_start_frames == 0 && shutdowns == old_shutdowns; ++i) retro_run();
    if (menu_start_frames == 0)
        fprintf(stderr, "Firmware menu entry trace: frames %u, shutdowns %u, message %s\n",
                i, shutdowns, last_message);
    CHECK(menu_start_frames != 0);
    press_a = true;
    for (i = 0; i < 30; ++i) retro_run();
    press_a = false;
    tinyblocks_title_frames = 0;
    for (i = 0; i < 10000 && tinyblocks_title_frames == 0 && shutdowns == old_shutdowns; ++i)
        retro_run();
    if (tinyblocks_title_frames == 0)
        fprintf(stderr, "Firmware menu launch trace: frames %u, shutdowns %u, message %s\n",
                i, shutdowns, last_message);
    CHECK(warnings != 0 &&
          strstr(last_warning, "firmware requested a soft reset") != NULL);
    CHECK(tinyblocks_title_frames != 0 && shutdowns == old_shutdowns);
    press_a = true;
    for (i = 0; i < 12; ++i) retro_run();
    press_a = false;
    tinyblocks_gameplay_frames = 0;
    for (i = 0; i < 10000 && tinyblocks_gameplay_frames == 0 && shutdowns == old_shutdowns; ++i)
        retro_run();
    if (tinyblocks_gameplay_frames == 0)
        fprintf(stderr, "Firmware TinyBlocks gameplay trace: frames %u, shutdowns %u, message %s\n",
                i, shutdowns, last_message);
    CHECK(tinyblocks_gameplay_frames != 0 && shutdowns == old_shutdowns);
    retro_reset();
    logo_frames = 0;
    for (i = 0; i < 1000 && shutdowns == old_shutdowns && logo_frames == 0; ++i) retro_run();
    CHECK(shutdowns == old_shutdowns && logo_frames != 0);
    retro_unload_game();
    game.path = "thread.py";
    game.data = python_thread;
    game.size = sizeof(python_thread) - 1;
    CHECK(retro_load_game(&game));
    white_frames = 0;
    for (i = 0; i < 6000 && shutdowns == old_shutdowns && white_frames == 0; ++i) retro_run();
    if (shutdowns != old_shutdowns || white_frames == 0)
        fprintf(stderr, "Core 1 thread trace: frames %u, shutdowns %u, message %s\n", i, shutdowns, last_message);
    CHECK(shutdowns == old_shutdowns && white_frames != 0);
    retro_reset();
    white_frames = 0;
    for (i = 0; i < 6000 && shutdowns == old_shutdowns && white_frames == 0; ++i) retro_run();
    CHECK(shutdowns == old_shutdowns && white_frames != 0);
    retro_unload_game();
    game.path = "test.py";
    game.data = invalid_python;
    game.size = sizeof(invalid_python) - 1;
    CHECK(!retro_load_game(&game) && strstr(last_message, "could not stage Python game") != NULL);
    game.path = NULL;
    game.data = python;
    game.size = sizeof(python) - 1;
    CHECK(retro_load_game(&game));
    retro_unload_game();
    game.path = "test.PY";
    CHECK(retro_load_game(&game));
    for (i = 0; i < 3000 && shutdowns == old_shutdowns && white_frames == 0; ++i) retro_run();
    if (shutdowns != old_shutdowns || white_frames == 0)
        fprintf(stderr, "Python trace: frames %u, shutdowns %u, message %s\n", i, shutdowns, last_message);
    CHECK(shutdowns == old_shutdowns && white_frames != 0);
    retro_reset();
    white_frames = 0;
    for (i = 0; i < 3000 && shutdowns == old_shutdowns && white_frames == 0; ++i) retro_run();
    CHECK(shutdowns == old_shutdowns && white_frames != 0);
    retro_unload_game();
#if defined(__unix__) || defined(__APPLE__)
    CHECK(mkdtemp(temporary) != NULL);
    CHECK(snprintf(directory, sizeof(directory), "%s/Probe", temporary) > 0);
    CHECK(mkdir(directory, 0700) == 0);
    CHECK(snprintf(content_path, sizeof(content_path), "%s/Probe/entry.py", temporary) > 0);
    CHECK(snprintf(helper_path, sizeof(helper_path), "%s/Probe/helper.py", temporary) > 0);
    CHECK(snprintf(asset_path, sizeof(asset_path), "%s/Probe/data.bin", temporary) > 0);
    CHECK(snprintf(link_path, sizeof(link_path), "%s/Probe/link.bin", temporary) > 0);
    file = fopen(content_path, "wb");
    CHECK(file != NULL && fputs("invalid source", file) >= 0 && fclose(file) == 0);
    file = fopen(helper_path, "wb");
    CHECK(file != NULL && fputs("VALUE = 37\n", file) >= 0 && fclose(file) == 0);
    file = fopen(asset_path, "wb");
    CHECK(file != NULL && fwrite("asset", 1, 5, file) == 5 && fclose(file) == 0);
    game.path = content_path;
    game.data = python_companions;
    game.size = sizeof(python_companions) - 1;
    parent_option = "Enabled";
    CHECK(symlink("data.bin", link_path) == 0);
    CHECK(!retro_load_game(&game) && strstr(last_message, "could not stage Python game") != NULL);
    CHECK(unlink(link_path) == 0);
    CHECK(retro_load_game(&game));
    white_frames = 0;
    for (i = 0; i < 5000 && shutdowns == old_shutdowns && white_frames == 0; ++i) retro_run();
    if (shutdowns != old_shutdowns || white_frames == 0)
        fprintf(stderr, "Companion trace: frames %u, shutdowns %u, message %s\n", i, shutdowns, last_message);
    CHECK(shutdowns == old_shutdowns && white_frames != 0);
    save_size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    save = malloc(save_size);
    CHECK(save != NULL);
    memcpy(save, retro_get_memory_data(RETRO_MEMORY_SAVE_RAM), save_size);
    retro_unload_game();
    file = fopen(asset_path, "wb");
    CHECK(file != NULL && fwrite("new", 1, 3, file) == 3 && fclose(file) == 0);
    CHECK(retro_load_game(&game));
    memcpy(retro_get_memory_data(RETRO_MEMORY_SAVE_RAM), save, save_size);
    free(save);
    saved_frames = 0;
    for (i = 0; i < 5000 && shutdowns == old_shutdowns && saved_frames == 0; ++i) retro_run();
    if (shutdowns != old_shutdowns || saved_frames == 0)
        fprintf(stderr, "Companion restore trace: frames %u, shutdowns %u, message %s\n", i, shutdowns, last_message);
    CHECK(shutdowns == old_shutdowns && saved_frames != 0);
    retro_unload_game();
    CHECK(unlink(content_path) == 0 && unlink(helper_path) == 0 && unlink(asset_path) == 0);
    CHECK(rmdir(directory) == 0 && rmdir(temporary) == 0);
    game.path = "test.PY";
    parent_option = "Disabled";
#endif
    game.data = python_save;
    game.size = sizeof(python_save) - 1;
    CHECK(retro_load_game(&game));
    white_frames = 0;
    for (i = 0; i < 5000 && shutdowns == old_shutdowns && white_frames == 0; ++i) retro_run();
    if (shutdowns != old_shutdowns || white_frames == 0)
        fprintf(stderr, "Python save trace: frames %u, shutdowns %u, message %s\n", i, shutdowns, last_message);
    CHECK(shutdowns == old_shutdowns && white_frames != 0);
    saved_frames = 0;
    retro_reset();
    for (i = 0; i < 5000 && shutdowns == old_shutdowns && saved_frames == 0; ++i) retro_run();
    if (shutdowns != old_shutdowns || saved_frames == 0)
        fprintf(stderr, "Python save reset trace: frames %u, shutdowns %u, message %s\n", i, shutdowns, last_message);
    CHECK(shutdowns == old_shutdowns && saved_frames != 0);
    save_size = retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    CHECK(save_size > 0 && retro_get_memory_data(RETRO_MEMORY_SAVE_RAM) != NULL &&
          retro_get_memory_data(RETRO_MEMORY_SYSTEM_RAM) == NULL);
    save = malloc(save_size);
    CHECK(save != NULL);
    memcpy(save, retro_get_memory_data(RETRO_MEMORY_SAVE_RAM), save_size);
    retro_unload_game();
    CHECK(retro_get_memory_data(RETRO_MEMORY_SAVE_RAM) == NULL &&
          retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) == 0);
    game.data = python_restored;
    game.size = sizeof(python_restored) - 1;
    CHECK(retro_load_game(&game));
    CHECK(retro_get_memory_size(RETRO_MEMORY_SAVE_RAM) == save_size);
    memcpy(retro_get_memory_data(RETRO_MEMORY_SAVE_RAM), save, save_size);
    free(save);
    restored_frames = 0;
    for (i = 0; i < 5000 && shutdowns == old_shutdowns && restored_frames == 0; ++i) retro_run();
    if (shutdowns != old_shutdowns || restored_frames == 0)
        fprintf(stderr, "Python save restore trace: frames %u, shutdowns %u, message %s\n", i, shutdowns, last_message);
    CHECK(shutdowns == old_shutdowns && restored_frames != 0);
    retro_unload_game();
    game.data = python_audio;
    game.size = sizeof(python_audio) - 1;
    CHECK(retro_load_game(&game));
    white_frames = 0;
    for (i = 0; i < 3000 && shutdowns == old_shutdowns && white_frames == 0; ++i) retro_run();
    if (shutdowns != old_shutdowns || white_frames == 0)
        fprintf(stderr, "Python audio trace: frames %u, shutdowns %u, message %s\n", i, shutdowns, last_message);
    CHECK(shutdowns == old_shutdowns && white_frames != 0);
    measure_audio = true;
    for (i = 0; i < 6 && shutdowns == old_shutdowns; ++i) retro_run();
    CHECK(shutdowns == old_shutdowns && audio_stereo && audio_samples == 4800 && audio_nonzero == 4800 &&
          audio_transitions >= 225 && audio_transitions <= 255);
    audio_samples = audio_nonzero = audio_transitions = 0;
    last_audio_sample = 0;
    retro_set_audio_sample(single_audio);
    retro_set_audio_sample_batch(NULL);
    for (i = 0; i < 3 && shutdowns == old_shutdowns; ++i) retro_run();
    CHECK(shutdowns == old_shutdowns && audio_stereo && audio_samples == 2400 && audio_nonzero == 2400 &&
          audio_transitions >= 112 && audio_transitions <= 128);
    retro_set_audio_sample_batch(audio);
    press_a = true;
    {
        unsigned silent_frames = 0;
        for (i = 0; i < 600 && shutdowns == old_shutdowns && silent_frames < 3; ++i) {
            unsigned previous_nonzero = audio_nonzero;
            retro_run();
            silent_frames = audio_nonzero == previous_nonzero ? silent_frames + 1 : 0;
        }
        CHECK(shutdowns == old_shutdowns && silent_frames == 3);
    }
    press_a = false;
    audio_nonzero = 0;
    retro_reset();
    retro_run();
    CHECK(audio_nonzero == 0);
    measure_audio = false;
    retro_unload_game();
    game.data = python;
    game.size = sizeof(python) - 1;
    CHECK(retro_load_game(&game));
    memset(retro_get_memory_data(RETRO_MEMORY_SAVE_RAM), 0, retro_get_memory_size(RETRO_MEMORY_SAVE_RAM));
    retro_run();
    CHECK(shutdowns == old_shutdowns + 1 &&
          strstr(last_message, "could not restore Python game filesystem") != NULL);
    retro_unload_game();
    retro_deinit();
    CHECK(obsolete_multicore_queries == 0);
    return 0;
}
