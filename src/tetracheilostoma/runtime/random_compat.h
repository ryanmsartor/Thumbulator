// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_RANDOM_COMPAT_H
#define TETRACHEILOSTOMA_RANDOM_COMPAT_H

#include <stdint.h>

void tetracheilostoma_random_seed(uint64_t seed);
unsigned long tetracheilostoma_mp_random_seed(void);

#endif
