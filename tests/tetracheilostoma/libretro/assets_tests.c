// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "assets.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(void)
{
    char path[128], temporary[] = "/tmp/thumbulator-font-XXXXXX";
    uint8_t font[THUMBULATOR_DEFAULT_FONT_SIZE], bytes[THUMBULATOR_DEFAULT_FONT_SIZE + 1] = { 0 };
    int fd;
    CHECK(thumbulator_libretro_asset_path("/system", "font5x7.bin", path, sizeof(path)) == 0);
    CHECK(strcmp(path, "/system/thumbulator/font5x7.bin") == 0);
    CHECK(thumbulator_libretro_asset_path("/system", "../font", path, sizeof(path)) == EINVAL);
    CHECK(thumbulator_libretro_asset_path("/system", "font", path, 4) == ENAMETOOLONG);
    fd = mkstemp(temporary);
    CHECK(fd >= 0);
    bytes[10] = 123;
    CHECK(write(fd, bytes, THUMBULATOR_DEFAULT_FONT_SIZE) == THUMBULATOR_DEFAULT_FONT_SIZE);
    CHECK(thumbulator_libretro_read_font(temporary, font) == 0 && font[10] == 123);
    CHECK(write(fd, bytes, 1) == 1);
    CHECK(thumbulator_libretro_read_font(temporary, font) == EINVAL);
    CHECK(close(fd) == 0 && unlink(temporary) == 0);
    CHECK(thumbulator_libretro_read_font(temporary, font) == ENOENT);
    return 0;
}
