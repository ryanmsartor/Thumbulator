// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

void rp2040_spi_reset(rp2040 *chip, unsigned spi)
{
    chip->peripherals.spi_prescaler[spi] = 0;
    chip->peripherals.spi_ctrl0[spi] = 0;
    chip->peripherals.spi_ctrl1[spi] = 0;
}

uint32_t *rp2040_spi_register(rp2040 *chip, uint32_t address, uint32_t *mask)
{
    uint32_t block = address & ~UINT32_C(0x3fff);
    uint32_t offset = address & UINT32_C(0xfff);
    if (block == RP2040_SPI0_BASE || block == RP2040_SPI1_BASE) {
        unsigned spi = block == RP2040_SPI1_BASE;
        switch (offset) {
        case 0: *mask = 0xffffu; return &chip->peripherals.spi_ctrl0[spi];
        case 4: *mask = 0x0fu; return &chip->peripherals.spi_ctrl1[spi];
        case 0x10: *mask = 0xfeu; return &chip->peripherals.spi_prescaler[spi];
        default: break;
        }
    }
    return NULL;
}
