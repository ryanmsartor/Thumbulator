// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

#include <string.h>

void rp2040_divider_reset(rp2040 *chip)
{
    rp2040_divider_state *divider = &chip->peripherals.divider;
    memset(divider, 0, sizeof(*divider));
    divider->quotient_valid = true;
    divider->remainder_valid = true;
}

rp2040_status rp2040_divider_read32(rp2040 *chip, uint32_t address, uint32_t *value)
{
    rp2040_divider_state *divider = &chip->peripherals.divider;
    switch (address - RP2040_SIO_BASE) {
    case 0x60:
    case 0x68:
        *value = divider->dividend;
        return RP2040_OK;
    case 0x64:
    case 0x6c:
        *value = divider->divisor;
        return RP2040_OK;
    case 0x70:
        if (divider->cycles_remaining != 0 || !divider->quotient_valid) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        }
        *value = divider->quotient;
        divider->dirty = false;
        return RP2040_OK;
    case 0x74:
        if (divider->cycles_remaining != 0 || !divider->remainder_valid) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        }
        *value = divider->remainder;
        return RP2040_OK;
    case 0x78:
        *value = (divider->cycles_remaining == 0 ? 1u : 0u) | (divider->dirty ? 2u : 0u);
        return RP2040_OK;
    default:
        return rp2040_fault(chip, RP2040_UNMAPPED_READ, address);
    }
}

rp2040_status rp2040_divider_write32(rp2040 *chip, uint32_t address, uint32_t value)
{
    rp2040_divider_state *divider = &chip->peripherals.divider;
    switch (address - RP2040_SIO_BASE) {
    case 0x60:
    case 0x68:
        divider->dividend = value;
        break;
    case 0x64:
    case 0x6c:
        divider->divisor = value;
        break;
    case 0x70:
        divider->quotient = value;
        divider->quotient_valid = true;
        divider->cycles_remaining = 0;
        divider->dirty = true;
        return RP2040_OK;
    case 0x74:
        divider->remainder = value;
        divider->remainder_valid = true;
        divider->cycles_remaining = 0;
        divider->dirty = true;
        return RP2040_OK;
    default:
        return rp2040_fault(chip, RP2040_UNMAPPED_WRITE, address);
    }
    divider->signed_mode = (address & 8u) != 0;
    divider->cycles_remaining = 8;
    divider->dirty = true;
    divider->quotient_valid = false;
    divider->remainder_valid = false;
    return RP2040_OK;
}

static void advance_divider(rp2040_divider_state *divider, uint64_t cycles)
{
    uint32_t dividend;
    uint32_t divisor;
    uint32_t quotient;
    uint32_t remainder;
    bool negative_dividend;
    bool negative_divisor;

    if (divider->cycles_remaining == 0) {
        return;
    }
    if (cycles < divider->cycles_remaining) {
        divider->cycles_remaining -= (unsigned)cycles;
        return;
    }
    divider->cycles_remaining = 0;
    if (divider->divisor == 0) {
        return;
    }
    negative_dividend = divider->signed_mode && (divider->dividend & UINT32_C(0x80000000)) != 0;
    negative_divisor = divider->signed_mode && (divider->divisor & UINT32_C(0x80000000)) != 0;
    dividend = negative_dividend ? 0u - divider->dividend : divider->dividend;
    divisor = negative_divisor ? 0u - divider->divisor : divider->divisor;
    quotient = dividend / divisor;
    remainder = dividend % divisor;
    divider->quotient = negative_dividend != negative_divisor ? 0u - quotient : quotient;
    divider->remainder = negative_dividend ? 0u - remainder : remainder;
    divider->quotient_valid = true;
    divider->remainder_valid = true;
}

rp2040_status rp2040_advance_divider(rp2040 *chip, uint64_t cycles)
{
    if (chip == NULL) return RP2040_INVALID_ARGUMENT;
    advance_divider(&chip->peripherals.divider, cycles);
    if (chip->experimental_multicore) advance_divider(&chip->core1_divider, cycles);
    return RP2040_OK;
}
