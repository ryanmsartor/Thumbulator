// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "image_files.h"
#include "jit.h"
#include "python_game.h"
#include "session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CHECK(condition) do { \
    if (!(condition)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); return 1; } \
} while (0)

static uint8_t rom[RP2040_BOOTROM_SIZE];
static uint8_t uf2[RP2040_FLASH_SIZE * 2];
static uint8_t font[480];

static bool use_budget;

static thumby_machine_status run_for_us(thumby_machine *machine, thumby_machine_time *time,
                                         uint64_t microseconds, uint16_t spi_input, uint64_t *cycles)
{
    return use_budget ? thumby_machine_run_for_us_budgeted(machine, time, microseconds, spi_input, cycles) :
                        thumby_machine_run_for_us(machine, time, microseconds, spi_input, cycles);
}

static bool dump_checkpoint(FILE *file, thumbulator_firmware_session *session, const thumby_machine_time *time)
{
    size_t size;
    uint8_t *state;
    bool ok;
    if (!file) return true;
    size = thumby_machine_save_size(&session->machine);
    state = malloc(size);
    if (!state) return false;
    ok = thumby_machine_save(&session->machine, state, size) == THUMBY_MACHINE_OK &&
         fwrite(state, 1, size, file) == size &&
         fwrite(&time->fractional.fraction, sizeof(time->fractional.fraction), 1, file) == 1 &&
         fwrite(&time->ahead_microseconds, sizeof(time->ahead_microseconds), 1, file) == 1 &&
         fwrite(time->core_stall, sizeof(time->core_stall), 1, file) == 1 &&
         fwrite(&time->audio_sample_phase, sizeof(time->audio_sample_phase), 1, file) == 1;
    free(state);
    return ok;
}

static bool text_visible(const thumby_framebuffer *frame, const char *text, unsigned left, unsigned top)
{
    for (unsigned c = 0; text[c] != '\0'; ++c)
        for (unsigned x = 0; x < 5; ++x)
            for (unsigned y = 0; y < 7; ++y)
                if ((font[(text[c] - 32) * 5 + x] & (1u << y)) != 0 &&
                    (frame->pixels[((top + y) / 8) * 72 + left + c * 6 + x] &
                     (1u << ((top + y) % 8))) == 0)
                    return false;
    return true;
}

