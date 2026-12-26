// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

#include <string.h>

static bool cannot_start(uint32_t control, uint32_t reload)
{
    return (control & UINT32_C(0x01000001)) == 1 && reload == 0;
}

static void update_active(rp2040 *chip, unsigned index)
{
    uint32_t mask = UINT32_C(1) << index;
    if ((chip->peripherals.dma[index].control & UINT32_C(0x01000001)) == UINT32_C(0x01000001))
        chip->peripherals.dma_active |= mask;
    else
        chip->peripherals.dma_active &= ~mask;
}

static void start_channel(rp2040 *chip, unsigned index)
{
    rp2040_dma_channel *channel = &chip->peripherals.dma[index];
    if ((channel->control & UINT32_C(0x01000001)) == 1) {
        channel->transfer_count = channel->reload_count;
        channel->control |= UINT32_C(0x01000000);
        update_active(chip, index);
    }
}

static void null_trigger(rp2040 *chip, unsigned channel)
{
    if ((chip->peripherals.dma[channel].control & UINT32_C(0x00200000)) != 0) {
        chip->peripherals.dma_interrupt_raw |= 1u << channel;
        rp2040_dma_update_irq(chip);
    }
}

void rp2040_dma_reset(rp2040 *chip)
{
    unsigned channel;
    memset(chip->peripherals.dma, 0, sizeof(chip->peripherals.dma));
    chip->peripherals.dma_active = 0;
    chip->peripherals.dma_interrupt_raw = 0;
    memset(chip->peripherals.dma_interrupt_enable, 0, sizeof(chip->peripherals.dma_interrupt_enable));
    memset(chip->peripherals.dma_interrupt_force, 0, sizeof(chip->peripherals.dma_interrupt_force));
    for (channel = 0; channel < 12; ++channel)
        chip->peripherals.dma[channel].control = channel << 11;
}

