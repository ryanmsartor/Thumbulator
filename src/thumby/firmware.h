// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_FIRMWARE_H
#define THUMBULATOR_FIRMWARE_H

#include <stddef.h>
#include <stdint.h>

typedef enum {
    THUMBY_FIRMWARE_OK,
    THUMBY_FIRMWARE_INVALID_ARGUMENT,
    THUMBY_FIRMWARE_INVALID_UF2
} thumby_firmware_status;

/* Decode a complete 2 MiB RP2040 flash image; buffers must not overlap.
 * The destination is unchanged on failure. Sparse and extended UF2 files
 * are not currently supported.
 */
thumby_firmware_status thumby_firmware_decode_uf2(
    const uint8_t *uf2, size_t uf2_size, uint8_t *flash, size_t flash_size);

#endif
