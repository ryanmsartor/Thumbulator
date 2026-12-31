// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#include "ssd1306grey_identity.h"
#include <stdint.h>
#include <stdio.h>

bool tetracheilostoma_ssd1306grey_supported(const char *root, const char *import_path)
{
    /* The original local driver and its staged, decorator-normalized form.
     * These non-security fingerprints do not imply support for other versions. */
    static const uint64_t hashes[] = {
        UINT64_C(0xaa13401c3c720ab8), UINT64_C(0x5a94d9e913c02514)
    };
    char path[1024];
    unsigned char bytes[4096];
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t total = 0, count;
    if (!root || !import_path) return false;
    int written = snprintf(path, sizeof(path), "%s%s/ssd1306grey.py", root, import_path);
    if (written < 0 || (size_t)written >= sizeof(path)) return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    while ((count = fread(bytes, 1, sizeof(bytes), file)) != 0) {
        total += count;
        if (total > 13786) break;
        for (size_t i = 0; i < count; ++i) hash = (hash ^ bytes[i]) * UINT64_C(1099511628211);
    }
    bool valid = !ferror(file) && total == 13786 && (hash == hashes[0] || hash == hashes[1]);
    fclose(file);
    return valid;
}
