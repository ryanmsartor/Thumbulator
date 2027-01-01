// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "assets.h"
#include "game_files.h"
#include "input.h"
#include "options.h"
#include "audio_filter.h"
#include "process_bridge.h"
#include "pacing.h"
#include "replay.h"
#include "checkpoint.h"
#ifdef THUMBULATOR_EMBEDDED_WORKER
#include "worker_image.h"
#endif

#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>

enum { CORE_RATE = 48000, CORE_FPS = 60, CORE_AUDIO_FRAMES = CORE_RATE / CORE_FPS, CORE_PATH_SIZE = 4096 };
enum { WORKER_SHUTDOWN_WAIT_MS = 250 };

static retro_environment_t environment;
static retro_video_refresh_t video_refresh;
static retro_audio_sample_t audio_sample;
static retro_audio_sample_batch_t audio_batch;
static retro_input_poll_t input_poll;
static retro_input_state_t input_state;
static retro_log_printf_t logger;
static tetracheilostoma_process_session *session;
static tetracheilostoma_libretro_process_bridge bridge;
static char *source_copy, *name_copy;
static size_t source_length;
static char save_root[CORE_PATH_SIZE];
static uint8_t *checkpoint_cache;
static size_t checkpoint_cache_length;
static uint64_t audio_output_hash = UINT64_C(14695981039346656037);
static tetracheilostoma_game_files game_files;
static uint8_t small_font[THUMBULATOR_SMALL_FONT_SIZE];
static uint8_t large_font[THUMBULATOR_LARGE_FONT_SIZE];
static uint8_t font[THUMBULATOR_DEFAULT_FONT_SIZE];
#ifndef THUMBULATOR_EMBEDDED_WORKER
static char worker_path[CORE_PATH_SIZE];
#else
extern const uint8_t tetracheilostoma_worker_image_start[], tetracheilostoma_worker_image_end[];
#endif
static bool runtime_failed, audio_backpressure, joypad_connected;
static bool fastforward_warning;
static bool netpacket_active, netpacket_peer_connected;
static uint16_t netpacket_peer_id;
static retro_netpacket_send_t netpacket_send;
static retro_netpacket_poll_receive_t netpacket_poll_receive;
static thumbulator_libretro_fastforward fastforward;
static thumbulator_palette palette;
static thumbulator_libretro_audio_filter audio_filter;
static thumbulator_audio_filter_settings audio_filter_settings;
static tetracheilostoma_pacing pacing;
static void RETRO_CALLCONV netpacket_start(uint16_t client_id,
                                           retro_netpacket_send_t send_fn,
                                           retro_netpacket_poll_receive_t poll_receive_fn);
static void RETRO_CALLCONV netpacket_receive(const void *buffer, size_t length,
                                             uint16_t client_id);
static void RETRO_CALLCONV netpacket_stop(void);
static void RETRO_CALLCONV netpacket_poll(void);
static bool RETRO_CALLCONV netpacket_connected(uint16_t client_id);
static void RETRO_CALLCONV netpacket_disconnected(uint16_t client_id);

static const struct retro_netpacket_callback netpacket_callback = {
    netpacket_start, netpacket_receive, netpacket_stop, netpacket_poll,
    netpacket_connected, netpacket_disconnected, "Thumbulator-Link/1"
};
static void report(enum retro_log_level level, const char *message, int error);
static void request_shutdown(const char *message, int error);
static void discard_checkpoint_cache(void)
{
    free(checkpoint_cache);
    checkpoint_cache = NULL;
    checkpoint_cache_length = 0;
}
static void RETRO_CALLCONV core_video_refresh(const void *data, unsigned width, unsigned height, size_t pitch)
{
    static uint32_t colored[THUMBY_WIDTH * THUMBY_HEIGHT];
    const uint32_t *pixels = data;
    if (palette == THUMBULATOR_PALETTE_DEFAULT && bridge.brightness == 127) {
        video_refresh(data, width, height, pitch);
        return;
    }
    thumbulator_libretro_palette_convert(palette, pixels, colored,
                                         THUMBY_WIDTH * THUMBY_HEIGHT, bridge.brightness);
    video_refresh(colored, width, height, pitch);
}

static size_t RETRO_CALLCONV core_audio_output(const int16_t *samples, size_t frames)
{
    size_t i;
    size_t written;
    if (frames > CORE_AUDIO_FRAMES) return 0;
    if (audio_batch != NULL) {
        written = audio_batch(samples, frames);
        audio_output_hash = tetracheilostoma_replay_hash_step(
            audio_output_hash, samples, written * 2 * sizeof(*samples));
        return written;
    }
    for (i = 0; i < frames; ++i) audio_sample(samples[2 * i], samples[2 * i + 1]);
    audio_output_hash = tetracheilostoma_replay_hash_step(
        audio_output_hash, samples, frames * 2 * sizeof(*samples));
    return frames;
}

