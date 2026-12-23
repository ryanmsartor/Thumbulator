// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

#include <string.h>

#define SSI_FIFO_DEPTH 16u

static rp2040_status transfer(rp2040 *chip, uint32_t address, uint32_t value)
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
    if (((ss_ctrl & 0x31fu) != 0x300u && (ss_ctrl & 0x31fu) != 0x200u) ||
        (oe_override != 0 && oe_override != 3) ||
        (chip->peripherals.pads_qspi[6] & 0x80u) != 0 ||
        (chip->peripherals.io_qspi_ctrl[3] & 0x1fu) != 0) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }

    if ((ss_ctrl & 0x300u) == 0x200u && chip->flash.image == NULL) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    status = rp2040_qspi_input(chip, 3, address, &level);
    if (status != RP2040_OK) {
        return status;
    }
    input = level ? 0xff : 0;
    if ((ss_ctrl & 0x300u) == 0x200u) {
        uint32_t sd0_ctrl = chip->peripherals.io_qspi_ctrl[2];
        uint32_t clk_ctrl = chip->peripherals.io_qspi_ctrl[0];
        unsigned sd0_oe = (sd0_ctrl >> 12) & 3u;
        unsigned sd0_out = (sd0_ctrl >> 8) & 3u;
        unsigned sd1_in = (chip->peripherals.io_qspi_ctrl[3] >> 16) & 3u;
        bool driven;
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
        status = rp2040_flash_transfer(chip, output, &input, &driven);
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

void rp2040_ssi_reset(rp2040 *chip)
{
    memset(&chip->peripherals.ssi, 0, sizeof(chip->peripherals.ssi));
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
    case 0x20: *value = 0; return RP2040_OK;
    case 0x24: *value = ssi->rx_count; return RP2040_OK;
    case 0x48: *value = 0; return RP2040_OK;
    case 0x28:
        *value = 0x06 | (ssi->rx_count != 0 ? 0x08 : 0) |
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
    switch (address - RP2040_XIP_SSI_BASE) {
    case 0x00: reg = &ssi->ctrlr0; mask = 0x017fffff; break;
    case 0x04: reg = &ssi->ctrlr1; mask = 0xffff; break;
    case 0x08:
        ssi->enabled = value & 1u;
        if (ssi->enabled == 0) {
            ssi->rx_head = 0;
            ssi->rx_count = 0;
        }
        return RP2040_OK;
    case 0x10: ssi->slave_enable = value & 1u; return RP2040_OK;
    case 0x14: reg = &ssi->baud_rate; mask = 0xffff; break;
    case 0xf0: reg = &ssi->rx_sample_delay; mask = 0xff; break;
    case 0x60: return transfer(chip, address, value);
    default: return rp2040_fault(chip, RP2040_UNMAPPED_WRITE, address);
    }
    if (ssi->enabled != 0) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    *reg = value & mask;
    return RP2040_OK;
}
