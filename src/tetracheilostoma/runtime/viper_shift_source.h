// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef TETRACHEILOSTOMA_VIPER_SHIFT_SOURCE_H
#define TETRACHEILOSTOMA_VIPER_SHIFT_SOURCE_H
#include <stddef.h>

char *tetracheilostoma_viper_shift_source(const char *original, size_t original_length,
                                          const char *normalized, size_t normalized_length,
                                          size_t *result_length);
#endif
