// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

#include <string.h>

void rp2040_dma_reset(rp2040 *chip)
{
    memset(chip->peripherals.dma, 0, sizeof(chip->peripherals.dma));
}

uint32_t *rp2040_dma_address_register(rp2040 *chip, uint32_t address)
{
    uint32_t offset = address - RP2040_DMA_BASE;
    unsigned channel = offset / 0x40u;
    if (channel >= 12) return NULL;
    switch (offset % 0x40u) {
    case 0: return &chip->peripherals.dma[channel].read_addr;
    case 4: return &chip->peripherals.dma[channel].write_addr;
    default: return NULL;
    }
}
