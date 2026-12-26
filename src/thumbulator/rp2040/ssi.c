// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

#include <string.h>

#define SSI_FIFO_DEPTH 16u
#define SSI_QUAD_READ_CTRLR0 UINT32_C(0x005f0300)
#define SSI_QUAD_READ_SPI_CTRLR0 UINT32_C(0x00002221)
#define SSI_XIP_SPI_CTRLR0 UINT32_C(0xa0002022)

static bool quad_pins_connected(const rp2040 *chip)
{
    unsigned i;
    if ((chip->peripherals.io_qspi_ctrl[0] & 0x331fu) != 0 ||
        (chip->peripherals.pads_qspi[1] & 0x80u) != 0 ||
        (chip->peripherals.io_qspi_ctrl[1] & 0x331fu) != 0 ||
        (chip->peripherals.pads_qspi[6] & 0x80u) != 0) {
        return false;
    }
    for (i = 0; i < 4; ++i) {
        if ((chip->peripherals.io_qspi_ctrl[i + 2] & 0x3331fu) != 0 ||
            (chip->peripherals.pads_qspi[i + 2] & 0xc0u) != 0x40u) {
            return false;
        }
    }
    return true;
}

rp2040_status rp2040_xip_read(rp2040 *chip, uint32_t address, size_t size, const uint8_t **bytes)
{
    const rp2040_ssi_state *ssi = &chip->peripherals.ssi;
    uint32_t offset = address - RP2040_XIP_BASE;
    if (chip->flash.xip_read_ready &&
        offset < RP2040_FLASH_SIZE && size <= RP2040_FLASH_SIZE - offset) {
        *bytes = chip->flash.image + offset;
        return RP2040_OK;
    }
    if ((chip->peripherals.reset_control & (RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI)) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    }
    if (offset >= RP2040_FLASH_SIZE || size > RP2040_FLASH_SIZE - offset ||
        chip->flash.image == NULL || !chip->flash.quad_continuous ||
        !chip->flash.status2_configured || (chip->flash.status2 & 2u) == 0 ||
        ssi->enabled == 0 || ssi->slave_enable == 0 || ssi->tx_active || ssi->tx_count != 0 ||
        ssi->ctrlr0 != SSI_QUAD_READ_CTRLR0 || ssi->ctrlr1 != 0 ||
        ssi->spi_ctrlr0 != SSI_XIP_SPI_CTRLR0 || ssi->baud_rate < 2 ||
        (ssi->baud_rate & 1u) != 0 || !quad_pins_connected(chip)) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    chip->flash.xip_read_ready = true;
    *bytes = chip->flash.image + offset;
    return RP2040_OK;
}

static rp2040_status transfer(rp2040 *chip, uint32_t address, uint32_t value, bool automatic)
{
    rp2040_ssi_state *ssi = &chip->peripherals.ssi;
    uint32_t ss_ctrl = chip->peripherals.io_qspi_ctrl[1];
    unsigned oe_override = (ss_ctrl >> 12) & 3u;
    bool level;
    uint8_t input;
    rp2040_status status;

    if (ssi->enabled == 0 || ssi->slave_enable == 0 ||
        ssi->ctrlr0 != 0x70000 || ssi->baud_rate < 2 || (ssi->baud_rate & 1u) != 0 ||
        ssi->rx_count == SSI_FIFO_DEPTH) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    if ((chip->peripherals.reset_control & (RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI)) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    }
    if ((automatic ? (ss_ctrl & 0x31fu) != 0 :
         ((ss_ctrl & 0x31fu) != 0x300u && (ss_ctrl & 0x31fu) != 0x200u)) ||
        (oe_override != 0 && oe_override != 3) ||
        (chip->peripherals.pads_qspi[6] & 0x80u) != 0 ||
        (chip->peripherals.io_qspi_ctrl[3] & 0x1fu) != 0) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }

    if ((automatic || (ss_ctrl & 0x300u) == 0x200u) && chip->flash.image == NULL) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    status = rp2040_qspi_input(chip, 3, address, &level);
    if (status != RP2040_OK) {
        return status;
    }
    input = level ? 0xff : 0;
    if (automatic || (ss_ctrl & 0x300u) == 0x200u) {
        uint32_t sd0_ctrl = chip->peripherals.io_qspi_ctrl[2];
        uint32_t clk_ctrl = chip->peripherals.io_qspi_ctrl[0];
        unsigned sd0_oe = (sd0_ctrl >> 12) & 3u;
        unsigned sd0_out = (sd0_ctrl >> 8) & 3u;
        unsigned sd1_in = (chip->peripherals.io_qspi_ctrl[3] >> 16) & 3u;
        bool driven;
        bool quad_high = (chip->qspi_input_levels & 0x3cu) == 0x3cu;
        unsigned i;
        uint8_t output = (uint8_t)value;

        if ((sd0_ctrl & 0x1fu) != 0 || sd0_oe == 1 ||
            (clk_ctrl & 0x331fu) != 0 || (chip->peripherals.pads_qspi[1] & 0x80u) != 0) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        }
        if (!chip->qspi_inputs_configured) {
            return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
        }
        if ((chip->qspi_input_levels & 0x20u) == 0) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        }
        if ((chip->peripherals.pads_qspi[2] & 0x80u) != 0 || sd0_oe == 2) {
            output = (chip->qspi_input_levels & 4u) != 0 ? 0xff : 0;
        } else if (sd0_out == 1) {
            output = (uint8_t)~output;
        } else if (sd0_out >= 2) {
            output = sd0_out == 3 ? 0xff : 0;
        }
        for (i = 0; i < 4; ++i) {
            if ((chip->peripherals.pads_qspi[i + 2] & 0x80u) == 0) {
                quad_high = false;
            }
        }
        status = rp2040_flash_transfer(chip, output, quad_high, &input, &driven);
        if (status != RP2040_OK) {
            return rp2040_fault(chip, status, address);
        }
        if (driven) {
            if ((chip->peripherals.pads_qspi[3] & 0x40u) == 0) {
                input = 0;
            }
            if (sd1_in == 1) {
                input = (uint8_t)~input;
            } else if (sd1_in >= 2) {
                input = sd1_in == 3 ? 0xff : 0;
            }
        }
    }
    ssi->rx_fifo[(ssi->rx_head + ssi->rx_count) % SSI_FIFO_DEPTH] = input;
    ++ssi->rx_count;
    return RP2040_OK;
}

