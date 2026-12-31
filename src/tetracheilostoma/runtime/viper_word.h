// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef TETRACHEILOSTOMA_VIPER_WORD_H
#define TETRACHEILOSTOMA_VIPER_WORD_H

#include <stdbool.h>
#include <stdint.h>

/* Raw RP2040 register bits. Signedness affects interpretation and right shift. */
uint32_t tetracheilostoma_viper_lshift(uint32_t value, uint32_t count);
uint32_t tetracheilostoma_viper_rshift(uint32_t value, uint32_t count, bool is_unsigned);
int64_t tetracheilostoma_viper_signed(uint32_t value);

#endif
