// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "firmware.h"
#include "rp2040.h"

#include <string.h>

enum {
    UF2_BLOCK_SIZE = 512,
    UF2_PAYLOAD_SIZE = 256,
    UF2_BLOCK_COUNT = RP2040_FLASH_SIZE / UF2_PAYLOAD_SIZE
};

static uint32_t read_le32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

thumby_firmware_status thumby_firmware_decode_uf2(
    const uint8_t *uf2, size_t uf2_size, uint8_t *flash, size_t flash_size)
{
    uint8_t seen[UF2_BLOCK_COUNT / 8] = {0};
    uintptr_t source = (uintptr_t)uf2;
    uintptr_t destination = (uintptr_t)flash;
    size_t i;

    if (uf2 == NULL || flash == NULL || flash_size != RP2040_FLASH_SIZE ||
        (source <= destination ? destination - source < uf2_size :
                                 source - destination < flash_size)) {
        return THUMBY_FIRMWARE_INVALID_ARGUMENT;
    }
    if (uf2_size != (size_t)UF2_BLOCK_COUNT * UF2_BLOCK_SIZE) {
        return THUMBY_FIRMWARE_INVALID_UF2;
    }

    for (i = 0; i < UF2_BLOCK_COUNT; ++i) {
        const uint8_t *block = uf2 + i * UF2_BLOCK_SIZE;
        uint32_t number = read_le32(block + 20);
        if (read_le32(block) != UINT32_C(0x0a324655) ||
            read_le32(block + 4) != UINT32_C(0x9e5d5157) ||
            read_le32(block + 8) != UINT32_C(0x2000) ||
            read_le32(block + 16) != UF2_PAYLOAD_SIZE ||
            number >= UF2_BLOCK_COUNT ||
            read_le32(block + 12) != RP2040_XIP_BASE + number * UF2_PAYLOAD_SIZE ||
            read_le32(block + 24) != UF2_BLOCK_COUNT ||
            read_le32(block + 28) != UINT32_C(0xe48bff56) ||
            read_le32(block + 508) != UINT32_C(0x0ab16f30) ||
            (seen[number / 8] & (1u << (number % 8))) != 0) {
            return THUMBY_FIRMWARE_INVALID_UF2;
        }
        seen[number / 8] |= (uint8_t)(1u << (number % 8));
    }

    for (i = 0; i < UF2_BLOCK_COUNT; ++i) {
        const uint8_t *block = uf2 + i * UF2_BLOCK_SIZE;
        memcpy(flash + read_le32(block + 20) * UF2_PAYLOAD_SIZE,
               block + 32, UF2_PAYLOAD_SIZE);
    }
    return THUMBY_FIRMWARE_OK;
}