static rp2040_status queue_automatic(rp2040 *chip, uint32_t address, uint32_t value)
{
    rp2040_ssi_state *ssi = &chip->peripherals.ssi;
    uint32_t ss_ctrl = chip->peripherals.io_qspi_ctrl[1];
    unsigned oe = (ss_ctrl >> 12) & 3u;

    if (ssi->enabled == 0 || ssi->slave_enable == 0 || ssi->ctrlr0 != 0x70000 ||
        ssi->baud_rate < 2 || (ssi->baud_rate & 1u) != 0 ||
        ssi->tx_count == SSI_FIFO_DEPTH || (oe != 0 && oe != 3) ||
        (chip->peripherals.pads_qspi[6] & 0x80u) != 0 || chip->flash.image == NULL) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    if ((chip->peripherals.reset_control & (RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI)) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    }
    if (!chip->qspi_inputs_configured) {
        return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
    }
    if (!ssi->tx_active) {
        rp2040_flash_deselect(chip);
        ssi->tx_shift = (uint8_t)value;
        ssi->tx_clocks_remaining = ssi->baud_rate * 8u;
        ssi->tx_active = true;
    } else {
        ssi->tx_fifo[(ssi->tx_head + ssi->tx_count) % SSI_FIFO_DEPTH] = (uint8_t)value;
        ++ssi->tx_count;
    }
    return RP2040_OK;
}

static rp2040_status queue_quad_read(rp2040 *chip, uint32_t address, uint32_t value)
{
    rp2040_ssi_state *ssi = &chip->peripherals.ssi;
    if (ssi->enabled == 0 || ssi->slave_enable == 0 || ssi->tx_active ||
        ssi->ctrlr1 != 0 || ssi->spi_ctrlr0 != SSI_QUAD_READ_SPI_CTRLR0 ||
        ssi->baud_rate < 2 || (ssi->baud_rate & 1u) != 0 ||
        (chip->peripherals.io_qspi_ctrl[1] & 0x331fu) != 0 ||
        (chip->peripherals.pads_qspi[6] & 0x80u) != 0 || chip->flash.image == NULL ||
        chip->flash.quad_continuous) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    if ((chip->peripherals.reset_control & (RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI)) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    }
    if (ssi->tx_count == 0) {
        if (value != 0xebu) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        }
        ssi->tx_fifo[ssi->tx_head] = value;
        ssi->tx_count = 1;
        return RP2040_OK;
    }
    if (!chip->flash.status2_configured) {
        return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, address);
    }
    if (ssi->tx_count != 1 || ssi->rx_count == SSI_FIFO_DEPTH ||
        (chip->flash.status2 & 2u) == 0 || (value & 0x30u) != 0x20u ||
        (value >> 8) > RP2040_FLASH_SIZE - 4u ||
        !quad_pins_connected(chip)) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    rp2040_flash_deselect(chip);
    ssi->tx_head = (ssi->tx_head + 1) % SSI_FIFO_DEPTH;
    ssi->tx_count = 0;
    ssi->tx_shift = value;
    ssi->tx_clocks_remaining = ssi->baud_rate * 28u;
    ssi->tx_active = true;
    ssi->quad_active = true;
    return RP2040_OK;
}

