// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#include "viper_word.h"

/* ARM register shifts use the low byte of the count, including when it is
 * negative. Handle boundaries before shifting to avoid C undefined behavior. */
uint32_t tetracheilostoma_viper_lshift(uint32_t value, uint32_t count)
{
    count &= 255;
    if (count >= 32) return 0;
    return value << count;
}

uint32_t tetracheilostoma_viper_rshift(uint32_t value, uint32_t count, bool is_unsigned)
{
    count &= 255;
    uint32_t extension = !is_unsigned && (value & UINT32_C(0x80000000)) ? UINT32_MAX : 0;
    if (count == 0) return value;
    if (count >= 32) return extension;
    return (value >> count) | (extension << (32 - count));
}

int64_t tetracheilostoma_viper_signed(uint32_t value)
{
    return (int64_t)value - ((value & UINT32_C(0x80000000)) ? INT64_C(4294967296) : 0);
}
