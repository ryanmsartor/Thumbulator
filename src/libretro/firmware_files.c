// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "firmware_files.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

int thumbulator_read_bootrom(const char *path, uint8_t rom[RP2040_BOOTROM_SIZE])
{
    uint8_t bytes[RP2040_BOOTROM_SIZE + 1];
    FILE *file;
    size_t count;
    int error = 0;
    if (path == NULL || rom == NULL) return EINVAL;
    file = fopen(path, "rb");
    if (file == NULL) return errno != 0 ? errno : EIO;
    errno = 0;
    count = fread(bytes, 1, sizeof(bytes), file);
    if (ferror(file)) error = errno != 0 ? errno : EIO;
    else if (count != RP2040_BOOTROM_SIZE) error = EINVAL;
    if (fclose(file) != 0 && error == 0) error = errno != 0 ? errno : EIO;
    if (error == 0) memcpy(rom, bytes, RP2040_BOOTROM_SIZE);
    return error;
}
