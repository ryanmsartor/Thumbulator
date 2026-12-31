// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef TETRACHEILOSTOMA_SSD1306GREY_IDENTITY_H
#define TETRACHEILOSTOMA_SSD1306GREY_IDENTITY_H
#include <stdbool.h>

/* Only replace known versions of the driver, not unrelated modules with the same name. */
bool tetracheilostoma_ssd1306grey_supported(const char *root, const char *import_path);
#endif