static int16_t RETRO_CALLCONV core_input_state(unsigned port, unsigned device, unsigned index, unsigned id)
{
    if (!joypad_connected) return 0;
    return input_state(port, device, index, id);
}

static void RETRO_CALLCONV netpacket_start(uint16_t client_id,
                                           retro_netpacket_send_t send_fn,
                                           retro_netpacket_poll_receive_t poll_receive_fn)
{
    netpacket_active = true;
    netpacket_send = send_fn;
    netpacket_poll_receive = poll_receive_fn;
    netpacket_peer_connected = client_id != 0;
    netpacket_peer_id = client_id != 0 ? 0 : RETRO_NETPACKET_BROADCAST;
    if (session != NULL)
        tetracheilostoma_libretro_process_bridge_link_start(
            &bridge, netpacket_peer_connected, netpacket_send);
}

static void RETRO_CALLCONV netpacket_receive(const void *buffer, size_t length,
                                             uint16_t client_id)
{
    int error;
    audio_output_hash = UINT64_C(14695981039346656037);
    const uint8_t *packet = buffer;
    size_t payload_length;
    if (!netpacket_active || packet == NULL || length < 4 || length > 516 ||
        packet[0] != 0x54 || packet[1] != 0x4c) return;
    payload_length = (size_t)packet[2] | (size_t)packet[3] << 8;
    if (payload_length > 512 || payload_length + 4 != length ||
        !netpacket_peer_connected || client_id != netpacket_peer_id)
        return;
    if (session == NULL) return;
    error = tetracheilostoma_libretro_process_bridge_link_receive(&bridge, buffer, length);
    if (error == ENOSPC) request_shutdown("link receive queue overflow", error);
    else if (error != 0 && error != EINVAL && error != EPROTO)
        request_shutdown("could not queue link packet", error);
}

static void RETRO_CALLCONV netpacket_stop(void)
{
    netpacket_active = false;
    netpacket_peer_connected = false;
    netpacket_send = NULL;
    netpacket_poll_receive = NULL;
    if (session != NULL)
        tetracheilostoma_libretro_process_bridge_link_start(&bridge, false, NULL);
}

static void RETRO_CALLCONV netpacket_poll(void)
{
    if (netpacket_poll_receive != NULL) netpacket_poll_receive();
}

static bool RETRO_CALLCONV netpacket_connected(uint16_t client_id)
{
    if (!netpacket_active || (netpacket_peer_connected && netpacket_peer_id != client_id))
        return false;
    netpacket_peer_connected = true;
    netpacket_peer_id = client_id;
    if (session != NULL)
        tetracheilostoma_libretro_process_bridge_link_start(
            &bridge, true, netpacket_send);
    return true;
}

static void RETRO_CALLCONV netpacket_disconnected(uint16_t client_id)
{
    if (!netpacket_peer_connected || netpacket_peer_id != client_id) return;
    netpacket_peer_connected = false;
    netpacket_peer_id = RETRO_NETPACKET_BROADCAST;
    if (session != NULL)
        tetracheilostoma_libretro_process_bridge_link_start(
            &bridge, false, netpacket_send);
}

static void report(enum retro_log_level level, const char *message, int error)
{
    const char *detail = error != 0 ? strerror(error) : "";
    if (logger != NULL) logger(level, "Thumbulator: %s%s%s\n", message, error != 0 ? ": " : "", detail);
    else fprintf(stderr, "Thumbulator: %s%s%s\n", message, error != 0 ? ": " : "", detail);
    if (level == RETRO_LOG_ERROR && environment != NULL) {
        char text[512];
        struct retro_message notice = { text, CORE_FPS * 5 };
        snprintf(text, sizeof(text), "Thumbulator: %s%s%s", message, error != 0 ? ": " : "", detail);
        environment(RETRO_ENVIRONMENT_SET_MESSAGE, &notice);
    }
}

static int stage_runtime_font(const char *name, const uint8_t *data, size_t length)
{
    tetracheilostoma_process_file *items;
    char *name_copy;
    uint8_t *data_copy;
    size_t name_length;
    if (name == NULL || data == NULL || length == 0 ||
        game_files.count >= SIZE_MAX / sizeof(*game_files.items)) return EINVAL;
    name_length = strlen(name);
    items = realloc(game_files.items, (game_files.count + 1) * sizeof(*game_files.items));
    if (items == NULL) return ENOMEM;
    game_files.items = items;
    name_copy = malloc(name_length + 1);
    data_copy = malloc(length);
    if (name_copy == NULL || data_copy == NULL) {
        free(name_copy);
        free(data_copy);
        return ENOMEM;
    }
    memcpy(name_copy, name, name_length + 1);
    memcpy(data_copy, data, length);
    game_files.items[game_files.count++] = (tetracheilostoma_process_file){
        .name = name_copy, .data = data_copy, .length = length
    };
    return 0;
}

