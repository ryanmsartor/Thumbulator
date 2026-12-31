// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef TETRACHEILOSTOMA_POLYSYNTH_IDENTITY_H
#define TETRACHEILOSTOMA_POLYSYNTH_IDENTITY_H
#include <stdbool.h>

/* Match known normalized polysynth libraries before providing their PIO adapter. */
bool tetracheilostoma_polysynth_supported(const char *root, const char *import_path);
#endif
