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

rp2040_status rp2040_dma_count_read(rp2040 *chip, uint32_t address, uint32_t *value)
{
    uint32_t offset = address - RP2040_DMA_BASE;
    bool debug = offset >= 0x800;
    unsigned channel = (offset & 0x7ffu) / 0x40u;
    if ((chip->peripherals.reset_control & RP2040_RESET_DMA) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    *value = debug ? chip->peripherals.dma[channel].reload_count :
                     chip->peripherals.dma[channel].transfer_count;
    return RP2040_OK;
}

rp2040_status rp2040_dma_count_write(rp2040 *chip, uint32_t address, uint32_t value)
{
    unsigned channel = (address - RP2040_DMA_BASE) / 0x40u;
    if ((chip->peripherals.reset_control & RP2040_RESET_DMA) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    chip->peripherals.dma[channel].reload_count = value;
    return RP2040_OK;
}
