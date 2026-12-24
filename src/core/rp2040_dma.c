// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

#include <string.h>

void rp2040_dma_reset(rp2040 *chip)
{
    unsigned channel;
    memset(chip->peripherals.dma, 0, sizeof(chip->peripherals.dma));
    for (channel = 0; channel < 12; ++channel)
        chip->peripherals.dma[channel].control = channel << 11;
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

rp2040_status rp2040_dma_control_read(rp2040 *chip, uint32_t address, uint32_t *value)
{
    unsigned channel = (address - RP2040_DMA_BASE) / 0x40u;
    if ((chip->peripherals.reset_control & RP2040_RESET_DMA) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    *value = chip->peripherals.dma[channel].control;
    return RP2040_OK;
}

rp2040_status rp2040_dma_control_write(rp2040 *chip, uint32_t address, uint32_t value)
{
    unsigned channel = (address - RP2040_DMA_BASE) / 0x40u;
    uint32_t next = (value & UINT32_C(0x00ffffff)) |
                    (chip->peripherals.dma[channel].control & UINT32_C(0x01000000));
    if ((chip->peripherals.reset_control & RP2040_RESET_DMA) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    if ((address & 0x3fu) == 0x0c && (next & 1u) != 0)
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    chip->peripherals.dma[channel].control = next;
    return RP2040_OK;
}

rp2040_status rp2040_dma_trigger_read(rp2040 *chip, uint32_t address, uint32_t *value)
{
    if ((chip->peripherals.reset_control & RP2040_RESET_DMA) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    *value = 0;
    return RP2040_OK;
}

rp2040_status rp2040_dma_trigger_write(rp2040 *chip, uint32_t address, uint32_t value)
{
    unsigned i;
    if ((chip->peripherals.reset_control & RP2040_RESET_DMA) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    for (i = 0; i < 12; ++i) {
        rp2040_dma_channel *channel = &chip->peripherals.dma[i];
        if ((value & (1u << i)) != 0 && (channel->control & UINT32_C(0x01000001)) == 1 &&
            channel->reload_count == 0)
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    for (i = 0; i < 12; ++i) {
        rp2040_dma_channel *channel = &chip->peripherals.dma[i];
        if ((value & (1u << i)) != 0 && (channel->control & UINT32_C(0x01000001)) == 1) {
            channel->transfer_count = channel->reload_count;
            channel->control |= UINT32_C(0x01000000);
        }
    }
    return RP2040_OK;
}
