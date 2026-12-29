// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_FIRMWARE_SESSION_H
#define THUMBULATOR_FIRMWARE_SESSION_H

#include "machine.h"
#include "audio.h"
#include "display_exposure.h"

typedef enum {
    THUMBULATOR_FIRMWARE_OK,
    THUMBULATOR_FIRMWARE_INVALID_ARGUMENT,
    THUMBULATOR_FIRMWARE_INVALID_IMAGE,
    THUMBULATOR_FIRMWARE_MACHINE_ERROR,
    THUMBULATOR_FIRMWARE_OUT_OF_MEMORY
} thumbulator_firmware_status;

typedef enum {
    THUMBULATOR_SCHEDULER_LEGACY_STEPS,
    THUMBULATOR_SCHEDULER_CYCLE_REFERENCE,
    THUMBULATOR_SCHEDULER_CYCLE_BUDGETED
} thumbulator_firmware_scheduler;

enum { THUMBULATOR_GAME_NAME_MAX = 100 };

typedef struct {
    thumby_machine machine;
    uint8_t flash[RP2040_FLASH_SIZE];
    uint8_t *python_source;
    size_t python_source_size;
    bool python_restage_pending;
    bool storage_persistent;
    bool companion_preserved;
    bool companion_warning_reported;
    char python_name[THUMBULATOR_GAME_NAME_MAX + 1];
    char python_file[THUMBULATOR_GAME_NAME_MAX + 1];
    char python_host_dir[4096];
    bool display_wait_reported;
    bool display_exposure_active;
    thumbulator_exposure_history exposure_history;
    bool audio_backpressure;
    thumbulator_firmware_audio audio;
    thumby_machine_time scheduler_time;
    uint16_t audio_slices[800];
    uint32_t pixels[THUMBY_WIDTH * THUMBY_HEIGHT];
} thumbulator_firmware_session;

/* On failure, *result is unchanged. The session owns its decoded flash. */
thumbulator_firmware_status thumbulator_firmware_create(const uint8_t *bootrom, size_t bootrom_size,
                                                       const uint8_t *uf2, size_t uf2_size,
                                                       thumbulator_firmware_session **result);
void thumbulator_firmware_destroy(thumbulator_firmware_session *session);
/* Advance one 48 kHz audio sample using the selected experimental time
 * scheduler. The session retains fractional sample and guest-clock time. */
thumby_machine_status thumbulator_firmware_advance_audio_sample(
    thumbulator_firmware_session *session, thumbulator_firmware_scheduler scheduler,
    uint16_t legacy_steps, uint16_t spi_input, uint64_t *cycles);

#endif