static void update_fastforward(bool held)
{
    if (thumbulator_libretro_fastforward_update(&fastforward, environment, held)) {
        fastforward_warning = false;
    } else if (!fastforward_warning) {
        report(RETRO_LOG_WARN, "could not change frontend fast-forward", 0);
        fastforward_warning = true;
    }
}

static void RETRO_CALLCONV core_input_poll(void)
{
    input_poll();
    update_fastforward(joypad_connected &&
                       input_state(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2) != 0);
}

static void request_shutdown(const char *message, int error)
{
    int stop_error;
    if (runtime_failed) return;
    runtime_failed = true;
    update_fastforward(false);
    if (message != NULL) report(RETRO_LOG_ERROR, message, error);
    if (session != NULL) {
        stop_error = tetracheilostoma_process_session_stop(session);
        if (stop_error != 0 && stop_error != ESRCH && stop_error != ECHILD)
            report(RETRO_LOG_ERROR, "could not terminate native worker", stop_error);
    }
    if (environment != NULL) environment(RETRO_ENVIRONMENT_SHUTDOWN, NULL);
}

static bool verify_replay_checkpoint(void)
{
    uint64_t expected;
    if (session == NULL ||
        !tetracheilostoma_process_session_replay_exhausted(session))
        return true;
    expected = tetracheilostoma_process_session_replay_framebuffer_hash(session);
    if (expected != 0 &&
        expected != tetracheilostoma_replay_hash(bridge.pixels, sizeof(bridge.pixels)))
        return false;
    if (tetracheilostoma_process_session_replay_audio_hash(session) !=
        audio_output_hash)
        return false;
    if (!tetracheilostoma_process_session_replay_storage_matches(session))
        return false;
    tetracheilostoma_process_session_replay_finish(session);
    return true;
}

static bool close_session(void)
{
    int error, status;
    if (session == NULL) return true;
    error = tetracheilostoma_process_session_stop(session);
    if (error != 0 && error != ESRCH && error != ECHILD) {
        report(RETRO_LOG_ERROR, "could not terminate native worker", error);
        return false;
    }

    if (error != ECHILD)
        error = tetracheilostoma_process_session_wait_timeout(session, WORKER_SHUTDOWN_WAIT_MS, &status);
    if (error == ECHILD) {
        report(RETRO_LOG_ERROR, "native worker was reaped externally; exit status unavailable", error);
    } else if (error != 0) {
        report(RETRO_LOG_ERROR, error == ETIMEDOUT ?
               "timed out waiting for native worker; cleanup will be retried" :
               "could not reap native worker", error);
        return false;
    }
    error = tetracheilostoma_process_session_close(session);
    if (error != 0) {
        report(RETRO_LOG_ERROR, "could not close native worker", error);
        return false;
    }
    session = NULL;
    memset(&bridge, 0, sizeof(bridge));
    return true;
}

static void reap_shutdown_session(void)
{
    bool done = false;
    int status, error;
    if (session == NULL) return;
    error = tetracheilostoma_process_session_reap(session, &done, &status);
    if ((error == 0 || error == ECHILD) && done) {
        error = tetracheilostoma_process_session_close(session);
        if (error == 0) {
            session = NULL;
            bridge.session = NULL;
        }
    } else if (error != 0 && error != ECHILD && error != EINTR) {
        report(RETRO_LOG_ERROR, "could not poll native worker shutdown", error);
    }
}

