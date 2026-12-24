// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "font_assets.h"
#include <string.h>

bool thumbulator_native_fonts_size(const thumbulator_native_font *fonts, size_t count, size_t *size)
{
    size_t i, j, total;
    if (size == NULL || (count != 0 && fonts == NULL) || count > SIZE_MAX / sizeof(*fonts)) return false;
    total = count * sizeof(*fonts);
    for (i = 0; i < count; ++i) {
        size_t path_length;
        if (fonts[i].path == NULL || fonts[i].path[0] == '\0' || fonts[i].data == NULL || fonts[i].length == 0)
            return false;
        path_length = strlen(fonts[i].path);
        if (path_length >= SIZE_MAX - total) return false;
        total += path_length + 1;
        if (fonts[i].length > SIZE_MAX - total) return false;
        total += fonts[i].length;
        for (j = 0; j < i; ++j)
            if (strcmp(fonts[i].path, fonts[j].path) == 0) return false;
    }
    *size = total;
    return true;
}

void thumbulator_native_fonts_copy(thumbulator_native_font *destination,
                                  const thumbulator_native_font *fonts, size_t count)
{
    size_t i;
    unsigned char *next = (unsigned char *)(destination + count);
    for (i = 0; i < count; ++i) {
        size_t path_length = strlen(fonts[i].path) + 1;
        destination[i].path = (char *)next;
        memcpy(next, fonts[i].path, path_length);
        next += path_length;
        destination[i].data = next;
        destination[i].length = fonts[i].length;
        memcpy(next, fonts[i].data, fonts[i].length);
        next += fonts[i].length;
    }
}
