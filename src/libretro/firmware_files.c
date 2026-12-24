// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "firmware_files.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

static int read_exact(const char *path, uint8_t *destination, size_t size)
{
    FILE *file;
    size_t count;
    int error = 0;
    if (path == NULL || destination == NULL) return EINVAL;
    file = fopen(path, "rb");
    if (file == NULL) return errno != 0 ? errno : EIO;
    errno = 0;
    count = fread(destination, 1, size, file);
    if (ferror(file)) error = errno != 0 ? errno : EIO;
    else if (count != size) error = EINVAL;
    else if (fgetc(file) != EOF) error = EINVAL;
    else if (ferror(file)) error = errno != 0 ? errno : EIO;
    if (fclose(file) != 0 && error == 0) error = errno != 0 ? errno : EIO;
    return error;
}

int thumbulator_read_bootrom(const char *path, uint8_t rom[RP2040_BOOTROM_SIZE])
{
    uint8_t bytes[RP2040_BOOTROM_SIZE];
    int error;
    if (rom == NULL) return EINVAL;
    error = read_exact(path, bytes, sizeof(bytes));
    if (error == 0) memcpy(rom, bytes, sizeof(bytes));
    return error;
}

int thumbulator_read_uf2(const char *path, uint8_t uf2[RP2040_FLASH_SIZE * 2])
{
    return read_exact(path, uf2, RP2040_FLASH_SIZE * 2);
}