static bool start_session(void)
{
    tetracheilostoma_process_start start = {
        .name = name_copy, .source = source_copy, .source_length = source_length,
        .font = font, .font_length = sizeof(font), .files = game_files.items,
        .file_count = game_files.count, .empty_font_fallback = true,
        .link_connected = netpacket_peer_connected
    };
    int error;
    struct retro_variable marker = { "tetracheilostoma_mask_emulator", NULL };
    struct retro_variable font_fallback = { "tetracheilostoma_empty_font_fallback", NULL };
    if (environment != NULL && environment(RETRO_ENVIRONMENT_GET_VARIABLE, &marker) && marker.value != NULL) {
        if (strcmp(marker.value, "Disabled") == 0) start.expose_emulator_module = true;
        else if (strcmp(marker.value, "Enabled") != 0) report(RETRO_LOG_WARN, "unknown emulator module option", 0);
    }
    if (environment != NULL && environment(RETRO_ENVIRONMENT_GET_VARIABLE, &font_fallback) &&
        font_fallback.value != NULL) {
        if (strcmp(font_fallback.value, "Disabled") == 0) start.empty_font_fallback = false;
        else if (strcmp(font_fallback.value, "Enabled") != 0)
            report(RETRO_LOG_WARN, "unknown empty custom font fallback option", 0);
    }
#ifdef THUMBULATOR_EMBEDDED_WORKER
    uintptr_t begin = (uintptr_t)tetracheilostoma_worker_image_start;
    uintptr_t end = (uintptr_t)tetracheilostoma_worker_image_end;
    char image_path[64];
    int fd, written;
    if (end <= begin) {
        report(RETRO_LOG_ERROR, "invalid embedded worker image", 0);
        return false;
    }
    error = tetracheilostoma_worker_image_open(tetracheilostoma_worker_image_start, (size_t)(end - begin), &fd);
    if (error != 0) {
        report(RETRO_LOG_ERROR, "could not prepare embedded worker", error);
        return false;
    }
    written = snprintf(image_path, sizeof(image_path), "/proc/self/fd/%d", fd);
    if (written < 0 || (size_t)written >= sizeof(image_path))
        error = ENAMETOOLONG;
    else
        error = tetracheilostoma_process_session_create_with_saves(image_path, &start, save_root[0] ? save_root : NULL, &session);
    if (close(fd) != 0) report(RETRO_LOG_WARN, "could not close embedded worker descriptor", errno);
#else
    error = tetracheilostoma_process_session_create_with_saves(worker_path, &start, save_root[0] ? save_root : NULL, &session);
#endif
    if (error != 0) {
        report(RETRO_LOG_ERROR, "could not start native worker", error);
        return false;
    }
    if (tetracheilostoma_process_session_state(session) == TETRACHEILOSTOMA_PROCESS_FAILED) {
        tetracheilostoma_process_event event;
        bool available;
        error = tetracheilostoma_process_session_pump(session, &event, &available);
        report(RETRO_LOG_ERROR, "could not start native worker", error);
        return false;
    }
    if (!tetracheilostoma_libretro_process_bridge_init(&bridge, session, CORE_RATE)) {
        report(RETRO_LOG_ERROR, "could not initialize process bridge", 0);
        return false;
    }
    pacing = (tetracheilostoma_pacing){ 0 };
    thumbulator_libretro_audio_set_filter(&bridge.audio, &audio_filter);
    runtime_failed = false;
    audio_backpressure = false;
    return true;
}

RETRO_API void retro_set_environment(retro_environment_t cb)
{
    environment = cb;
    thumbulator_libretro_options_register(cb);
    if (environment != NULL)
        environment(RETRO_ENVIRONMENT_SET_NETPACKET_INTERFACE,
                    (void *)&netpacket_callback);
}
RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) { video_refresh = cb; }
RETRO_API void retro_set_audio_sample(retro_audio_sample_t cb) { audio_sample = cb; }
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio_batch = cb; }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { input_poll = cb; }
RETRO_API void retro_set_input_state(retro_input_state_t cb) { input_state = cb; }

RETRO_API void retro_init(void)
{
    struct retro_log_callback callback = { 0 };
    logger = NULL;
    palette = THUMBULATOR_PALETTE_DEFAULT;
    thumbulator_libretro_audio_filter_init(&audio_filter, CORE_RATE);
    audio_filter_settings = (thumbulator_audio_filter_settings){ 0, 50 };
    thumbulator_libretro_audio_filter_configure(&audio_filter, audio_filter_settings);
    if (environment != NULL && environment(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &callback))
        logger = callback.log;
    joypad_connected = true;
    fastforward = (thumbulator_libretro_fastforward){ 0 };
    fastforward_warning = false;
    thumbulator_libretro_publish_input_descriptors(environment);
}

RETRO_API void retro_unload_game(void)
{
    update_fastforward(false);
    discard_checkpoint_cache();
    if (!close_session()) {
        runtime_failed = true;
        return;
    }
    tetracheilostoma_game_files_free(&game_files);
    free(source_copy);
    free(name_copy);
    source_copy = name_copy = NULL;
    source_length = 0;
    save_root[0] = '\0';
    runtime_failed = audio_backpressure = false;
}

