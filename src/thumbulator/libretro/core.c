// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "libretro.h"
#include "framebuffer.h"
#include "display_exposure.h"
#include "image_files.h"
#include "python_game.h"
#include "session.h"
#include "input.h"
#include "options.h"
#include "audio_filter.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
#include <time.h>
#endif

enum { CORE_FPS = 60, CORE_RATE = 48000, CORE_AUDIO_FRAMES = CORE_RATE / CORE_FPS,
       CORE_STEPS = 50000, CORE_PATH_SIZE = 4096 };

static retro_environment_t environment;
static retro_log_printf_t logger;
static retro_video_refresh_t video_refresh;
static retro_audio_sample_t audio_sample;
static retro_audio_sample_batch_t audio_batch;
static retro_input_poll_t input_poll;
static retro_input_state_t input_state;
static thumbulator_firmware_session *session;
static bool runtime_failed, joypad_connected;
static bool fastforward_warning;
static bool soft_reset_observed;
#ifdef THUMBULATOR_INPUT_TRACE
extern unsigned long long thumbulator_input_trace_frame;
#endif
static thumbulator_libretro_fastforward fastforward;
static thumbulator_palette palette;
static thumbulator_audio_model audio_model;
static thumbulator_execution_backend execution_backend;
static thumbulator_libretro_audio_filter audio_filter;
static thumbulator_audio_filter_settings audio_filter_settings;
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
static uint64_t performance_log_frame;
static uint64_t performance_retro_run_elapsed_ns(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    return (uint64_t)now.tv_sec * UINT64_C(1000000000) +
           (uint64_t)now.tv_nsec;
}
#endif

static uint64_t image_fingerprint(const uint8_t *data, size_t size)
{
    uint64_t value = UINT64_C(14695981039346656037);
    size_t i;
    for (i = 0; i < size; ++i) value = (value ^ data[i]) * UINT64_C(1099511628211);
    return value;
}

static bool is_pinned_editor_image(const thumbulator_firmware_session *candidate)
{
    return image_fingerprint(candidate->machine.chip.bootrom, RP2040_BOOTROM_SIZE) ==
               UINT64_C(0xa3b32ceea4a3c11d) &&
           image_fingerprint(candidate->flash, sizeof(candidate->flash)) == UINT64_C(0x3ea207def6e68d3b);
}

static bool is_python_content(const struct retro_game_info *game)
{
    const unsigned char *data = game->data;
    size_t length = game->path != NULL ? strlen(game->path) : 0;
    if (length >= 3)
        return game->path[length - 3] == '.' &&
               tolower((unsigned char)game->path[length - 2]) == 'p' &&
               tolower((unsigned char)game->path[length - 1]) == 'y';
    if (game->path != NULL && game->path[0] != '\0') return false;
    if (game->size >= 8 && memcmp(data, "UF2\x0a\x57\x51\x5d\x9e", 8) == 0) return false;
    return memchr(data, '\0', game->size) == NULL;
}

static void report(const char *message)
{
    struct retro_message notice = { message, CORE_FPS * 5 };
    if (logger != NULL) logger(RETRO_LOG_ERROR, "Thumbulator: %s\n", message);
    else fprintf(stderr, "Thumbulator: %s\n", message);
    if (environment != NULL) environment(RETRO_ENVIRONMENT_SET_MESSAGE, &notice);
}

static void report_preserved_companions(void)
{
    if (!session->companion_preserved || session->companion_warning_reported) return;
    if (logger != NULL)
        logger(RETRO_LOG_WARN, "Thumbulator: preserved game-modified, deleted or untracked companion files\n");
    else
        fprintf(stderr, "Thumbulator: preserved game-modified, deleted or untracked companion files\n");
    session->companion_warning_reported = true;
}

static void update_fastforward(bool held)
{
    if (thumbulator_libretro_fastforward_update(&fastforward, environment, held)) {
        fastforward_warning = false;
    } else if (!fastforward_warning) {
        if (logger != NULL) logger(RETRO_LOG_WARN, "Thumbulator: could not change frontend fast-forward\n");
        else fprintf(stderr, "Thumbulator: could not change frontend fast-forward\n");
        fastforward_warning = true;
    }
}

static void fail_runtime(const char *message)
{
    if (runtime_failed) return;
    runtime_failed = true;
    update_fastforward(false);
    report(message);
    if (environment != NULL) environment(RETRO_ENVIRONMENT_SHUTDOWN, NULL);
}

static void fail_display_snapshot(thumby_display_status status)
{
    char message[160];
    if (status == THUMBY_DISPLAY_UNSUPPORTED) {
        const ssd1306 *controller = &session->machine.display.controller;
        snprintf(message, sizeof(message),
                 "display snapshot unsupported (mux %u, offset %u, start %u, COM %02x, remap %u/%u)",
                 (unsigned)controller->multiplex, (unsigned)controller->display_offset,
                 (unsigned)controller->start_line, (unsigned)controller->com_pins,
                 (unsigned)controller->segment_remap, (unsigned)controller->com_remap);
    } else {
        snprintf(message, sizeof(message), "display snapshot failed (status %d)", status);
    }
    fail_runtime(message);
}

