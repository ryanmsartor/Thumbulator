// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_RP2040_MEMORY_H
#define THUMBULATOR_RP2040_MEMORY_H

#include "rp2040.h"

/* The SSI configuration is validated on the first read after invalidation. */
rp2040_status rp2040_xip_read_uncached(rp2040 *chip, uint32_t address, size_t size,
                                       const uint8_t **bytes);
static inline rp2040_status rp2040_xip_read(rp2040 *chip, uint32_t address, size_t size,
                                           const uint8_t **bytes)
{
    uint32_t offset = address - RP2040_XIP_BASE;
    if (chip->flash.xip_read_ready &&
        offset < RP2040_FLASH_SIZE && size <= RP2040_FLASH_SIZE - offset) {
        *bytes = chip->flash.image + offset;
        return RP2040_OK;
    }
    return rp2040_xip_read_uncached(chip, address, size, bytes);
}

static inline uint32_t rp2040_read_le32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}

static inline void rp2040_write_le32(uint8_t *bytes, uint32_t value)
{
    bytes[0] = (uint8_t)value;
    bytes[1] = (uint8_t)(value >> 8);
    bytes[2] = (uint8_t)(value >> 16);
    bytes[3] = (uint8_t)(value >> 24);
}

/* The interpreter already has a valid chip and destination. Check the full
 * transfer width and alignment before bypassing the address decoder. */
rp2040_status rp2040_read8_mapped(rp2040 *chip, uint32_t address, uint8_t *value);
static inline rp2040_status rp2040_read8(rp2040 *chip, uint32_t address, uint8_t *value)
{
    uint32_t offset = address - RP2040_SRAM_BASE;
    if (offset < RP2040_SRAM_SIZE) {
        *value = chip->sram[offset];
        return RP2040_OK;
    }
    return rp2040_read8_mapped(chip, address, value);
}

rp2040_status rp2040_write8_mapped(rp2040 *chip, uint32_t address, uint8_t value);
static inline rp2040_status rp2040_write8(rp2040 *chip, uint32_t address, uint8_t value)
{
    uint32_t offset = address - RP2040_SRAM_BASE;
    if (offset < RP2040_SRAM_SIZE) {
        chip->sram[offset] = value;
        return RP2040_OK;
    }
    return rp2040_write8_mapped(chip, address, value);
}

rp2040_status rp2040_read16_mapped(rp2040 *chip, uint32_t address, uint16_t *value);
static inline rp2040_status rp2040_read16(rp2040 *chip, uint32_t address, uint16_t *value)
{
    uint32_t offset = address - RP2040_SRAM_BASE;
    if (offset <= RP2040_SRAM_SIZE - 2 && (offset & 1u) == 0) {
        *value = (uint16_t)(chip->sram[offset] | (chip->sram[offset + 1] << 8));
        return RP2040_OK;
    }
    return rp2040_read16_mapped(chip, address, value);
}

rp2040_status rp2040_write16_mapped(rp2040 *chip, uint32_t address, uint16_t value);
static inline rp2040_status rp2040_write16(rp2040 *chip, uint32_t address, uint16_t value)
{
    uint32_t offset = address - RP2040_SRAM_BASE;
    if (offset <= RP2040_SRAM_SIZE - 2 && (offset & 1u) == 0) {
        chip->sram[offset] = (uint8_t)value;
        chip->sram[offset + 1] = (uint8_t)(value >> 8);
        return RP2040_OK;
    }
    return rp2040_write16_mapped(chip, address, value);
}

rp2040_status rp2040_read32_mapped(rp2040 *chip, uint32_t address, uint32_t *value);
static inline rp2040_status rp2040_load32(rp2040 *chip, uint32_t address, uint32_t *value)
{
    uint32_t offset = address - RP2040_SRAM_BASE;
    if (offset <= RP2040_SRAM_SIZE - 4 && (offset & 3u) == 0) {
        *value = rp2040_read_le32(&chip->sram[offset]);
        return RP2040_OK;
    }
    if ((address & 3u) == 0) {
        if (address <= RP2040_BOOTROM_SIZE - 4) {
            *value = rp2040_read_le32(&chip->bootrom[address]);
            return RP2040_OK;
        }
        if (address - RP2040_XIP_BASE <= RP2040_FLASH_SIZE - 4) {
            const uint8_t *bytes;
            rp2040_status status = rp2040_xip_read(chip, address, 4, &bytes);
            if (status != RP2040_OK) return status;
            *value = rp2040_read_le32(bytes);
            return RP2040_OK;
        }
    }
    return rp2040_read32_mapped(chip, address, value);
}

rp2040_status rp2040_write32_mapped(rp2040 *chip, uint32_t address, uint32_t value);
static inline rp2040_status rp2040_store32(rp2040 *chip, uint32_t address, uint32_t value)
{
    uint32_t offset = address - RP2040_SRAM_BASE;
    if (offset <= RP2040_SRAM_SIZE - 4 && (offset & 3u) == 0) {
        rp2040_write_le32(&chip->sram[offset], value);
        return RP2040_OK;
    }
    return rp2040_write32_mapped(chip, address, value);
}

#endif