int main(int argc, char **argv)
{
    thumbulator_firmware_session *session = NULL;
    thumby_machine_time time = { 0 };
    uint64_t cycles;
    bool generic = false, use_jit = false;
    FILE *file, *checkpoints = NULL;
    const char *checkpoint_path = getenv("THUMBULATOR_TIMED_CHECKPOINTS");
    if (checkpoint_path) { checkpoints = fopen(checkpoint_path, "wb"); CHECK(checkpoints != NULL); }
    CHECK((argc == 3 || argc == 5 || argc == 6) && thumbulator_read_bootrom(argv[1], rom) == 0);
    if (argc == 6) {
        CHECK(strcmp(argv[5], "JIT") == 0 || strcmp(argv[5], "BUDGET") == 0 ||
              strcmp(argv[5], "GENERIC_REF") == 0 || strcmp(argv[5], "GENERIC_BUDGET") == 0 ||
              strcmp(argv[5], "GENERIC_JIT") == 0 || strcmp(argv[5], "GENERIC_BUDGET_JIT") == 0);
        generic = strncmp(argv[5], "GENERIC_", 8) == 0;
        use_budget = strcmp(argv[5], "BUDGET") == 0 || strcmp(argv[5], "GENERIC_BUDGET") == 0 ||
                     strcmp(argv[5], "GENERIC_BUDGET_JIT") == 0;
        use_jit = strcmp(argv[5], "JIT") == 0 || strcmp(argv[5], "GENERIC_JIT") == 0 ||
                  strcmp(argv[5], "GENERIC_BUDGET_JIT") == 0;
        if (use_jit && !rp2040_jit_host_supported()) return 77;
    }
    file = fopen(argv[2], "rb");
    CHECK(file != NULL && fread(uf2, 1, sizeof(uf2), file) == sizeof(uf2));
    CHECK(fgetc(file) == EOF && !ferror(file) && fclose(file) == 0);
    CHECK(thumbulator_firmware_create(rom, sizeof(rom), uf2, sizeof(uf2), &session) == THUMBULATOR_FIRMWARE_OK);
    if (use_jit) CHECK(rp2040_set_jit_enabled(&session->machine.chip, true) == RP2040_OK);
    CHECK(thumby_machine_configure_pinned_editor(&session->machine) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_set_buttons(&session->machine, 0, 0) == THUMBY_MACHINE_OK);
    if (argc >= 5) {
        long size;
        uint8_t *source;
        file = fopen(argv[4], "rb");
        CHECK(file != NULL && fread(font, 1, sizeof(font), file) == sizeof(font) && fclose(file) == 0);
        file = fopen(argv[3], "rb");
        CHECK(file != NULL && fseek(file, 0, SEEK_END) == 0);
        size = ftell(file);
        CHECK(size > 0 && size <= 1024 * 1024 && fseek(file, 0, SEEK_SET) == 0);
        source = malloc((size_t)size);
        CHECK(source != NULL && fread(source, 1, (size_t)size, file) == (size_t)size && fclose(file) == 0);
        CHECK(thumbulator_firmware_set_game_path(session, argv[3], false));
        CHECK(thumbulator_firmware_stage_game(session, source, (size_t)size) == 0);
        free(source);
    }
    if (generic) {
        struct timespec started, finished;
        uint64_t measured_cycles = 0, audio_hash = UINT64_C(14695981039346656037);
        unsigned active_samples = 0;
        for (unsigned frame = 0; frame < 180; ++frame) {
            uint32_t buttons = frame < 120 ? ((frame % 60 >= 40 && frame % 60 < 46) ? THUMBULATOR_BUTTON_A : 0) :
                               ((frame % 40 < 10) ? THUMBULATOR_BUTTON_LEFT :
                                (frame % 40 >= 20 && frame % 40 < 30) ? THUMBULATOR_BUTTON_RIGHT : 0);
            CHECK(thumby_machine_set_buttons(&session->machine, buttons, 0) == THUMBY_MACHINE_OK);
            if (frame == 120) CHECK(timespec_get(&started, TIME_UTC) == TIME_UTC);
            for (unsigned sample = 0; sample < 800; ++sample) {
                int16_t audio;
                CHECK(thumbulator_firmware_advance_audio_sample(
                          session,
                          use_budget ? THUMBULATOR_SCHEDULER_CYCLE_BUDGETED :
                                       THUMBULATOR_SCHEDULER_CYCLE_REFERENCE,
                          0, 0, &cycles) == THUMBY_MACHINE_OK);
                audio = thumbulator_firmware_audio_sample(&session->audio, &session->machine.chip);
                if (frame >= 120) {
                    uint16_t bits = (uint16_t)audio;
                    measured_cycles += cycles;
                    active_samples += audio != 0;
                    audio_hash = (audio_hash ^ (uint8_t)bits) * UINT64_C(1099511628211);
                    audio_hash = (audio_hash ^ (uint8_t)(bits >> 8)) * UINT64_C(1099511628211);
                }
            }
            if (frame >= 120 && (frame - 120) % 15 == 14) {
                CHECK(dump_checkpoint(checkpoints, session, &session->scheduler_time));
                if (checkpoints) CHECK(fwrite(&audio_hash, sizeof(audio_hash), 1, checkpoints) == 1);
            }
        }
        CHECK(timespec_get(&finished, TIME_UTC) == TIME_UTC);
        double wall = (double)(finished.tv_sec - started.tv_sec) +
                      (double)(finished.tv_nsec - started.tv_nsec) / 1000000000.0;
        CHECK(wall > 0.0);
        fprintf(stderr, "timed generic: 1.000 s emulated, %.3f s wall, %.1f%% real time, %llu cycles, audio %016llx (%u active samples)\n",
                wall, 100.0 / wall, (unsigned long long)measured_cycles,
                (unsigned long long)audio_hash, active_samples);
        if (checkpoints) CHECK(fclose(checkpoints) == 0);
        thumbulator_firmware_destroy(session);
        return 0;
    }
    bool game_ready = false;
    for (unsigned i = 0; i < (argc >= 5 ? 5000u : 1000u); ++i) {
        thumby_machine_status status = run_for_us(&session->machine, &time, 1000, 0, &cycles);
        if (status != THUMBY_MACHINE_OK)
            fprintf(stderr, "timed firmware: interval=%u status=%d cpu=%d clock=%d pc=%08x address=%08x divider_left=%u divisor=%u\n",
                    i, status, session->machine.cpu_status, session->machine.clock_status,
                    session->machine.chip.cpu.registers[15], session->machine.chip.fault_address,
                    session->machine.chip.peripherals.divider.cycles_remaining,
                    session->machine.chip.peripherals.divider.divisor);
        CHECK(status == THUMBY_MACHINE_OK);
        if (argc >= 5 && i % 20 == 19) {
            thumby_framebuffer frame;
            if (thumby_display_snapshot(&session->machine.display, &frame) == THUMBY_DISPLAY_OK &&
                text_visible(&frame, "START", 22, 26)) {
                fprintf(stderr, "timed TinyBlocks title at %u ms\n", i + 1);
                game_ready = true;
                break;
            }
        }
    }
    if (argc >= 5) CHECK(game_ready);
    CHECK(dump_checkpoint(checkpoints, session, &time));
    if (game_ready) {
        thumby_framebuffer frame;
        bool gameplay = false;
        CHECK(thumby_machine_set_buttons(&session->machine, THUMBULATOR_BUTTON_A, 0) == THUMBY_MACHINE_OK);
        for (unsigned i = 0; i < 20; ++i)
            CHECK(run_for_us(&session->machine, &time, 10000, 0, &cycles) == THUMBY_MACHINE_OK);
        CHECK(thumby_machine_set_buttons(&session->machine, 0, 0) == THUMBY_MACHINE_OK);
        for (unsigned i = 0; i < 300; ++i) {
            CHECK(run_for_us(&session->machine, &time, 10000, 0, &cycles) == THUMBY_MACHINE_OK);
            if (thumby_display_snapshot(&session->machine.display, &frame) == THUMBY_DISPLAY_OK &&
                text_visible(&frame, "00000", 38, 4)) {
                fprintf(stderr, "timed TinyBlocks gameplay after release: %u ms\n", (i + 1) * 10);
                gameplay = true;
                break;
            }
        }
        CHECK(gameplay);
        CHECK(dump_checkpoint(checkpoints, session, &time));
        enum { FRAMES = 60 };
        thumby_framebuffer *reference = calloc(FRAMES, sizeof(*reference));
        size_t state_size = thumby_machine_save_size(&session->machine);
        uint8_t *state = malloc(state_size);
        thumby_machine_time saved_time = time;
        CHECK(reference != NULL && state != NULL && thumby_machine_save(&session->machine, state, state_size) == THUMBY_MACHINE_OK);
        for (unsigned run = 0; run < 4; ++run) {
            unsigned first_change = 0;
            uint64_t run_cycles = 0;
            struct timespec started, finished;
            if (run != 0) {
                CHECK(thumby_machine_load(&session->machine, state, state_size) == THUMBY_MACHINE_OK);
                time = saved_time;
            }
            CHECK(timespec_get(&started, TIME_UTC) == TIME_UTC);
            for (unsigned i = 0; i < FRAMES; ++i) {
                /* At 60 Hz the first frame is 16,666 us and the next two
                 * are 16,667 us: sixty frames total exactly one second. */
                uint64_t frame_us = i % 3 == 0 ? 16666 : 16667;
                unsigned hold = run == 2 ? 12 : run == 3 ? FRAMES : 0;
                CHECK(thumby_machine_set_buttons(&session->machine,
                      i < hold ? THUMBULATOR_BUTTON_LEFT : 0, 0) == THUMBY_MACHINE_OK);
                CHECK(run_for_us(&session->machine, &time, frame_us, 0, &cycles) == THUMBY_MACHINE_OK);
                run_cycles += cycles;
                CHECK(thumby_display_snapshot(&session->machine.display, &frame) == THUMBY_DISPLAY_OK);
                if (run == 0) reference[i] = frame;
                else if (first_change == 0 && memcmp(reference[i].pixels, frame.pixels, sizeof(frame.pixels)) != 0)
                    first_change = i + 1;
            }
            CHECK(timespec_get(&finished, TIME_UTC) == TIME_UTC);
            if (run == 0) {
                double wall = (double)(finished.tv_sec - started.tv_sec) +
                              (double)(finished.tv_nsec - started.tv_nsec) / 1000000000.0;
                CHECK(wall > 0.0);
                fprintf(stderr, "timed TinyBlocks gameplay: 1.000 s emulated, %.3f s wall, %.1f%% real time, %llu cycles\n",
                        wall, 100.0 / wall, (unsigned long long)run_cycles);
            }
            if (run == 1) CHECK(first_change == 0);
            if (run >= 2) fprintf(stderr, "timed TinyBlocks hold=%u first_difference=%u frames\n",
                                  run == 2 ? 12u : (unsigned)FRAMES, first_change);
            if (run >= 2) CHECK(first_change != 0);
            CHECK(dump_checkpoint(checkpoints, session, &time));
        }
        free(state);
        free(reference);
    }
    {
        thumby_framebuffer frame;
        bool visible = false;
        CHECK(session->machine.display.controller.display_on);
        CHECK(thumby_display_snapshot(&session->machine.display, &frame) == THUMBY_DISPLAY_OK);
        for (unsigned i = 0; i < THUMBY_FRAMEBUFFER_SIZE; ++i) visible |= frame.pixels[i] != 0;
        CHECK(visible);
    }
    if (checkpoints) CHECK(fclose(checkpoints) == 0);
    thumbulator_firmware_destroy(session);
    return 0;
}