RETRO_API void retro_set_environment(retro_environment_t cb)
{
    environment = cb;
    thumbulator_libretro_options_register(cb);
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
    audio_model = THUMBULATOR_AUDIO_MODEL_LLE;
    execution_backend = THUMBULATOR_EXECUTION_JIT;
    thumbulator_libretro_audio_filter_init(&audio_filter, CORE_RATE);
    audio_filter_settings = (thumbulator_audio_filter_settings){ 0, 50 };
    thumbulator_libretro_audio_filter_configure(&audio_filter, audio_filter_settings);
    soft_reset_observed = false;
    if (environment != NULL && environment(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &callback))
        logger = callback.log;
    joypad_connected = true;
    fastforward = (thumbulator_libretro_fastforward){ 0 };
    fastforward_warning = false;
    thumbulator_libretro_publish_input_descriptors(environment);
}

RETRO_API void retro_deinit(void)
{
    retro_unload_game();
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
    if (info != NULL) {
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
        *info = (struct retro_system_info){ "Thumbulator (Diagnostic)",
#else
        *info = (struct retro_system_info){ "Thumbulator",
#endif
                                            THUMBULATOR_VERSION,
                                            "uf2|py", false, true };
    }
}

RETRO_API void retro_get_system_av_info(struct retro_system_av_info *info)
{
    if (info != NULL)
        *info = (struct retro_system_av_info){
            { THUMBY_WIDTH, THUMBY_HEIGHT, THUMBY_WIDTH, THUMBY_HEIGHT, (float)THUMBY_WIDTH / THUMBY_HEIGHT },
            { CORE_FPS, CORE_RATE }
        };
}

static int system_file_path(const char *system_dir, const char *name, bool canonical,
                            char *path, size_t capacity)
{
    int written;
    if (system_dir == NULL || name == NULL || path == NULL || capacity == 0) return EINVAL;
    written = canonical ? snprintf(path, capacity, "%s/thumby/%s", system_dir, name) :
                          snprintf(path, capacity, "%s/%s", system_dir, name);
    if (written < 0 || (size_t)written >= capacity) return ENAMETOOLONG;
    return 0;
}

RETRO_API bool retro_load_game(const struct retro_game_info *game)
{
    uint8_t bootrom[RP2040_BOOTROM_SIZE];
    char path[CORE_PATH_SIZE], message[CORE_PATH_SIZE + 128];
    const char *system_dir = NULL;
    enum retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
    struct retro_variable parent_option = { "thumbulator_use_parent", NULL };
    thumbulator_firmware_status status;
    const void *firmware;
    size_t firmware_size;
    uint8_t *firmware_file = NULL;
    bool python_content, use_parent = false;
    int error;
    if (environment == NULL || session != NULL || game == NULL || game->data == NULL || game->size == 0) {
        report("invalid firmware content or core state");
        return false;
    }
    python_content = is_python_content(game);
    if (!environment(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &system_dir) ||
        system_dir == NULL || system_dir[0] == '\0') {
        report("frontend did not provide a system directory");
        return false;
    }
    error = system_file_path(system_dir, "bootrom.bin", true, path, sizeof(path));
    if (error != 0) {
        report("boot ROM path is too long");
        return false;
    }
    error = thumbulator_read_bootrom(path, bootrom);
    if (error == ENOENT) {
        error = system_file_path(system_dir, "bootrom.bin", false, path, sizeof(path));
        if (error == 0) error = thumbulator_read_bootrom(path, bootrom);
    }
    if (error != 0) {
        snprintf(message, sizeof(message), "could not load boot ROM %s: %s", path, strerror(error));
        report(message);
        return false;
    }
    if (!environment(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format)) {
        report("frontend does not support XRGB8888");
        return false;
    }
    firmware = game->data;
    firmware_size = game->size;
    if (python_content) {
        error = system_file_path(system_dir, "ThumbyFirmware.uf2", true, path, sizeof(path));
        if (error != 0) {
            report("firmware path is too long");
            return false;
        }
        firmware_file = malloc(RP2040_FLASH_SIZE * 2);
        if (firmware_file == NULL) {
            report("could not allocate firmware buffer");
            return false;
        }
        error = thumbulator_read_uf2(path, firmware_file);
        if (error == ENOENT) {
            error = system_file_path(system_dir, "ThumbyFirmware.uf2", false, path, sizeof(path));
            if (error == 0) error = thumbulator_read_uf2(path, firmware_file);
        }
        if (error != 0) {
            snprintf(message, sizeof(message), "could not load firmware %s: %s", path, strerror(error));
            free(firmware_file);
            report(message);
            return false;
        }
        firmware = firmware_file;
        firmware_size = RP2040_FLASH_SIZE * 2;
    }
    status = thumbulator_firmware_create(bootrom, sizeof(bootrom), firmware, firmware_size, &session);
    free(firmware_file);
    if (status != THUMBULATOR_FIRMWARE_OK) {
        snprintf(message, sizeof(message), "could not initialize firmware (status %d)", status);
        report(message);
        return false;
    }
    {
        unsigned slice_index;
        for (slice_index = 0; slice_index < CORE_AUDIO_FRAMES; ++slice_index) {
            session->audio_slices[slice_index] =
                (uint16_t)((slice_index + 1u) * CORE_STEPS / CORE_AUDIO_FRAMES -
                           slice_index * CORE_STEPS / CORE_AUDIO_FRAMES);
        }
    }
    session->storage_persistent = is_pinned_editor_image(session);
    if (python_content && !session->storage_persistent) {
        thumbulator_firmware_destroy(session);
        session = NULL;
        report("Python content requires the pinned Code Editor ROM and firmware");
        return false;
    }
    if (session->storage_persistent &&
        thumby_machine_configure_pinned_editor(&session->machine) != THUMBY_MACHINE_OK) {
        thumbulator_firmware_destroy(session);
        session = NULL;
        report("could not configure pinned editor compatibility");
        return false;
    }
    soft_reset_observed = false;
    if (python_content) {
        if (environment(RETRO_ENVIRONMENT_GET_VARIABLE, &parent_option) && parent_option.value != NULL) {
            if (strcmp(parent_option.value, "Enabled") == 0) use_parent = true;
            else if (strcmp(parent_option.value, "Disabled") != 0) {
                thumbulator_firmware_destroy(session);
                session = NULL;
                report("invalid Python content directory option");
                return false;
            }
        }
        if (!thumbulator_firmware_set_game_path(session, game->path, use_parent)) {
            if (logger != NULL) logger(RETRO_LOG_WARN, "Thumbulator: using generic game path for unsafe content name\n");
            else fprintf(stderr, "Thumbulator: using generic game path for unsafe content name\n");
        }
#if !defined(__unix__) && !defined(__APPLE__)
        if (session->python_host_dir[0] != '\0') {
            if (logger != NULL) logger(RETRO_LOG_WARN, "Thumbulator: companion files are unavailable on this platform\n");
            else fprintf(stderr, "Thumbulator: companion files are unavailable on this platform\n");
            session->python_host_dir[0] = '\0';
        }
#endif
        error = thumbulator_firmware_stage_game(session, game->data, game->size);
        if (error != 0) {
            thumbulator_firmware_destroy(session);
            session = NULL;
            snprintf(message, sizeof(message), "could not stage Python game (filesystem status %d)", error);
            report(message);
            return false;
        }
        report_preserved_companions();
        session->python_source = malloc(game->size);
        if (session->python_source == NULL) {
            thumbulator_firmware_destroy(session);
            session = NULL;
            report("could not retain Python game source");
            return false;
        }
        memcpy(session->python_source, game->data, game->size);
        session->python_source_size = game->size;
        session->python_restage_pending = true;
    }
    runtime_failed = false;
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
    performance_log_frame = 0;
#endif
    palette = THUMBULATOR_PALETTE_DEFAULT;
    audio_model = THUMBULATOR_AUDIO_MODEL_LLE;
    thumbulator_libretro_audio_filter_init(&audio_filter, CORE_RATE);
    if (!thumbulator_libretro_options_read(environment, &palette)) {
        if (logger != NULL) logger(RETRO_LOG_WARN, "Thumbulator: unknown palette option\n");
        else fprintf(stderr, "Thumbulator: unknown palette option\n");
    }
    if (!thumbulator_libretro_audio_model_read(environment, &audio_model)) {
        if (logger != NULL) logger(RETRO_LOG_WARN, "Thumbulator: unknown audio model option\n");
        else fprintf(stderr, "Thumbulator: unknown audio model option\n");
    }
    if (!thumbulator_libretro_execution_backend_read(environment, &execution_backend)) {
        if (logger != NULL) logger(RETRO_LOG_WARN, "Thumbulator: unknown CPU backend option\n");
        else fprintf(stderr, "Thumbulator: unknown CPU backend option\n");
        execution_backend = THUMBULATOR_EXECUTION_INTERPRETER;
    }
    if (rp2040_set_jit_enabled(&session->machine.chip,
                               execution_backend == THUMBULATOR_EXECUTION_JIT) != RP2040_OK) {
        execution_backend = THUMBULATOR_EXECUTION_INTERPRETER;
        if (logger != NULL) logger(RETRO_LOG_WARN, "Thumbulator: JIT backend unavailable on this host\n");
        else fprintf(stderr, "Thumbulator: JIT backend unavailable on this host\n");
    }
    if (!thumbulator_libretro_audio_filter_read(environment, &audio_filter_settings)) {
        if (logger != NULL) logger(RETRO_LOG_WARN, "Thumbulator: unknown audio filter option\n");
        else fprintf(stderr, "Thumbulator: unknown audio filter option\n");
    }
    thumbulator_libretro_audio_filter_configure(&audio_filter, audio_filter_settings);
    thumbulator_libretro_publish_controller_info(environment);
    thumbulator_libretro_publish_input_descriptors(environment);
    return true;
}

RETRO_API void retro_set_controller_port_device(unsigned port, unsigned device)
{
    if (port != 0) return;
    joypad_connected = (device & RETRO_DEVICE_MASK) == RETRO_DEVICE_JOYPAD;
    if (!joypad_connected) update_fastforward(false);
    thumbulator_libretro_publish_input_descriptors(environment);
}
RETRO_API void retro_reset(void)
{
    thumby_machine *machine;
    if (session == NULL) return;
    machine = &session->machine;
    rp2040_jit_destroy(&machine->chip);
    if (thumby_machine_init(machine, machine->chip.bootrom, sizeof(machine->chip.bootrom),
                            session->flash, sizeof(session->flash)) != THUMBY_MACHINE_OK ||
        rp2040_set_flash_writable(&machine->chip, session->flash,
                                 sizeof(session->flash)) != RP2040_OK ||
        (session->storage_persistent &&
         thumby_machine_configure_pinned_editor(machine) != THUMBY_MACHINE_OK)) {
        fail_runtime("could not reset firmware machine");
        return;
    }
    if (rp2040_set_jit_enabled(&machine->chip,
                              execution_backend == THUMBULATOR_EXECUTION_JIT) != RP2040_OK) {
        fail_runtime("could not restore CPU backend after reset");
        return;
    }
    runtime_failed = false;
    session->display_wait_reported = false;
    session->display_exposure_active = false;
    thumbulator_exposure_history_reset(&session->exposure_history);
    session->audio_backpressure = false;
    session->audio = (thumbulator_firmware_audio){ 0 };
    session->scheduler_time = (thumby_machine_time){ 0 };
    memset(session->pixels, 0, sizeof(session->pixels));
}

RETRO_API void retro_run(void)
{
    thumbulator_display_exposure exposure;
    int16_t samples[CORE_AUDIO_FRAMES * 2];
    thumby_framebuffer frame;
    thumby_display_status display_status;
    thumby_machine_status status;
    uint32_t buttons = 0;
    size_t i;
    bool exposure_started = false, exposure_unknown = false, saw_short = false;
    bool options_updated = false;
    char message[160];
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
    uint64_t retro_run_started = performance_retro_run_elapsed_ns();
#endif
    if (session == NULL || runtime_failed) return;
#ifdef THUMBULATOR_INPUT_TRACE
    ++thumbulator_input_trace_frame;
#endif
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
    ++session->machine.performance.retro_run_frames;
#endif
    if (!soft_reset_observed && session->machine.chip.peripherals.watchdog_scratch[0] != 0) {
        soft_reset_observed = true;
        if (logger != NULL)
            logger(RETRO_LOG_WARN, "Thumbulator: firmware requested a soft reset\n");
        else
            fprintf(stderr, "Thumbulator: firmware requested a soft reset\n");
    }
    if (environment != NULL && environment(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &options_updated) && options_updated) {
        if (!thumbulator_libretro_options_read(environment, &palette)) {
            if (logger != NULL) logger(RETRO_LOG_WARN, "Thumbulator: unknown palette option\n");
            else fprintf(stderr, "Thumbulator: unknown palette option\n");
        }
        if (!thumbulator_libretro_audio_filter_read(environment, &audio_filter_settings)) {
            if (logger != NULL) logger(RETRO_LOG_WARN, "Thumbulator: unknown audio filter option\n");
            else fprintf(stderr, "Thumbulator: unknown audio filter option\n");
        }
        if (!thumbulator_libretro_execution_backend_read(environment, &execution_backend)) {
            if (logger != NULL) logger(RETRO_LOG_WARN, "Thumbulator: unknown CPU backend option\n");
            else fprintf(stderr, "Thumbulator: unknown CPU backend option\n");
            execution_backend = THUMBULATOR_EXECUTION_INTERPRETER;
        }
        if (rp2040_set_jit_enabled(&session->machine.chip,
                                  execution_backend == THUMBULATOR_EXECUTION_JIT) != RP2040_OK) {
            execution_backend = THUMBULATOR_EXECUTION_INTERPRETER;
            rp2040_set_jit_enabled(&session->machine.chip, false);
            if (logger != NULL) logger(RETRO_LOG_WARN, "Thumbulator: JIT backend unavailable on this host\n");
            else fprintf(stderr, "Thumbulator: JIT backend unavailable on this host\n");
        }
        thumbulator_libretro_audio_filter_configure(&audio_filter, audio_filter_settings);
    }
    if (session->python_restage_pending) {
        int error = thumbulator_firmware_restage_game(session, session->python_source,
                                                     session->python_source_size);
        if (error != 0) {
            char message[128];
            snprintf(message, sizeof(message), "could not restore Python game filesystem (status %d)", error);
            fail_runtime(message);
            return;
        }
        report_preserved_companions();
        session->python_restage_pending = false;
    }
    if (video_refresh == NULL || (audio_batch == NULL && audio_sample == NULL) ||
        input_poll == NULL || input_state == NULL) {
        fail_runtime("frontend video, audio or input callback is unavailable");
        return;
    }
    input_poll();
    update_fastforward(joypad_connected &&
                       input_state(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R2) != 0);
    if ((joypad_connected && !thumbulator_libretro_buttons(input_state, &buttons)) ||
        thumby_machine_set_buttons(&session->machine, buttons, 0) != THUMBY_MACHINE_OK) {
        fail_runtime("could not update board inputs");
        return;
    }
#ifdef THUMBULATOR_INPUT_TRACE
    {
        static uint32_t previous_buttons = UINT32_MAX;
        if (buttons != previous_buttons) {
            fprintf(stderr, "INPUT_TRACE host frame=%llu timer=%llu buttons=%02x sys_hz=%llu pll=%x/%x/%x ctrl=%x div=%x\n",
                    thumbulator_input_trace_frame,
                    (unsigned long long)session->machine.chip.peripherals.timer_time, buttons,
                    (unsigned long long)rp2040_clock_frequency_hz(&session->machine.chip, RP2040_CLOCK_SYS),
                    session->machine.chip.peripherals.pll[RP2040_PLL_SYS].cs,
                    session->machine.chip.peripherals.pll[RP2040_PLL_SYS].fbdiv,
                    session->machine.chip.peripherals.pll[RP2040_PLL_SYS].prim,
                    session->machine.chip.peripherals.clock_ctrl[RP2040_CLOCK_SYS],
                    session->machine.chip.peripherals.clock_div[RP2040_CLOCK_SYS]);
            previous_buttons = buttons;
        }
    }
#endif
    for (i = 0; i < CORE_AUDIO_FRAMES; ++i) {
        size_t slice = session->audio_slices[i];
        uint64_t sample_cycles;
        status = thumbulator_firmware_advance_audio_sample(
            session, THUMBULATOR_SCHEDULER_LEGACY_STEPS, (uint16_t)slice, 0,
            &sample_cycles);
        if (status != THUMBY_MACHINE_OK) {
            if (status == THUMBY_MACHINE_CPU_ERROR) {
                if (session->machine.chip.fault_address == RP2040_CLOCKS_BASE + 0x38 ||
                    session->machine.chip.fault_address == RP2040_CLOCKS_BASE + 0x44) {
                    rp2040_clock clock = session->machine.chip.fault_address == RP2040_CLOCKS_BASE + 0x38 ?
                                         RP2040_CLOCK_REF : RP2040_CLOCK_SYS;
                    snprintf(message, sizeof(message),
                             "machine stopped (status %d, core %u, CPU %d, PC %08x, address %08x, ctrl %08x, selected %08x, configured %u)",
                             status, session->machine.fault_core, session->machine.cpu_status,
                             session->machine.fault_core == 0 ? session->machine.chip.cpu.registers[15] :
                                                                session->machine.chip.core1.registers[15],
                             session->machine.chip.fault_address,
                             session->machine.chip.peripherals.clock_ctrl[clock],
                             session->machine.chip.peripherals.clock_selected[clock],
                             session->machine.chip.peripherals.clock_selected_configured[clock]);
                } else {
                    snprintf(message, sizeof(message), "machine stopped (status %d, core %u, CPU %d, PC %08x, address %08x)",
                             status, session->machine.fault_core, session->machine.cpu_status,
                             session->machine.fault_core == 0 ? session->machine.chip.cpu.registers[15] :
                                                                session->machine.chip.core1.registers[15],
                             session->machine.chip.fault_address);
                }
            } else if (status == THUMBY_MACHINE_DISPLAY_ERROR) {
                if (session->machine.display_status == THUMBY_DISPLAY_SPI_ERROR)
                    snprintf(message, sizeof(message), "machine stopped (status %d, display %d, SPI %d)",
                             status, session->machine.display_status, session->machine.display.spi_status);
                else
                    snprintf(message, sizeof(message), "machine stopped (status %d, display %d)",
                             status, session->machine.display_status);
            } else if (status == THUMBY_MACHINE_CLOCK_ERROR) {
                snprintf(message, sizeof(message), "machine stopped (status %d, clock %d)",
                         status, session->machine.clock_status);
            } else {
                snprintf(message, sizeof(message), "machine stopped (status %d)", status);
            }
            fail_runtime(message);
            return;
        }
        if (audio_model == THUMBULATOR_AUDIO_MODEL_LLE) {
            samples[2 * i] = thumbulator_firmware_audio_sample(
                &session->audio, &session->machine.chip);
            samples[2 * i + 1] = samples[2 * i];
        } else if ((i & 63u) == 0) {
            size_t frames = CORE_AUDIO_FRAMES - i;
            if (frames > 64) frames = 64;
            thumbulator_firmware_audio_fill_hle(
                &session->audio, &session->machine.chip, samples + 2 * i, frames);
        }
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
        ++session->machine.performance.audio_samples;
        if (samples[2 * i] != 0)
            ++session->machine.performance.audio_active_samples;
#endif
        if (session->machine.display.short_multiplex_seen) {
            session->machine.display.short_multiplex_seen = false;
            session->display_exposure_active = true;
            saw_short = true;
        }
        if (session->display_exposure_active) {
            if (!exposure_started) {
                thumbulator_display_exposure_reset(&exposure);
                exposure_started = true;
            }
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
            ++session->machine.performance.display_exposure_samples;
#endif
            display_status = thumby_display_snapshot(&session->machine.display, &frame);
            if (display_status == THUMBY_DISPLAY_INPUT_UNAVAILABLE) {
                exposure_unknown = true;
            } else if (display_status != THUMBY_DISPLAY_OK) {
                fail_display_snapshot(display_status);
                return;
            } else if (!thumbulator_display_exposure_add(&exposure, &frame,
                                                         session->machine.display.controller.contrast,
                                                         (uint32_t)slice)) {
                fail_runtime("could not accumulate display exposure");
                return;
            }
        }
    }
    display_status = thumby_display_snapshot(&session->machine.display, &frame);
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
    ++session->machine.performance.display_snapshots;
#endif
    if (display_status == THUMBY_DISPLAY_OK && exposure_unknown)
        display_status = THUMBY_DISPLAY_INPUT_UNAVAILABLE;
    if (display_status == THUMBY_DISPLAY_INPUT_UNAVAILABLE) {
        if (!session->display_wait_reported) {
            if (logger != NULL)
                logger(RETRO_LOG_WARN, "Thumbulator: display RAM is unknown; using the last known frame or black\n");
            else
                fprintf(stderr, "Thumbulator: display RAM is unknown; using the last known frame or black\n");
            session->display_wait_reported = true;
        }
    } else if (display_status == THUMBY_DISPLAY_UNSUPPORTED) {
        fail_display_snapshot(display_status);
        return;
    } else if (display_status != THUMBY_DISPLAY_OK) {
        fail_display_snapshot(display_status);
        return;
    } else if (exposure_started ?
               !thumbulator_display_exposure_render(&exposure, session->pixels, THUMBY_WIDTH * THUMBY_HEIGHT) :
               !thumby_framebuffer_xrgb8888(&frame, session->pixels, THUMBY_WIDTH, THUMBY_WIDTH * THUMBY_HEIGHT)) {
        fail_runtime("could not render display snapshot");
        return;
    }
    if (display_status == THUMBY_DISPLAY_OK && exposure_started)
        thumbulator_exposure_history_filter(&session->exposure_history, session->pixels);
    else if (!exposure_started)
        thumbulator_exposure_history_reset(&session->exposure_history);
    if (session->display_exposure_active && !saw_short &&
        session->machine.display.controller.display_on &&
        session->machine.display.controller.multiplex == THUMBY_HEIGHT - 1 &&
        session->machine.display.controller.display_offset == 0 &&
        session->machine.display.controller.start_line == 0)
        session->display_exposure_active = false;
    if (palette == THUMBULATOR_PALETTE_DEFAULT) {
        video_refresh(session->pixels, THUMBY_WIDTH, THUMBY_HEIGHT, THUMBY_WIDTH * sizeof(session->pixels[0]));
    } else {
        static uint32_t colored[THUMBY_WIDTH * THUMBY_HEIGHT];
        thumbulator_libretro_palette_convert(palette, session->pixels, colored,
                                             THUMBY_WIDTH * THUMBY_HEIGHT, 127);
        video_refresh(colored, THUMBY_WIDTH, THUMBY_HEIGHT, THUMBY_WIDTH * sizeof(colored[0]));
    }
    {
        int16_t filtered[CORE_AUDIO_FRAMES * 2];
        thumbulator_libretro_audio_filter_process(&audio_filter, samples, filtered, CORE_AUDIO_FRAMES);
        if (audio_batch != NULL) {
            size_t written = audio_batch(filtered, CORE_AUDIO_FRAMES);
            if (written > CORE_AUDIO_FRAMES) {
                fail_runtime("frontend audio callback returned an invalid frame count");
            } else if (written < CORE_AUDIO_FRAMES) {
                if (!session->audio_backpressure) {
                    if (logger != NULL) logger(RETRO_LOG_WARN, "Thumbulator: frontend audio is backpressured; samples dropped\n");
                    else fprintf(stderr, "Thumbulator: frontend audio is backpressured; samples dropped\n");
                }
                session->audio_backpressure = true;
            } else {
                session->audio_backpressure = false;
            }
        } else {
            for (i = 0; i < CORE_AUDIO_FRAMES; ++i) audio_sample(filtered[2 * i], filtered[2 * i + 1]);
        }
    }
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
    {
        uint64_t elapsed = performance_retro_run_elapsed_ns();
        if (elapsed >= retro_run_started) {
            elapsed -= retro_run_started;
            session->machine.performance.retro_run_elapsed_ns += elapsed;
            if (elapsed > session->machine.performance.retro_run_max_ns)
                session->machine.performance.retro_run_max_ns = elapsed;
        }
    }
#endif
#ifdef THUMBULATOR_PERFORMANCE_DIAGNOSTICS
    ++performance_log_frame;
    if ((performance_log_frame % 60u) == 0u) {
        thumby_machine_performance performance =
            thumby_machine_get_performance(&session->machine);
        if (logger != NULL) {
            logger(RETRO_LOG_INFO,
                   "Thumbulator: performance cpu=%llu branch=%llu memory=%llu arithmetic=%llu "
                   "shift=%llu logic=%llu special=%llu unknown=%llu waiting=%llu "
                   "clock=%llu ssi=%llu divider=%llu pwm=%llu timer=%llu dma=%llu "
                   "display_poll=%llu display_idle=%llu display_snapshot=%llu "
                   "display_exposure=%llu audio=%llu audio_active=%llu pwm_sample=%llu "
                   "retro_run_elapsed_ns=%llu retro_run_max_ns=%llu\n",
                   (unsigned long long)performance.cpu_instructions,
                   (unsigned long long)performance.opcode_branch,
                   (unsigned long long)performance.opcode_memory,
                   (unsigned long long)performance.opcode_arithmetic,
                   (unsigned long long)performance.opcode_shift,
                   (unsigned long long)performance.opcode_logic,
                   (unsigned long long)performance.opcode_special,
                   (unsigned long long)performance.opcode_unknown,
                   (unsigned long long)performance.waiting_steps,
                   (unsigned long long)performance.clock_advances,
                   (unsigned long long)performance.ssi_advances,
                   (unsigned long long)performance.divider_advances,
                   (unsigned long long)performance.pwm_advances,
                   (unsigned long long)performance.timer_advances,
                   (unsigned long long)performance.dma_advances,
                   (unsigned long long)performance.display_polls,
                   (unsigned long long)performance.display_poll_idle,
                   (unsigned long long)performance.display_snapshots,
                   (unsigned long long)performance.display_exposure_samples,
                   (unsigned long long)performance.audio_samples,
                   (unsigned long long)performance.audio_active_samples,
                   (unsigned long long)performance.pwm_samples,
                   (unsigned long long)performance.retro_run_elapsed_ns,
                   (unsigned long long)performance.retro_run_max_ns);
        }
    }
#endif
}

RETRO_API void retro_unload_game(void)
{
    update_fastforward(false);
    thumbulator_firmware_destroy(session);
    session = NULL;
    runtime_failed = false;
}
enum {
    THUMBULATOR_SAVE_EXTRA_V1_SIZE = 64,
    THUMBULATOR_SAVE_EXTRA_SIZE = 80,
    THUMBULATOR_SAVE_EXTRA_VERSION = 2
};

static const uint8_t thumbulator_save_extra_magic[8] = {
    'T', 'H', 'U', 'M', 'S', 'V', '1', '\0'
};

static uint32_t thumbulator_save_checksum(const uint8_t *data, size_t size)
{
    uint32_t value = UINT32_C(2166136261);
    size_t i;
    for (i = 0; i < size; ++i)
        value = (value ^ data[i]) * UINT32_C(16777619);
    return value;
}

static void thumbulator_save_put_u32(uint8_t *data, uint32_t value)
{
    data[0] = (uint8_t)value;
    data[1] = (uint8_t)(value >> 8);
    data[2] = (uint8_t)(value >> 16);
    data[3] = (uint8_t)(value >> 24);
}

static uint32_t thumbulator_save_get_u32(const uint8_t *data)
{
    return (uint32_t)data[0] |
           ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) |
           ((uint32_t)data[3] << 24);
}

