// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "firmware_files.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(int argc, char **argv)
{
    uint8_t rom[RP2040_BOOTROM_SIZE], original[RP2040_BOOTROM_SIZE];
    FILE *file;
    CHECK(argc == 4);
    memset(rom, 0x5a, sizeof(rom));
    memcpy(original, rom, sizeof(rom));
    CHECK(thumbulator_read_bootrom(NULL, rom) == EINVAL);
    CHECK(thumbulator_read_bootrom(argv[1], NULL) == EINVAL);
    CHECK(thumbulator_read_bootrom(argv[2], rom) == EINVAL);
    CHECK(memcmp(rom, original, sizeof(rom)) == 0);
    CHECK(thumbulator_read_bootrom(argv[3], rom) == EINVAL);
    CHECK(memcmp(rom, original, sizeof(rom)) == 0);
    CHECK(thumbulator_read_bootrom(argv[1], rom) == 0);
    file = fopen(argv[1], "rb");
    CHECK(file != NULL && fread(original, 1, sizeof(original), file) == sizeof(original));
    CHECK(fclose(file) == 0 && memcmp(rom, original, sizeof(rom)) == 0);
    return 0;
}
