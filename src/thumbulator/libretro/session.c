// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "session.h"
#include "firmware.h"

#include <stdlib.h>
#include <string.h>

thumbulator_firmware_status thumbulator_firmware_create(const uint8_t *bootrom, size_t bootrom_size,
                                                       const uint8_t *uf2, size_t uf2_size,
                                                       thumbulator_firmware_session **result)
{
    thumbulator_firmware_session *session;
    thumby_firmware_status status;
    if (bootrom == NULL || bootrom_size != RP2040_BOOTROM_SIZE || uf2 == NULL || result == NULL)
        return THUMBULATOR_FIRMWARE_INVALID_ARGUMENT;
    session = malloc(sizeof(*session));
    if (session == NULL) return THUMBULATOR_FIRMWARE_OUT_OF_MEMORY;
    session->python_source = NULL;
    session->python_source_size = 0;
    session->python_restage_pending = false;
    session->storage_persistent = false;
    session->companion_preserved = false;
    session->companion_warning_reported = false;
    strcpy(session->python_name, "ThumbulatorContent");
    strcpy(session->python_file, "ThumbulatorContent");
    session->python_host_dir[0] = '\0';
    session->display_wait_reported = false;
    session->audio_backpressure = false;
    session->audio = (thumbulator_firmware_audio){ 0 };
    session->scheduler_time = (thumby_machine_time){ 0 };
    memset(session->pixels, 0, sizeof(session->pixels));
    status = thumby_firmware_decode_uf2(uf2, uf2_size, session->flash, sizeof(session->flash));
    if (status != THUMBY_FIRMWARE_OK) {
        free(session);
        return status == THUMBY_FIRMWARE_INVALID_UF2 ? THUMBULATOR_FIRMWARE_INVALID_IMAGE :
                                                       THUMBULATOR_FIRMWARE_INVALID_ARGUMENT;
    }
    if (thumby_machine_init(&session->machine, bootrom, bootrom_size,
                            session->flash, sizeof(session->flash)) != THUMBY_MACHINE_OK ||
        rp2040_set_flash_writable(&session->machine.chip, session->flash,
                                  sizeof(session->flash)) != RP2040_OK) {
        free(session);
        return THUMBULATOR_FIRMWARE_MACHINE_ERROR;
    }
    *result = session;
    return THUMBULATOR_FIRMWARE_OK;
}

void thumbulator_firmware_destroy(thumbulator_firmware_session *session)
{
    if (session != NULL) {
        rp2040_jit_destroy(&session->machine.chip);
        free(session->python_source);
    }
    free(session);
}

thumby_machine_status thumbulator_firmware_advance_audio_sample(
    thumbulator_firmware_session *session, thumbulator_firmware_scheduler scheduler,
    uint16_t legacy_steps, uint16_t spi_input, uint64_t *cycles)
{
    uint32_t interval;
    if (session == NULL || cycles == NULL) return THUMBY_MACHINE_INVALID_ARGUMENT;
    interval = thumby_machine_next_audio_sample_us(&session->scheduler_time);
    *cycles = 0;
    if (scheduler == THUMBULATOR_SCHEDULER_LEGACY_STEPS) {
        static const thumby_machine_timing timing = { 1, 2, 1 };
        size_t remaining = legacy_steps;
        bool waiting = false;
        while (remaining != 0) {
            if (waiting) {
                thumby_machine_timing wait_timing = {
                    remaining, remaining * 2u, remaining
                };
                thumby_machine_status status =
                    thumby_machine_advance(&session->machine, &wait_timing);
                if (status != THUMBY_MACHINE_OK) return status;
                *cycles += remaining;
                remaining = 0;
            } else {
                size_t completed = 0;
                thumby_machine_status status = thumby_machine_run(
                    &session->machine, remaining, spi_input, &timing, &completed);
                remaining -= completed;
                *cycles += completed;
                if (status == THUMBY_MACHINE_WAITING) waiting = true;
                else if (status != THUMBY_MACHINE_OK) return status;
            }
        }
        return THUMBY_MACHINE_OK;
    }
    if (scheduler == THUMBULATOR_SCHEDULER_CYCLE_BUDGETED)
        return thumby_machine_run_for_us_budgeted(&session->machine,
                                                   &session->scheduler_time,
                                                   interval, spi_input, cycles);
    if (scheduler == THUMBULATOR_SCHEDULER_CYCLE_REFERENCE)
        return thumby_machine_run_for_us(&session->machine, &session->scheduler_time,
                                         interval, spi_input, cycles);
    return THUMBY_MACHINE_INVALID_ARGUMENT;
}
