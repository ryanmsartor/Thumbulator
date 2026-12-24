// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "libretro.h"
#include "framebuffer.h"
#include "firmware_files.h"
#include "firmware_session.h"
#include "input.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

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
static bool runtime_failed, joypad_connected, approximate_boot;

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

static rp2040_status editor_slot_read(void *context, uint32_t address, uint32_t *value)
{
    (void)context;
    if (address != RP2040_CLOCKS_BASE + 0x4c) return RP2040_UNMAPPED_READ;
    *value = 0;
    return RP2040_OK;
}

static rp2040_status editor_slot_write(void *context, uint32_t address, uint32_t value)
{
    (void)context;
    if (address == RP2040_CLOCKS_BASE + 0x4c ||
        (address == RP2040_USBCTRL_REGS_BASE + 0x88 && value == 0))
        return RP2040_OK;
    return RP2040_UNMAPPED_WRITE;
}

static void report(const char *message)
{
    struct retro_message notice = { message, CORE_FPS * 5 };
    if (logger != NULL) logger(RETRO_LOG_ERROR, "Thumbulator: %s\n", message);
    else fprintf(stderr, "Thumbulator: %s\n", message);
    if (environment != NULL) environment(RETRO_ENVIRONMENT_SET_MESSAGE, &notice);
}

static void fail_runtime(const char *message)
{
    if (runtime_failed) return;
    runtime_failed = true;
    report(message);
    if (environment != NULL) environment(RETRO_ENVIRONMENT_SHUTDOWN, NULL);
}

RETRO_API void retro_set_environment(retro_environment_t cb)
{
    static struct retro_variable variables[] = {
        { "thumbulator_approximate_boot", "Experimental boot inputs; Disabled|Enabled" },
        { NULL, NULL }
    };
    environment = cb;
    if (environment != NULL) environment(RETRO_ENVIRONMENT_SET_VARIABLES, variables);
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
    if (environment != NULL && environment(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &callback))
        logger = callback.log;
    joypad_connected = true;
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
    if (info != NULL)
        *info = (struct retro_system_info){ "Thumbulator (Experimental)", "0.1", "uf2", false, true };
}

RETRO_API void retro_get_system_av_info(struct retro_system_av_info *info)
{
    if (info != NULL)
        *info = (struct retro_system_av_info){
            { THUMBY_WIDTH, THUMBY_HEIGHT, THUMBY_WIDTH, THUMBY_HEIGHT, (float)THUMBY_WIDTH / THUMBY_HEIGHT },
            { CORE_FPS, CORE_RATE }
        };
}

