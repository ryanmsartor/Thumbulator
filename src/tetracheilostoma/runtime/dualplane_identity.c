// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#include "dualplane_identity.h"
#include <stdint.h>
#include <stdio.h>

bool tetracheilostoma_dualplane_supported(const char *root, const char *import_path)
{
    /* Known original and normalized driver versions, not arbitrary display.py files. */
    char path[1024];
    unsigned char bytes[4096];
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t total = 0, n;
    if (!root || !import_path) return false;
    int written = snprintf(path, sizeof(path), "%s%s/display.py", root, import_path);
    if (written < 0 || (size_t)written >= sizeof(path)) return false;
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    while ((n = fread(bytes, 1, sizeof(bytes), file)) != 0) {
        total += n;
        if (total > 18786) break;
        for (size_t i = 0; i < n; ++i) hash = (hash ^ bytes[i]) * UINT64_C(1099511628211);
    }
    bool supported = !ferror(file) &&
                     ((total == 18742 && (hash == UINT64_C(0x9b2f7eaba0cb7692) ||
                                          hash == UINT64_C(0x1764fdad14f9fb33))) ||
                      (total == 18786 && hash == UINT64_C(0x7671793a17bf458f)));
    fclose(file);
    return supported;
}
