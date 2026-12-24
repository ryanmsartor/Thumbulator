// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_FONT_ASSETS_H
#define TETRACHEILOSTOMA_FONT_ASSETS_H

#include "runtime.h"

bool tetracheilostoma_fonts_size(const tetracheilostoma_font *fonts, size_t count, size_t *size);
void tetracheilostoma_fonts_copy(tetracheilostoma_font *destination,
                                  const tetracheilostoma_font *fonts, size_t count);

#endif
