#include "rp2040_internal.h"

#include <string.h>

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
    case 0x20:
    case 0x24:
    case 0x48: *value = 0; return RP2040_OK;
    case 0x28: *value = 0x06; return RP2040_OK;
    case 0x60: return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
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
    case 0x08: ssi->enabled = value & 1u; return RP2040_OK;
    case 0x10: ssi->slave_enable = value & 1u; return RP2040_OK;
    case 0x14: reg = &ssi->baud_rate; mask = 0xffff; break;
    case 0x60: return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    default: return rp2040_fault(chip, RP2040_UNMAPPED_WRITE, address);
    }
    if (ssi->enabled != 0) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
    }
    *reg = value & mask;
    return RP2040_OK;
}