rp2040_status rp2040_advance_ssi(rp2040 *chip, uint64_t cycles)
{
    rp2040_ssi_state *ssi;
    if (chip == NULL) {
        return RP2040_INVALID_ARGUMENT;
    }
    ssi = &chip->peripherals.ssi;
    while (ssi->tx_active && cycles != 0) {
        rp2040_status status;
        if (cycles < ssi->tx_clocks_remaining) {
            ssi->tx_clocks_remaining -= (uint32_t)cycles;
            break;
        }
        if (ssi->quad_active) {
            uint32_t input;
            status = rp2040_flash_quad_read(chip, ssi->tx_shift, &input);
            if (status == RP2040_OK) {
                ssi->rx_fifo[(ssi->rx_head + ssi->rx_count) % SSI_FIFO_DEPTH] = input;
                ++ssi->rx_count;
            } else {
                status = rp2040_fault(chip, status, RP2040_XIP_SSI_BASE + 0x60);
            }
        } else {
            status = transfer(chip, RP2040_XIP_SSI_BASE + 0x60, ssi->tx_shift, true);
        }
        if (status != RP2040_OK) {
            return status;
        }
        cycles -= ssi->tx_clocks_remaining;
        if (ssi->tx_count == 0) {
            ssi->tx_active = false;
            ssi->quad_active = false;
            ssi->tx_clocks_remaining = 0;
            rp2040_flash_deselect(chip);
        } else {
            ssi->tx_shift = ssi->tx_fifo[ssi->tx_head];
            ssi->tx_head = (ssi->tx_head + 1) % SSI_FIFO_DEPTH;
            --ssi->tx_count;
            ssi->tx_clocks_remaining = ssi->baud_rate * 8u;
        }
    }
    return RP2040_OK;
}

void rp2040_ssi_reset(rp2040 *chip)
{
    memset(&chip->peripherals.ssi, 0, sizeof(chip->peripherals.ssi));
    chip->peripherals.ssi.spi_ctrlr0 = 0x03000000;
    chip->flash.xip_read_ready = false;
}

rp2040_status rp2040_ssi_read32(rp2040 *chip, uint32_t address, uint32_t *value)
{
    rp2040_ssi_state *ssi = &chip->peripherals.ssi;
    switch (address - RP2040_XIP_SSI_BASE) {
    case 0x00: *value = ssi->ctrlr0; return RP2040_OK;
    case 0x04: *value = ssi->ctrlr1; return RP2040_OK;
    case 0x08: *value = ssi->enabled; return RP2040_OK;
    case 0x10: *value = ssi->slave_enable; return RP2040_OK;
    case 0x14: *value = ssi->baud_rate; return RP2040_OK;
    case 0xf0: *value = ssi->rx_sample_delay; return RP2040_OK;
    case 0xf4: *value = ssi->spi_ctrlr0; return RP2040_OK;
    case 0x20: *value = ssi->tx_count; return RP2040_OK;
    case 0x24: *value = ssi->rx_count; return RP2040_OK;
    case 0x48: *value = 0; return RP2040_OK;
    case 0x28:
        *value = (ssi->tx_active ? 0x01 : 0) |
                 (ssi->tx_count < SSI_FIFO_DEPTH ? 0x02 : 0) |
                 (ssi->tx_count == 0 ? 0x04 : 0) |
                 (ssi->rx_count != 0 ? 0x08 : 0) |
                 (ssi->rx_count == SSI_FIFO_DEPTH ? 0x10 : 0);
        return RP2040_OK;
    case 0x60:
        if (ssi->rx_count == 0) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        }
        *value = ssi->rx_fifo[ssi->rx_head];
        ssi->rx_head = (ssi->rx_head + 1) % SSI_FIFO_DEPTH;
        --ssi->rx_count;
        return RP2040_OK;
    default: return rp2040_fault(chip, RP2040_UNMAPPED_READ, address);
    }
}

rp2040_status rp2040_ssi_write32(rp2040 *chip, uint32_t address, uint32_t value)
{
    rp2040_ssi_state *ssi = &chip->peripherals.ssi;
    uint32_t *reg;
    uint32_t mask;
    chip->flash.xip_read_ready = false;
    switch (address - RP2040_XIP_SSI_BASE) {
    case 0x00: reg = &ssi->ctrlr0; mask = 0x017fffff; break;
    case 0x04: reg = &ssi->ctrlr1; mask = 0xffff; break;
    case 0x08:
        if (ssi->tx_active && (value & 1u) == 0) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        }
        ssi->enabled = value & 1u;
        if (ssi->enabled == 0) {
            ssi->tx_head = 0;
            ssi->tx_count = 0;
            ssi->rx_head = 0;
            ssi->rx_count = 0;
        }
        return RP2040_OK;
    case 0x10:
        if (ssi->tx_active && (value & 1u) != ssi->slave_enable) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        }
        ssi->slave_enable = value & 1u;
        return RP2040_OK;
    case 0x14: reg = &ssi->baud_rate; mask = 0xffff; break;
    case 0xf0: reg = &ssi->rx_sample_delay; mask = 0xff; break;
    case 0xf4: reg = &ssi->spi_ctrlr0; mask = 0xff07fb3f; break;
    case 0x60:
        if ((chip->peripherals.io_qspi_ctrl[1] & 0x31fu) == 0) {
            if (ssi->ctrlr0 == SSI_QUAD_READ_CTRLR0) {
                return queue_quad_read(chip, address, value);
            }
            return queue_automatic(chip, address, value);
        }
        return transfer(chip, address, value, false);
    default: return rp2040_fault(chip, RP2040_UNMAPPED_WRITE, address);
    }
    if (ssi->enabled != 0) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    *reg = value & mask;
    return RP2040_OK;
}
