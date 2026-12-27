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
