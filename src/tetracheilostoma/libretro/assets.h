// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_LIBRETRO_ASSETS_H
#define THUMBULATOR_LIBRETRO_ASSETS_H

#include <stddef.h>
#include <stdint.h>

enum { THUMBULATOR_DEFAULT_FONT_SIZE = 480 };
enum { THUMBULATOR_SMALL_FONT_SIZE = 288 };
enum { THUMBULATOR_LARGE_FONT_SIZE = 768 };

/* Preferred asset path: <system directory>/thumby/<name>. */
int thumbulator_libretro_asset_path(const char *system_dir, const char *name, char *path, size_t capacity);
/* Compatibility fallback path: <system directory>/<name>. */
int thumbulator_libretro_system_path(const char *system_dir, const char *name, char *path, size_t capacity);
int thumbulator_libretro_read_font(const char *path, uint8_t font[THUMBULATOR_DEFAULT_FONT_SIZE]);
void thumbulator_libretro_builtin_font(uint8_t font[THUMBULATOR_DEFAULT_FONT_SIZE]);
int thumbulator_libretro_read_small_font(const char *path, uint8_t font[THUMBULATOR_SMALL_FONT_SIZE]);
void thumbulator_libretro_builtin_small_font(uint8_t font[THUMBULATOR_SMALL_FONT_SIZE]);
int thumbulator_libretro_read_large_font(const char *path, uint8_t font[THUMBULATOR_LARGE_FONT_SIZE]);
void thumbulator_libretro_builtin_large_font(uint8_t font[THUMBULATOR_LARGE_FONT_SIZE]);

#endif