uint32_t *rp2040_dma_address_register(rp2040 *chip, uint32_t address)
{
    uint32_t offset = address - RP2040_DMA_BASE;
    unsigned channel = offset / 0x40u;
    if (channel >= 12) return NULL;
    switch (offset % 0x40u) {
    case 0: case 0x14: case 0x28: case 0x3c: return &chip->peripherals.dma[channel].read_addr;
    case 4: case 0x18: case 0x2c: case 0x34: return &chip->peripherals.dma[channel].write_addr;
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
    bool trigger = (address & 0x3fu) == 0x1c;
    if ((chip->peripherals.reset_control & RP2040_RESET_DMA) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    if (trigger && value != 0 && cannot_start(chip->peripherals.dma[channel].control, value))
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    chip->peripherals.dma[channel].reload_count = value;
    if (trigger) {
        if (value != 0) start_channel(chip, channel);
        else null_trigger(chip, channel);
    }
    return RP2040_OK;
}

rp2040_status rp2040_dma_address_trigger_write(rp2040 *chip, uint32_t address, uint32_t value)
{
    unsigned index = (address - RP2040_DMA_BASE) / 0x40u;
    rp2040_dma_channel *channel = &chip->peripherals.dma[index];
    if ((chip->peripherals.reset_control & RP2040_RESET_DMA) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    if (value != 0 && cannot_start(channel->control, channel->reload_count))
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    *rp2040_dma_address_register(chip, address) = value;
    if (value != 0) start_channel(chip, index);
    else null_trigger(chip, index);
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
    if ((address & 0x3fu) == 0x0c && value != 0 &&
        cannot_start(next, chip->peripherals.dma[channel].reload_count))
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    chip->peripherals.dma[channel].control = next;
    update_active(chip, channel);
    if ((address & 0x3fu) == 0x0c && value != 0)
        start_channel(chip, channel);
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
        if ((value & (1u << i)) != 0 && cannot_start(channel->control, channel->reload_count))
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }

    for (i = 0; i < 12; ++i) {
        if ((value & (1u << i)) != 0) start_channel(chip, i);
    }
    return RP2040_OK;
}

rp2040_status rp2040_dma_abort(rp2040 *chip, uint32_t address, uint32_t value)
{
    unsigned i;
    if ((chip->peripherals.reset_control & RP2040_RESET_DMA) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    for (i = 0; i < 12; ++i) {
        if ((value & (1u << i)) != 0) {
            chip->peripherals.dma[i].control &= ~UINT32_C(0x01000000);
            update_active(chip, i);
        }
    }
    return RP2040_OK;
}

void rp2040_dma_update_irq(rp2040 *chip)
{
    unsigned irq;
    if ((chip->peripherals.reset_control & RP2040_RESET_DMA) != 0) return;
    for (irq = 0; irq < 2; ++irq) {
        uint32_t active = (chip->peripherals.dma_interrupt_raw & chip->peripherals.dma_interrupt_enable[irq]) |
                          chip->peripherals.dma_interrupt_force[irq];
        if (active != 0) {
            uint32_t bit = UINT32_C(1) << (11u + irq);
            if (chip->cpu.active_exception != 27u + irq) rp2040_pend_interrupts(&chip->cpu, bit);
            if (rp2040_other_core_running(chip) && chip->core1.active_exception != 27u + irq)
                rp2040_pend_interrupts(&chip->core1, bit);
        }
    }
}

rp2040_status rp2040_dma_irq_read(rp2040 *chip, uint32_t address, uint32_t *value)
{
    uint32_t offset = address - RP2040_DMA_BASE;
    unsigned irq = offset >= 0x414;
    if ((chip->peripherals.reset_control & RP2040_RESET_DMA) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    switch (offset) {
    case 0x400: *value = chip->peripherals.dma_interrupt_raw; break;
    case 0x404: case 0x414: *value = chip->peripherals.dma_interrupt_enable[irq]; break;
    case 0x408: case 0x418: *value = chip->peripherals.dma_interrupt_force[irq]; break;
    default: *value = (chip->peripherals.dma_interrupt_raw & chip->peripherals.dma_interrupt_enable[irq]) |
                      chip->peripherals.dma_interrupt_force[irq]; break;
    }
    return RP2040_OK;
}

rp2040_status rp2040_dma_irq_write(rp2040 *chip, uint32_t address, uint32_t value)
{
    uint32_t offset = address - RP2040_DMA_BASE;
    unsigned irq = offset >= 0x414;
    if ((chip->peripherals.reset_control & RP2040_RESET_DMA) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    value &= 0xffffu;
    switch (offset) {
    case 0x400: case 0x40c: case 0x41c: chip->peripherals.dma_interrupt_raw &= ~value; break;
    case 0x404: case 0x414: chip->peripherals.dma_interrupt_enable[irq] = value; break;
    case 0x408: case 0x418: chip->peripherals.dma_interrupt_force[irq] = value; break;
    }
    rp2040_dma_update_irq(chip);
    return RP2040_OK;
}

rp2040_status rp2040_dma_transfer_byte(rp2040 *chip, unsigned index)
{
    rp2040_dma_channel *channel;
    rp2040_spi_state *spi;
    uint32_t request, spi_base, sram_address, value;
    unsigned spi_index;
    bool transmit;
    rp2040_status status;
    if (chip == NULL || index >= 12) return RP2040_INVALID_ARGUMENT;
    if ((chip->peripherals.reset_control & RP2040_RESET_DMA) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, RP2040_DMA_BASE);
    channel = &chip->peripherals.dma[index];
    if ((channel->control & UINT32_C(0x01000001)) != UINT32_C(0x01000001))
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, RP2040_DMA_BASE + index * 0x40u);
    request = (channel->control >> 15) & 0x3fu;
    if (request < 16 || request > 19 || (channel->control & UINT32_C(0x00c007cc)) != 0 ||
        ((channel->control >> 11) & 15u) != index)
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, RP2040_DMA_BASE + index * 0x40u);
    spi_index = (request - 16u) / 2u;
    transmit = (request & 1u) == 0;
    spi_base = spi_index ? RP2040_SPI1_BASE : RP2040_SPI0_BASE;
    sram_address = transmit ? channel->read_addr : channel->write_addr;
    if ((transmit ? channel->write_addr : channel->read_addr) != spi_base + 8 ||
        sram_address < RP2040_SRAM_BASE || sram_address - RP2040_SRAM_BASE >= RP2040_SRAM_SIZE)
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, RP2040_DMA_BASE + index * 0x40u);
    if ((chip->peripherals.reset_control & (spi_index ? RP2040_RESET_SPI1 : RP2040_RESET_SPI0)) != 0)
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, spi_base);
    spi = &chip->peripherals.spi[spi_index];
    if (!rp2040_spi_can_enable(chip, spi_index, chip->peripherals.spi_ctrl1[spi_index]) ||
        (spi->dma_control & (transmit ? 2u : 1u)) == 0)
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, spi_base);
    if (transmit) {
        if (spi->tx_count == 8) return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, spi_base + 8);
        value = chip->sram[sram_address - RP2040_SRAM_BASE];
        status = rp2040_spi_fifo_write(chip, spi_base + 8, value);
    } else {
        if (spi->rx_count == 0) return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, spi_base + 8);
        status = rp2040_spi_fifo_read(chip, spi_base + 8, &value);
        if (status == RP2040_OK) chip->sram[sram_address - RP2040_SRAM_BASE] = (uint8_t)value;
    }
    if (status != RP2040_OK) return status;
    if ((channel->control & 0x10u) != 0) ++channel->read_addr;
    if ((channel->control & 0x20u) != 0) ++channel->write_addr;
    if (--channel->transfer_count == 0) {
        channel->control &= ~UINT32_C(0x01000000);
        update_active(chip, index);
        if ((channel->control & UINT32_C(0x00200000)) == 0) {
            chip->peripherals.dma_interrupt_raw |= 1u << index;
            rp2040_dma_update_irq(chip);
        }
    }
    return RP2040_OK;
}

rp2040_status rp2040_dma_advance_spi_approx(rp2040 *chip, uint64_t cycles)
{
    uint64_t cycle;
    if (chip == NULL) return RP2040_INVALID_ARGUMENT;
    if ((chip->peripherals.reset_control & RP2040_RESET_DMA) != 0) return RP2040_OK;
    if (chip->peripherals.dma_active == 0) return RP2040_OK;
    for (cycle = 0; cycle < cycles; ++cycle) {
        unsigned index;
        bool progressed = false;
        uint32_t active = chip->peripherals.dma_active;
        for (index = 0; index < 12; ++index) {
            rp2040_status status;
            uint32_t previous_fault;
            if ((active & (UINT32_C(1) << index)) == 0) continue;
            if ((chip->peripherals.dma[index].control & UINT32_C(0x01000001)) != UINT32_C(0x01000001))
                continue;
            previous_fault = chip->fault_address;
            status = rp2040_dma_transfer_byte(chip, index);
            if (status == RP2040_INPUT_UNAVAILABLE) {
                chip->fault_address = previous_fault;
                continue;
            }
            if (status != RP2040_OK) return status;
            progressed = true;
        }
        if (!progressed) break;
    }
    return RP2040_OK;
}