RETRO_API void retro_deinit(void)
{
    retro_unload_game();
    discard_checkpoint_cache();
    netpacket_active = false;
    netpacket_peer_connected = false;
    netpacket_send = NULL;
    netpacket_poll_receive = NULL;
    if (session != NULL) {
        int error = tetracheilostoma_process_session_abandon(session);
        if (error != 0) report(RETRO_LOG_ERROR, "could not release native worker resources", error);
        session = NULL;
        memset(&bridge, 0, sizeof(bridge));
        tetracheilostoma_game_files_free(&game_files);
        free(source_copy);
        free(name_copy);
        source_copy = name_copy = NULL;
        source_length = 0;
    }
    logger = NULL;
    environment = NULL;
    video_refresh = NULL;
    audio_sample = NULL;
    audio_batch = NULL;
    input_poll = NULL;
    input_state = NULL;
}

RETRO_API unsigned retro_api_version(void) { return RETRO_API_VERSION; }

RETRO_API void retro_get_system_info(struct retro_system_info *info)
{
    if (info == NULL) return;
    *info = (struct retro_system_info){ "Tetracheilostoma",
                                        TETRACHEILOSTOMA_VERSION,
                                        "py", false, true };
}

RETRO_API void retro_get_system_av_info(struct retro_system_av_info *info)
{
    if (info == NULL) return;
    *info = (struct retro_system_av_info){
        { THUMBY_WIDTH, THUMBY_HEIGHT, THUMBY_WIDTH, THUMBY_HEIGHT, (float)THUMBY_WIDTH / THUMBY_HEIGHT },
        { CORE_FPS, CORE_RATE }
    };
}

RETRO_API void retro_set_controller_port_device(unsigned port, unsigned device)
{
    if (port != 0) return;
    joypad_connected = (device & RETRO_DEVICE_MASK) == RETRO_DEVICE_JOYPAD;
    if (!joypad_connected) update_fastforward(false);
    if (!joypad_connected && device != RETRO_DEVICE_NONE)
        report(RETRO_LOG_WARN, "unsupported controller; input disabled", 0);
    thumbulator_libretro_publish_input_descriptors(environment);
}

