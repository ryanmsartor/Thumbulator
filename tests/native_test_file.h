// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_TEST_FILE_H
#define THUMBULATOR_NATIVE_TEST_FILE_H

#include <stdio.h>
#include <stdlib.h>

static unsigned char *read_file(const char *path, size_t *length)
{
    FILE *file = fopen(path, "rb");
    unsigned char *data;
    long size;
    size_t read_count;
    if (file == NULL) return NULL;
    if (fseek(file, 0, SEEK_END) != 0 || (size = ftell(file)) < 0 ||
        size > 1024 * 1024 || fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return NULL;
    }
    data = malloc(size == 0 ? 1 : (size_t)size);
    if (data == NULL) {
        fclose(file);
        return NULL;
    }
    read_count = fread(data, 1, (size_t)size, file);
    if (fclose(file) != 0 || read_count != (size_t)size) {
        free(data);
        return NULL;
    }
    *length = (size_t)size;
    return data;
}

#endif