static bool configure_boot_inputs(thumby_machine *machine)
{
    static const uint8_t test_id[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
    return !approximate_boot ||
           (rp2040_set_flash_status2(&machine->chip, 2) == RP2040_OK &&
            rp2040_set_qspi_inputs(&machine->chip, 0x3e) == RP2040_OK &&
            rp2040_set_flash_unique_id(&machine->chip, test_id) == RP2040_OK &&
            rp2040_set_usb_disconnected(&machine->chip, true) == RP2040_OK &&
            rp2040_set_reserved_handlers(&machine->chip, editor_slot_read, editor_slot_write, NULL) == RP2040_OK &&
            thumby_display_set_experimental_ssd1315_iref(&machine->display, true) == THUMBY_DISPLAY_OK &&
            thumby_machine_set_experimental_dma(machine, true) == THUMBY_MACHINE_OK);
}

static bool resolve_boot_input(thumby_machine *machine)
{
    uint32_t address = machine->chip.fault_address;
    rp2040_clock clock;
    uint32_t source;
    if (address == RP2040_RESETS_BASE + 8)
        return rp2040_set_reset_done_inputs(&machine->chip, RP2040_RESET_BITS) == RP2040_OK;
    if (address == RP2040_XOSC_BASE + 4)
        return rp2040_set_xosc_status(&machine->chip, UINT32_C(0x80001000)) == RP2040_OK;
    if (address == RP2040_RTC_BASE + 0x0c) {
        uint32_t control = machine->chip.peripherals.rtc_ctrl;
        if ((control & 0x10u) != 0 &&
            rp2040_complete_rtc_load(&machine->chip, machine->chip.peripherals.rtc_setup[0],
                                     machine->chip.peripherals.rtc_setup[1]) != RP2040_OK)
            return false;
        return rp2040_set_rtc_active(&machine->chip, (control & 1u) != 0) == RP2040_OK;
    }
    if (address == RP2040_PLL_SYS_BASE || address == RP2040_PLL_USB_BASE)
        return rp2040_set_pll_locked(&machine->chip,
                                     address == RP2040_PLL_SYS_BASE ? RP2040_PLL_SYS : RP2040_PLL_USB,
                                     true) == RP2040_OK;
    if (address != RP2040_CLOCKS_BASE + 0x38 && address != RP2040_CLOCKS_BASE + 0x44)
        return false;
    clock = address == RP2040_CLOCKS_BASE + 0x38 ? RP2040_CLOCK_REF : RP2040_CLOCK_SYS;
    source = machine->chip.peripherals.clock_ctrl[clock] & (clock == RP2040_CLOCK_REF ? 3u : 1u);
    if (clock == RP2040_CLOCK_REF && source == 3) return false;
    return rp2040_set_clock_selected(&machine->chip, clock, 1u << source) == RP2040_OK;
}

RETRO_API bool retro_load_game(const struct retro_game_info *game)
{
    uint8_t bootrom[RP2040_BOOTROM_SIZE];
    char path[CORE_PATH_SIZE], message[CORE_PATH_SIZE + 128];
    const char *system_dir = NULL;
    enum retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
    struct retro_variable option = { "thumbulator_approximate_boot", NULL };
    thumbulator_firmware_status status;
    int written, error;
    if (environment == NULL || session != NULL || game == NULL || game->data == NULL || game->size == 0) {
        report("invalid firmware content or core state");
        return false;
    }
    if (!environment(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &system_dir) ||
        system_dir == NULL || system_dir[0] == '\0') {
        report("frontend did not provide a system directory");
        return false;
    }
    written = snprintf(path, sizeof(path), "%s/bootrom.bin", system_dir);
    if (written < 0 || (size_t)written >= sizeof(path)) {
        report("boot ROM path is too long");
        return false;
    }
    error = thumbulator_read_bootrom(path, bootrom);
    if (error != 0) {
        snprintf(message, sizeof(message), "could not load boot ROM %s: %s", path, strerror(error));
        report(message);
        return false;
    }
    if (!environment(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format)) {
        report("frontend does not support XRGB8888");
        return false;
    }
    approximate_boot = false;
    if (environment(RETRO_ENVIRONMENT_GET_VARIABLE, &option) && option.value != NULL) {
        if (strcmp(option.value, "Enabled") == 0) approximate_boot = true;
        else if (strcmp(option.value, "Disabled") != 0) {
            report("invalid experimental boot option");
            return false;
        }
    }
    status = thumbulator_firmware_create(bootrom, sizeof(bootrom), game->data, game->size, &session);
    if (status != THUMBULATOR_FIRMWARE_OK) {
        snprintf(message, sizeof(message), "could not initialize firmware (status %d)", status);
        report(message);
        return false;
    }
    if (approximate_boot && !is_pinned_editor_image(session)) {
        thumbulator_firmware_destroy(session);
        session = NULL;
        report("experimental boot inputs require the pinned Code Editor ROM and firmware");
        return false;
    }
    if (!configure_boot_inputs(&session->machine)) {
        thumbulator_firmware_destroy(session);
        session = NULL;
        report("could not configure experimental boot inputs");
        return false;
    }
    runtime_failed = false;
    return true;
}

RETRO_API void retro_set_controller_port_device(unsigned port, unsigned device)
{
    if (port == 0) joypad_connected = (device & RETRO_DEVICE_MASK) == RETRO_DEVICE_JOYPAD;
}
RETRO_API void retro_reset(void)
{
    thumby_machine *machine;
    if (session == NULL) return;
    machine = &session->machine;
    if (thumby_machine_init(machine, machine->chip.bootrom, sizeof(machine->chip.bootrom),
                            session->flash, sizeof(session->flash)) != THUMBY_MACHINE_OK ||
        !configure_boot_inputs(machine)) {
        fail_runtime("could not reset firmware machine");
        return;
    }
    runtime_failed = false;
}

RETRO_API void retro_run(void)
{
    static const thumby_machine_timing timing = { 1, 2, 1 };
    static const int16_t silence[CORE_AUDIO_FRAMES * 2] = { 0 };
    static uint32_t pixels[THUMBY_WIDTH * THUMBY_HEIGHT];
    thumby_framebuffer frame;
    thumby_machine_status status;
    uint32_t buttons = 0;
    size_t completed, remaining = CORE_STEPS, i;
    unsigned retries = 0;
    char message[160];
    if (session == NULL || runtime_failed) return;
    if (video_refresh == NULL || (audio_batch == NULL && audio_sample == NULL) ||
        input_poll == NULL || input_state == NULL) {
        fail_runtime("frontend video, audio or input callback is unavailable");
        return;
    }
    input_poll();
    if ((joypad_connected && !thumbulator_libretro_buttons(input_state, &buttons)) ||
        thumby_machine_set_buttons(&session->machine, buttons, 0) != THUMBY_MACHINE_OK) {
        fail_runtime("could not update board inputs");
        return;
    }
    do {
        status = thumby_machine_run(&session->machine, remaining, 0, &timing, &completed);
        remaining -= completed;
        if (status == THUMBY_MACHINE_WAITING) {
            const thumby_machine_timing wait_timing = { remaining, remaining * 2, remaining };
            status = thumby_machine_advance(&session->machine, &wait_timing);
            remaining = 0;
            break;
        }
        if (status != THUMBY_MACHINE_CPU_ERROR || session->machine.cpu_status != RP2040_INPUT_UNAVAILABLE ||
            !approximate_boot || !resolve_boot_input(&session->machine))
            break;
        if (++retries > 64) {
            fail_runtime("experimental boot input retry limit exceeded");
            return;
        }
    } while (remaining != 0);
    if (status != THUMBY_MACHINE_OK) {
        snprintf(message, sizeof(message), "machine stopped (status %d, CPU %d, PC %08x, address %08x)",
                 status, session->machine.cpu_status, session->machine.chip.cpu.registers[15],
                 session->machine.chip.fault_address);
        fail_runtime(message);
        return;
    }
    if (thumby_display_snapshot(&session->machine.display, &frame) != THUMBY_DISPLAY_OK ||
        !thumby_framebuffer_xrgb8888(&frame, pixels, THUMBY_WIDTH, THUMBY_WIDTH * THUMBY_HEIGHT)) {
        fail_runtime("display snapshot is unavailable");
        return;
    }
    video_refresh(pixels, THUMBY_WIDTH, THUMBY_HEIGHT, THUMBY_WIDTH * sizeof(pixels[0]));
    if (audio_batch != NULL) {
        if (audio_batch(silence, CORE_AUDIO_FRAMES) > CORE_AUDIO_FRAMES)
            fail_runtime("frontend audio callback returned an invalid frame count");
    } else {
        for (i = 0; i < CORE_AUDIO_FRAMES; ++i) audio_sample(0, 0);
    }
}

RETRO_API void retro_unload_game(void)
{
    thumbulator_firmware_destroy(session);
    session = NULL;
    runtime_failed = false;
}
RETRO_API size_t retro_serialize_size(void) { return 0; }
RETRO_API bool retro_serialize(void *data, size_t size) { (void)data; (void)size; return false; }
RETRO_API bool retro_unserialize(const void *data, size_t size) { (void)data; (void)size; return false; }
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
RETRO_API void *retro_get_memory_data(unsigned id) { (void)id; return NULL; }
RETRO_API size_t retro_get_memory_size(unsigned id) { (void)id; return 0; }
