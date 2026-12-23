// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

#include <string.h>

#define SSI_FIFO_DEPTH 16u

static rp2040_status transfer_deselected(rp2040 *chip, uint32_t address)
{
    rp2040_ssi_state *ssi = &chip->peripherals.ssi;
    uint32_t ss_ctrl = chip->peripherals.io_qspi_ctrl[1];
    unsigned oe_override = (ss_ctrl >> 12) & 3u;
    bool level;
    rp2040_status status;

    if (ssi->enabled == 0 || ssi->slave_enable == 0 ||
        ssi->ctrlr0 != 0x70000 || ssi->baud_rate < 2 || (ssi->baud_rate & 1u) != 0 ||
        ssi->rx_count == SSI_FIFO_DEPTH) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    if ((chip->peripherals.reset_control & (RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI)) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    }
    if ((ss_ctrl & 0x31fu) != 0x300u || (oe_override != 0 && oe_override != 3) ||
        (chip->peripherals.pads_qspi[6] & 0x80u) != 0 ||
        (chip->peripherals.io_qspi_ctrl[3] & 0x1fu) != 0) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    status = rp2040_qspi_input(chip, 3, address, &level);
    if (status != RP2040_OK) {
        return status;
    }
    ssi->rx_fifo[(ssi->rx_head + ssi->rx_count) % SSI_FIFO_DEPTH] = level ? 0xff : 0;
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
    case 0x60: return transfer_deselected(chip, address);
    default: return rp2040_fault(chip, RP2040_UNMAPPED_WRITE, address);
    }
    if (ssi->enabled != 0) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    *reg = value & mask;
    return RP2040_OK;
}
