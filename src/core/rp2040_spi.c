// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

void rp2040_spi_reset(rp2040 *chip, unsigned spi)
{
    chip->peripherals.spi_prescaler[spi] = 0;
}

uint32_t *rp2040_spi_register(rp2040 *chip, uint32_t address, uint32_t *mask)
{
    uint32_t block = address & ~UINT32_C(0x3fff);
    uint32_t offset = address & UINT32_C(0xfff);
    if ((block == RP2040_SPI0_BASE || block == RP2040_SPI1_BASE) && offset == 0x10) {
        *mask = 0xfeu;
        return &chip->peripherals.spi_prescaler[block == RP2040_SPI1_BASE];
    }
    return NULL;
}