RETRO_API bool retro_load_game(const struct retro_game_info *game)
{
    enum retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
    const char *system_dir = NULL, *save_dir = NULL, *name;
    char font_path[CORE_PATH_SIZE], absolute_save_dir[CORE_PATH_SIZE];
    tetracheilostoma_process_start start;
    size_t name_length, start_size;
    int error;
    bool has_system_dir;
    if (environment == NULL || game == NULL || game->data == NULL || game->size == 0 ||
        session != NULL || source_copy != NULL) {
        report(RETRO_LOG_ERROR, "invalid content or core state", 0);
        return false;
    }
    if (!environment(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format)) {
        report(RETRO_LOG_ERROR, "frontend does not support XRGB8888", 0);
        return false;
    }
    save_root[0] = '\0';
    if (environment(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &save_dir) && save_dir != NULL && save_dir[0] != '\0') {
        struct stat status;
        int written;
        if (save_dir[0] != '/') {
            char cwd[CORE_PATH_SIZE];
            if (getcwd(cwd, sizeof(cwd)) == NULL) {
                report(RETRO_LOG_ERROR, "could not resolve save directory", errno);
                return false;
            }
            written = snprintf(absolute_save_dir, sizeof(absolute_save_dir), "%s/%s", cwd, save_dir);
            if (written < 0 || (size_t)written >= sizeof(absolute_save_dir)) {
                report(RETRO_LOG_ERROR, "could not resolve save directory", ENAMETOOLONG);
                return false;
            }
            save_dir = absolute_save_dir;
        }
        written = snprintf(save_root, sizeof(save_root), "%s/tetracheilostoma", save_dir);
        if (written < 0 || (size_t)written >= sizeof(save_root)) error = ENAMETOOLONG;
        else if (mkdir(save_root, 0700) != 0 && errno != EEXIST) error = errno;
        else if (stat(save_root, &status) != 0) error = errno;
        else if (!S_ISDIR(status.st_mode)) error = ENOTDIR;
        else {
            written = snprintf(save_root, sizeof(save_root), "%s/tetracheilostoma/Saves", save_dir);
            if (written < 0 || (size_t)written >= sizeof(save_root)) error = ENAMETOOLONG;
            else if (mkdir(save_root, 0700) != 0 && errno != EEXIST) error = errno;
            else if (stat(save_root, &status) != 0) error = errno;
            else if (!S_ISDIR(status.st_mode)) error = ENOTDIR;
            else error = 0;
        }
        if (error != 0) {
            save_root[0] = '\0';
            report(RETRO_LOG_ERROR, "could not prepare save directory", error);
            return false;
        }
    }
    has_system_dir = environment(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &system_dir) &&
                     system_dir != NULL && system_dir[0] != '\0';
#ifndef THUMBULATOR_EMBEDDED_WORKER
    if (!has_system_dir) {
        report(RETRO_LOG_ERROR, "frontend did not provide a system directory", 0);
        return false;
    }
    error = thumbulator_libretro_asset_path(system_dir, "tetracheilostoma_worker", worker_path, sizeof(worker_path));
    if (error == 0 && access(worker_path, F_OK) != 0 && errno == ENOENT)
        error = thumbulator_libretro_system_path(system_dir, "tetracheilostoma_worker",
                                                 worker_path, sizeof(worker_path));
    if (error != 0) {
        report(RETRO_LOG_ERROR, "could not construct native asset paths", error);
        return false;
    }
#endif
    error = ENOENT;
    if (has_system_dir) {
        error = thumbulator_libretro_asset_path(system_dir, "font5x7.bin", font_path, sizeof(font_path));
        if (error == 0) error = thumbulator_libretro_read_font(font_path, font);
        if (error == ENOENT) {
            error = thumbulator_libretro_system_path(system_dir, "font5x7.bin", font_path, sizeof(font_path));
            if (error == 0) error = thumbulator_libretro_read_font(font_path, font);
        }
    }
    if (error == ENOENT) {
        thumbulator_libretro_builtin_font(font);
        report(RETRO_LOG_INFO, "using built-in fallback font", 0);
        error = 0;
    }
    if (error != 0) {
        report(RETRO_LOG_ERROR, "could not load system font5x7.bin", error);
        return false;
    }
    error = ENOENT;
    if (has_system_dir) {
        error = thumbulator_libretro_asset_path(system_dir, "font3x5.bin", font_path, sizeof(font_path));
        if (error == 0) error = thumbulator_libretro_read_small_font(font_path, small_font);
        if (error == ENOENT) {
            error = thumbulator_libretro_system_path(system_dir, "font3x5.bin", font_path, sizeof(font_path));
            if (error == 0) error = thumbulator_libretro_read_small_font(font_path, small_font);
        }
    }
    if (error == ENOENT) {
        thumbulator_libretro_builtin_small_font(small_font);
        report(RETRO_LOG_INFO, "using built-in fallback font3x5.bin", 0);
        error = 0;
    }
    if (error != 0) {
        report(RETRO_LOG_ERROR, "could not load system font3x5.bin", error);
        return false;
    }
    error = ENOENT;
    if (has_system_dir) {
        error = thumbulator_libretro_asset_path(system_dir, "font8x8.bin", font_path, sizeof(font_path));
        if (error == 0) error = thumbulator_libretro_read_large_font(font_path, large_font);
        if (error == ENOENT) {
            error = thumbulator_libretro_system_path(system_dir, "font8x8.bin", font_path, sizeof(font_path));
            if (error == 0) error = thumbulator_libretro_read_large_font(font_path, large_font);
        }
    }
    if (error == ENOENT) {
        thumbulator_libretro_builtin_large_font(large_font);
        report(RETRO_LOG_INFO, "using built-in fallback font8x8.bin", 0);
        error = 0;
    }
    if (error != 0) {
        report(RETRO_LOG_ERROR, "could not load system font8x8.bin", error);
        return false;
    }
    name = game->path != NULL && game->path[0] != '\0' ? game->path : "game.py";
    error = tetracheilostoma_game_files_load(name, &game_files);
    if (error != 0) {
        report(RETRO_LOG_ERROR, "could not read game companion files", error);
        return false;
    }
    error = stage_runtime_font("lib/font5x7.bin", font, sizeof(font));
    if (error == 0) error = stage_runtime_font("lib/font3x5.bin", small_font, sizeof(small_font));
    if (error == 0) error = stage_runtime_font("lib/font8x8.bin", large_font, sizeof(large_font));
    if (error != 0) {
        report(RETRO_LOG_ERROR, "could not stage runtime fonts", error);
        tetracheilostoma_game_files_free(&game_files);
        return false;
    }
    start = (tetracheilostoma_process_start){
        .name = name, .source = game->data, .source_length = game->size,
        .font = font, .font_length = sizeof(font), .files = game_files.items,
        .file_count = game_files.count
    };
    if (!tetracheilostoma_process_start_size(&start, &start_size)) {
        report(RETRO_LOG_ERROR, "invalid or oversized Python source", 0);
        tetracheilostoma_game_files_free(&game_files);
        return false;
    }
    name_length = strlen(name);
    name_copy = malloc(name_length + 1);
    source_copy = malloc(game->size);
    if (name_copy == NULL || source_copy == NULL) {
        report(RETRO_LOG_ERROR, "could not copy game", ENOMEM);
        retro_unload_game();
        return false;
    }
    memcpy(name_copy, name, name_length + 1);
    memcpy(source_copy, game->data, game->size);
    source_length = game->size;
    if (!start_session()) {
        retro_unload_game();
        return false;
    }
    palette = THUMBULATOR_PALETTE_DEFAULT;
    thumbulator_libretro_audio_filter_init(&audio_filter, CORE_RATE);
    if (!thumbulator_libretro_options_read(environment, &palette))
        report(RETRO_LOG_WARN, "unknown palette option", 0);
    if (!thumbulator_libretro_audio_filter_read(environment, &audio_filter_settings))
        report(RETRO_LOG_WARN, "unknown audio filter option", 0);
    thumbulator_libretro_audio_filter_configure(&audio_filter, audio_filter_settings);
    thumbulator_libretro_publish_controller_info(environment);
    thumbulator_libretro_publish_input_descriptors(environment);
    return true;
}