static void thumbulator_save_put_u64(uint8_t *data, uint64_t value)
{
    thumbulator_save_put_u32(data, (uint32_t)value);
    thumbulator_save_put_u32(data + 4, (uint32_t)(value >> 32));
}

static uint64_t thumbulator_save_get_u64(const uint8_t *data)
{
    return (uint64_t)thumbulator_save_get_u32(data) |
           ((uint64_t)thumbulator_save_get_u32(data + 4) << 32);
}

RETRO_API size_t retro_serialize_size(void)
{
    size_t machine_size;
    if (session == NULL) return 0;
    machine_size = thumby_machine_save_size(&session->machine);
    return machine_size == 0 ? 0 : machine_size + THUMBULATOR_SAVE_EXTRA_SIZE;
}
RETRO_API bool retro_serialize(void *data, size_t size)
{
    size_t machine_size;
    uint8_t *extra;
    if (session == NULL || data == NULL) return false;
    machine_size = thumby_machine_save_size(&session->machine);
    if (machine_size == 0 || size != machine_size + THUMBULATOR_SAVE_EXTRA_SIZE) return false;
    if (thumby_machine_save(&session->machine, data, machine_size) != THUMBY_MACHINE_OK)
        return false;

    extra = (uint8_t *)data + machine_size;
    memset(extra, 0, THUMBULATOR_SAVE_EXTRA_SIZE);
    memcpy(extra, thumbulator_save_extra_magic, sizeof(thumbulator_save_extra_magic));
    thumbulator_save_put_u32(extra + 8, THUMBULATOR_SAVE_EXTRA_VERSION);
    thumbulator_save_put_u32(extra + 12, THUMBULATOR_SAVE_EXTRA_SIZE);
    thumbulator_save_put_u32(extra + 16, session->audio.phase);
    thumbulator_save_put_u32(extra + 20, session->display_wait_reported ? 1u : 0u);
    thumbulator_save_put_u32(extra + 24, session->display_exposure_active ? 1u : 0u);
    thumbulator_save_put_u32(extra + 28, session->audio_backpressure ? 1u : 0u);
    thumbulator_save_put_u32(extra + 32, session->python_restage_pending ? 1u : 0u);
    thumbulator_save_put_u32(extra + 36, session->storage_persistent ? 1u : 0u);
    thumbulator_save_put_u32(extra + 40, session->companion_preserved ? 1u : 0u);
    thumbulator_save_put_u32(extra + 44, session->companion_warning_reported ? 1u : 0u);
    thumbulator_save_put_u32(extra + 48, soft_reset_observed ? 1u : 0u);
    thumbulator_save_put_u32(extra + 52, session->scheduler_time.fractional.fraction);
    thumbulator_save_put_u64(extra + 56, session->scheduler_time.ahead_microseconds);
    extra[64] = session->scheduler_time.core_stall[0];
    extra[65] = session->scheduler_time.core_stall[1];
    thumbulator_save_put_u32(extra + 68, session->scheduler_time.audio_sample_phase);
    thumbulator_save_put_u32(extra + 72, thumbulator_save_checksum(extra, 72));
    return true;
}
RETRO_API bool retro_unserialize(const void *data, size_t size)
{
    size_t machine_size;
    const uint8_t *extra;
    thumby_machine_status machine_status;
    bool extra_flags[9];
    uint32_t extra_version, extra_size, extra_checksum;
    bool old_state;
    if (session == NULL || data == NULL) return false;
    machine_size = thumby_machine_save_size(&session->machine);
    if (machine_size == 0 ||
        (size != machine_size + THUMBULATOR_SAVE_EXTRA_V1_SIZE &&
         size != machine_size + THUMBULATOR_SAVE_EXTRA_SIZE))
        return false;
    extra = (const uint8_t *)data + machine_size;
    extra_version = thumbulator_save_get_u32(extra + 8);
    extra_size = thumbulator_save_get_u32(extra + 12);
    old_state = extra_version == 1 && extra_size == THUMBULATOR_SAVE_EXTRA_V1_SIZE &&
                size == machine_size + THUMBULATOR_SAVE_EXTRA_V1_SIZE;
    if (memcmp(extra, thumbulator_save_extra_magic, sizeof(thumbulator_save_extra_magic)) != 0 ||
        (!old_state && (extra_version != THUMBULATOR_SAVE_EXTRA_VERSION ||
                        extra_size != THUMBULATOR_SAVE_EXTRA_SIZE ||
                        size != machine_size + THUMBULATOR_SAVE_EXTRA_SIZE)))
        return false;
    extra_checksum = thumbulator_save_get_u32(extra + (old_state ? 56 : 72));
    if (thumbulator_save_checksum(extra, old_state ? 56 : 72) != extra_checksum)
        return false;
    if (!old_state && (extra[66] != 0 || extra[67] != 0 ||
                       thumbulator_save_get_u32(extra + 68) >= 48000u))
        return false;
    extra_flags[0] = thumbulator_save_get_u32(extra + 20) != 0;
    extra_flags[1] = thumbulator_save_get_u32(extra + 24) != 0;
    extra_flags[2] = thumbulator_save_get_u32(extra + 28) != 0;
    extra_flags[3] = thumbulator_save_get_u32(extra + 32) != 0;
    extra_flags[4] = thumbulator_save_get_u32(extra + 36) != 0;
    extra_flags[5] = thumbulator_save_get_u32(extra + 40) != 0;
    extra_flags[6] = thumbulator_save_get_u32(extra + 44) != 0;
    extra_flags[7] = thumbulator_save_get_u32(extra + 48) != 0;
    extra_flags[8] = false;

    machine_status = thumby_machine_load(&session->machine, data, machine_size);
    if (machine_status != THUMBY_MACHINE_OK) return false;
    if (old_state) {
        session->scheduler_time = (thumby_machine_time){ 0 };
    } else {
        session->scheduler_time.fractional.fraction = thumbulator_save_get_u32(extra + 52);
        session->scheduler_time.ahead_microseconds = thumbulator_save_get_u64(extra + 56);
        session->scheduler_time.core_stall[0] = extra[64];
        session->scheduler_time.core_stall[1] = extra[65];
        session->scheduler_time.audio_sample_phase = thumbulator_save_get_u32(extra + 68);
    }
    session->audio.phase = thumbulator_save_get_u32(extra + 16);
    session->audio.cache_valid = false;
    session->display_wait_reported = extra_flags[0];
    session->display_exposure_active = extra_flags[1];
    thumbulator_exposure_history_reset(&session->exposure_history);
    session->audio_backpressure = extra_flags[2];
    session->python_restage_pending = extra_flags[3];
    session->storage_persistent = extra_flags[4];
    session->companion_preserved = extra_flags[5];
    session->companion_warning_reported = extra_flags[6];
    soft_reset_observed = extra_flags[7];
    runtime_failed = false;
    return true;
}
RETRO_API void retro_cheat_reset(void) {}
RETRO_API void retro_cheat_set(unsigned index, bool enabled, const char *code)
{
    (void)index; (void)enabled; (void)code;
}
RETRO_API bool retro_load_game_special(unsigned type, const struct retro_game_info *info, size_t count)
{
    (void)type; (void)info; (void)count; return false;
}
RETRO_API unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }
RETRO_API void *retro_get_memory_data(unsigned id)
{
    return session != NULL && session->storage_persistent && id == RETRO_MEMORY_SAVE_RAM ?
           session->flash + THUMBULATOR_STORAGE_OFFSET : NULL;
}
RETRO_API size_t retro_get_memory_size(unsigned id)
{
    return retro_get_memory_data(id) != NULL ? RP2040_FLASH_SIZE - THUMBULATOR_STORAGE_OFFSET : 0;
}
