// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

#include <string.h>

enum { SPI_FIFO_DEPTH = 8 };

void rp2040_spi_reset(rp2040 *chip, unsigned spi)
{
    chip->peripherals.spi_prescaler[spi] = 0;
    chip->peripherals.spi_ctrl0[spi] = 0;
    chip->peripherals.spi_ctrl1[spi] = 0;
    memset(&chip->peripherals.spi[spi], 0, sizeof(chip->peripherals.spi[spi]));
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
        case 0x24: *mask = 3u; return &chip->peripherals.spi[spi].dma_control;
        default: break;
        }
    }
    return NULL;
}

bool rp2040_spi_can_enable(const rp2040 *chip, unsigned spi, uint32_t ctrl1)
{
    uint32_t ctrl0 = chip->peripherals.spi_ctrl0[spi];
    return (ctrl1 & 7u) == 2u && (ctrl0 & 0x30u) == 0 &&
           (ctrl0 & 0x0fu) >= 3 && chip->peripherals.spi_prescaler[spi] >= 2;
}

rp2040_status rp2040_spi_fifo_read(rp2040 *chip, uint32_t address, uint32_t *value)
{
    unsigned spi = (address & ~UINT32_C(0x3fff)) == RP2040_SPI1_BASE;
    rp2040_spi_state *state = &chip->peripherals.spi[spi];
    uint32_t reset = spi ? RP2040_RESET_SPI1 : RP2040_RESET_SPI0;
    if ((chip->peripherals.reset_control & reset) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    }
    if ((address & 0xfffu) == 0x0c) {
        *value = (state->tx_count == 0 ? 1u : 0u) |
                 (state->tx_count < SPI_FIFO_DEPTH ? 2u : 0u) |
                 (state->rx_count != 0 ? 4u : 0u) |
                 (state->rx_count == SPI_FIFO_DEPTH ? 8u : 0u) |
                 (state->tx_count != 0 ? 16u : 0u);
        return RP2040_OK;
    }
    if (state->rx_count == 0) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    *value = state->rx_fifo[state->rx_head];
    state->rx_head = (state->rx_head + 1) % SPI_FIFO_DEPTH;
    --state->rx_count;
    return RP2040_OK;
}

rp2040_status rp2040_spi_fifo_write(rp2040 *chip, uint32_t address, uint32_t value)
{
    unsigned spi = (address & ~UINT32_C(0x3fff)) == RP2040_SPI1_BASE;
    rp2040_spi_state *state = &chip->peripherals.spi[spi];
    uint32_t reset = spi ? RP2040_RESET_SPI1 : RP2040_RESET_SPI0;
    if ((chip->peripherals.reset_control & reset) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    }
    if (state->tx_count == SPI_FIFO_DEPTH) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    state->tx_fifo[(state->tx_head + state->tx_count) % SPI_FIFO_DEPTH] = (uint16_t)value;
    ++state->tx_count;
    return RP2040_OK;
}

rp2040_status rp2040_spi_peek(rp2040 *chip, unsigned spi, uint16_t *output)
{
    rp2040_spi_state *state;
    uint32_t mask;
    uint32_t address;
    if (chip == NULL || output == NULL || spi > 1) {
        return RP2040_INVALID_ARGUMENT;
    }
    address = spi ? RP2040_SPI1_BASE : RP2040_SPI0_BASE;
    if ((chip->peripherals.reset_control & (spi ? RP2040_RESET_SPI1 : RP2040_RESET_SPI0)) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    }
    state = &chip->peripherals.spi[spi];
    if (!rp2040_spi_can_enable(chip, spi, chip->peripherals.spi_ctrl1[spi])) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    if (state->tx_count == 0) {
        return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
    }
    mask = (UINT32_C(1) << ((chip->peripherals.spi_ctrl0[spi] & 15u) + 1u)) - 1u;
    *output = (uint16_t)(state->tx_fifo[state->tx_head] & mask);
    return RP2040_OK;
}

rp2040_status rp2040_spi_exchange(rp2040 *chip, unsigned spi, uint16_t input)
{
    uint16_t output;
    rp2040_spi_state *state;
    uint32_t mask;
    rp2040_status status = rp2040_spi_peek(chip, spi, &output);
    if (status != RP2040_OK) {
        return status;
    }
    state = &chip->peripherals.spi[spi];
    mask = (UINT32_C(1) << ((chip->peripherals.spi_ctrl0[spi] & 15u) + 1u)) - 1u;
    state->tx_head = (state->tx_head + 1) % SPI_FIFO_DEPTH;
    --state->tx_count;
    if (state->rx_count == SPI_FIFO_DEPTH) {
        state->rx_overrun = true;
    } else {
        state->rx_fifo[(state->rx_head + state->rx_count) % SPI_FIFO_DEPTH] = (uint16_t)(input & mask);
        ++state->rx_count;
    }
    return RP2040_OK;
}

rp2040_status rp2040_spi_clear_interrupt(rp2040 *chip, uint32_t address, uint32_t value)
{
    unsigned spi = (address & ~UINT32_C(0x3fff)) == RP2040_SPI1_BASE;
    uint32_t reset = spi ? RP2040_RESET_SPI1 : RP2040_RESET_SPI0;
    if ((chip->peripherals.reset_control & reset) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    }
    if ((value & 2u) != 0) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    if ((value & 1u) != 0) {
        chip->peripherals.spi[spi].rx_overrun = false;
    }
    return RP2040_OK;
}