RETRO_API void retro_reset(void)
{
    if (session == NULL) return;
    discard_checkpoint_cache();
    if (!close_session() || !start_session()) request_shutdown(NULL, 0);
}

RETRO_API void retro_run(void)
{
    thumbulator_libretro_audio_status audio_status;
    bool options_updated = false;
    int error;
    discard_checkpoint_cache();
    if (runtime_failed) reap_shutdown_session();
    if (environment != NULL && environment(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &options_updated) && options_updated) {
        if (!thumbulator_libretro_options_read(environment, &palette))
            report(RETRO_LOG_WARN, "unknown palette option", 0);
        if (!thumbulator_libretro_audio_filter_read(environment, &audio_filter_settings))
            report(RETRO_LOG_WARN, "unknown audio filter option", 0);
        thumbulator_libretro_audio_filter_configure(&audio_filter, audio_filter_settings);
    }
    if (runtime_failed) {
        static const int16_t silence[CORE_AUDIO_FRAMES * 2] = { 0 };
        if (input_poll != NULL) input_poll();
        if (video_refresh != NULL)
            core_video_refresh(bridge.pixels, THUMBY_WIDTH, THUMBY_HEIGHT, THUMBY_WIDTH * sizeof(bridge.pixels[0]));
        if (audio_batch != NULL || audio_sample != NULL) (void)core_audio_output(silence, CORE_AUDIO_FRAMES);
        return;
    }
    if (session == NULL) return;
    if (video_refresh == NULL || (audio_batch == NULL && audio_sample == NULL) ||
        input_poll == NULL || input_state == NULL) {
        request_shutdown("frontend callbacks unavailable", 0);
        return;
    }
    bridge.clock_rate = tetracheilostoma_pacing_update(&pacing, environment, CORE_FPS);
    error = tetracheilostoma_libretro_process_bridge_step(&bridge, core_input_poll, core_input_state, core_video_refresh);
    if (error != 0) {
        request_shutdown("native worker communication failed", error);
        return;
    }
    if (!verify_replay_checkpoint()) {
        request_shutdown("replayed checkpoint framebuffer differs", 0);
        return;
    }
    if (bridge.has_result) {
        if (bridge.result != TETRACHEILOSTOMA_OK) request_shutdown("native game failed", 0);
        else {
            runtime_failed = true;
            update_fastforward(false);
            if (environment != NULL) environment(RETRO_ENVIRONMENT_SHUTDOWN, NULL);
        }
        return;
    }
    if (bridge.audio.count != 0) {
        audio_status = thumbulator_libretro_audio_flush(&bridge.audio, core_audio_output);
        if (audio_status == THUMBULATOR_LIBRETRO_AUDIO_BACKPRESSURE) {
            int16_t discarded[CORE_AUDIO_FRAMES * 2];
            if (!thumby_tone_render(&bridge.tone, discarded, CORE_AUDIO_FRAMES,
                                    sizeof(discarded) / sizeof(discarded[0]))) {
                request_shutdown("could not advance audio", 0);
                return;
            }
            tetracheilostoma_poly_render(&bridge.poly, discarded, CORE_AUDIO_FRAMES);
            if (!audio_backpressure) report(RETRO_LOG_WARN, "frontend audio is backpressured", 0);
            audio_backpressure = true;
            return;
        }
        if (audio_status != THUMBULATOR_LIBRETRO_AUDIO_OK) {
            request_shutdown("frontend audio callback failed", 0);
            return;
        }
    }
    audio_status = tetracheilostoma_libretro_process_bridge_audio(&bridge, core_audio_output, CORE_AUDIO_FRAMES);
    if (audio_status == THUMBULATOR_LIBRETRO_AUDIO_BACKPRESSURE) {
        if (!audio_backpressure) report(RETRO_LOG_WARN, "frontend audio is backpressured", 0);
        audio_backpressure = true;
    } else if (audio_status != THUMBULATOR_LIBRETRO_AUDIO_OK) {
        request_shutdown("frontend audio callback failed", 0);
    } else {
        audio_backpressure = false;
    }
}

