// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_FONT_ASSETS_H
#define THUMBULATOR_NATIVE_FONT_ASSETS_H

#include "runtime.h"

bool thumbulator_native_fonts_size(const thumbulator_native_font *fonts, size_t count, size_t *size);
void thumbulator_native_fonts_copy(thumbulator_native_font *destination,
                                  const thumbulator_native_font *fonts, size_t count);

#endif
