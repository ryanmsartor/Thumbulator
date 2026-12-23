// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_RP2040_INTERNAL_H
#define THUMBULATOR_RP2040_INTERNAL_H

#include "rp2040.h"

enum {
    REG_SP = 13,
    REG_LR = 14,
    REG_PC = 15
};

rp2040_status rp2040_fault(rp2040 *chip, rp2040_status status, uint32_t address);
rp2040_status rp2040_read16(rp2040 *chip, uint32_t address, uint16_t *value);
rp2040_status rp2040_write16(rp2040 *chip, uint32_t address, uint16_t value);
rp2040_status rp2040_qspi_input(rp2040 *chip, unsigned pin, uint32_t address, bool *level);
void rp2040_ssi_reset(rp2040 *chip);
rp2040_status rp2040_ssi_read32(rp2040 *chip, uint32_t address, uint32_t *value);
rp2040_status rp2040_ssi_write32(rp2040 *chip, uint32_t address, uint32_t value);

#endif