static bool capture_checkpoint(void)
{
    const struct timespec delay = { 0, 1000000 };
    if (session == NULL || runtime_failed || checkpoint_cache != NULL) return false;
    tetracheilostoma_libretro_process_bridge_request_checkpoint(&bridge);
    for (unsigned i = 0; i < 10000; ++i) {
        tetracheilostoma_process_state state =
            tetracheilostoma_process_session_state(session);
        if (state == TETRACHEILOSTOMA_PROCESS_READY ||
            state == TETRACHEILOSTOMA_PROCESS_FRAME_READY) {
            tetracheilostoma_process_session_replay_set_hashes(
                session, tetracheilostoma_replay_hash(
                    bridge.pixels, sizeof(bridge.pixels)), audio_output_hash);
            if (!tetracheilostoma_process_session_checkpoint_capture(
                    session, &checkpoint_cache, &checkpoint_cache_length))
                return false;
            return true;
        }
        if (state == TETRACHEILOSTOMA_PROCESS_FAILED ||
            state == TETRACHEILOSTOMA_PROCESS_FINISHED) return false;
        if (tetracheilostoma_libretro_process_bridge_step(
                &bridge, core_input_poll, core_input_state, core_video_refresh) != 0)
            return false;
        nanosleep(&delay, NULL);
    }
    return false;
}

RETRO_API size_t retro_serialize_size(void)
{
    if (netpacket_peer_connected || !bridge.deterministic) return 0;
    if (checkpoint_cache == NULL) (void)capture_checkpoint();
    return checkpoint_cache_length;
}

RETRO_API bool retro_serialize(void *data, size_t len)
{
    if (checkpoint_cache == NULL && !capture_checkpoint()) return false;
    if (data == NULL || len != checkpoint_cache_length) return false;
    memcpy(data, checkpoint_cache, checkpoint_cache_length);
    return true;
}

RETRO_API bool retro_unserialize(const void *data, size_t len)
{
    const struct timespec delay = { 0, 1000000 };
    const uint8_t *serialized_replay, *serialized_storage;
    size_t serialized_replay_length, serialized_storage_length;
    tetracheilostoma_replay replay;
    bool valid;
    tetracheilostoma_replay_init(&replay, 0, 0);
    valid = data != NULL && len != 0 &&
            source_copy != NULL &&
            tetracheilostoma_checkpoint_read(data, len, &serialized_replay,
                                             &serialized_replay_length,
                                             &serialized_storage,
                                             &serialized_storage_length) &&
            tetracheilostoma_replay_read(serialized_replay,
                                         serialized_replay_length, &replay) &&
            replay.source_hash == tetracheilostoma_replay_hash(source_copy, source_length);
    tetracheilostoma_replay_destroy(&replay);
    if (!valid || netpacket_peer_connected || !close_session() || !start_session()) return false;
    discard_checkpoint_cache();
    tetracheilostoma_libretro_process_bridge_request_checkpoint(&bridge);
    for (unsigned i = 0; i < 10000; ++i) {
        tetracheilostoma_process_state state =
            tetracheilostoma_process_session_state(session);
        if (state == TETRACHEILOSTOMA_PROCESS_READY) {
            return tetracheilostoma_process_session_checkpoint_restore(
                session, data, len);
        }
        if (state == TETRACHEILOSTOMA_PROCESS_FAILED ||
            state == TETRACHEILOSTOMA_PROCESS_FINISHED ||
            tetracheilostoma_libretro_process_bridge_step(
                &bridge, core_input_poll, core_input_state, core_video_refresh) != 0)
            return false;
        nanosleep(&delay, NULL);
    }
    return false;
}
RETRO_API void retro_cheat_reset(void) {}
RETRO_API void retro_cheat_set(unsigned index, bool enabled, const char *code)
{
    (void)index; (void)enabled; (void)code;
    report(RETRO_LOG_WARN, "cheats are not supported", 0);
}
RETRO_API bool retro_load_game_special(unsigned type, const struct retro_game_info *info, size_t count)
{
    (void)type; (void)info; (void)count; return false;
}
RETRO_API unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }
RETRO_API void *retro_get_memory_data(unsigned id) { (void)id; return NULL; }
RETRO_API size_t retro_get_memory_size(unsigned id) { (void)id; return 0; }
