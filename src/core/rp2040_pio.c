// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

#include <string.h>

void rp2040_pio_reset(rp2040 *chip, unsigned pio)
{
    memset(chip->peripherals.pio_instruction_valid[pio], 0,
           sizeof(chip->peripherals.pio_instruction_valid[pio]));
}

rp2040_status rp2040_pio_write_instruction(rp2040 *chip, uint32_t address, uint32_t value)
{
    unsigned pio = address >= RP2040_PIO1_BASE ? 1u : 0u;
    uint32_t base = pio ? RP2040_PIO1_BASE : RP2040_PIO0_BASE;
    unsigned index = (address - base - 0x48u) / 4u;
    uint32_t reset = pio ? RP2040_RESET_PIO1 : RP2040_RESET_PIO0;
    if ((chip->peripherals.reset_control & reset) != 0) {
        return rp2040_fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
    }
    chip->peripherals.pio_instruction[pio][index] = (uint16_t)value;
    chip->peripherals.pio_instruction_valid[pio][index] = true;
    return RP2040_OK;
}
