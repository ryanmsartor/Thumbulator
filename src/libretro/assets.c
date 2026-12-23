// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "assets.h"
#include <errno.h>
#include <stdio.h>
#include <string.h>

int thumbulator_libretro_asset_path(const char *system_dir, const char *name, char *path, size_t capacity)
{
    int written;
    if (system_dir == NULL || system_dir[0] == '\0' || name == NULL || name[0] == '\0' ||
        strchr(name, '/') != NULL || strcmp(name, ".") == 0 || strcmp(name, "..") == 0 ||
        path == NULL || capacity == 0)
        return EINVAL;
    written = snprintf(path, capacity, "%s/thumbulator/%s", system_dir, name);
    if (written < 0 || (size_t)written >= capacity) return ENAMETOOLONG;
    return 0;
}

int thumbulator_libretro_read_font(const char *path, uint8_t font[THUMBULATOR_DEFAULT_FONT_SIZE])
{
    uint8_t bytes[THUMBULATOR_DEFAULT_FONT_SIZE + 1];
    FILE *file;
    size_t count;
    int error = 0;
    if (path == NULL || font == NULL) return EINVAL;
    file = fopen(path, "rb");
    if (file == NULL) return errno;
    errno = 0;
    count = fread(bytes, 1, sizeof(bytes), file);
    if (ferror(file)) error = errno != 0 ? errno : EIO;
    else if (count != THUMBULATOR_DEFAULT_FONT_SIZE) error = EINVAL;
    if (fclose(file) != 0 && error == 0) error = errno;
    if (error == 0) memcpy(font, bytes, THUMBULATOR_DEFAULT_FONT_SIZE);
    return error;
}
