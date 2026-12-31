// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#include "polysynth_identity.h"
#include <stdint.h>
#include <stdio.h>

bool tetracheilostoma_polysynth_supported(const char *root, const char *import_path)
{
    /* Fingerprints cover normalized library sources, not game entrypoints. */
    static const struct { size_t length; uint64_t hash; } supported[] = {
        { 20856, UINT64_C(0x16adb56a7de95529) },
        { 20855, UINT64_C(0xb96365d12a12c7b9) },
        { 17357, UINT64_C(0x5229701a01898a6f) }
    };
    char path[1024];
    unsigned char buffer[4096];
    uint64_t hash = UINT64_C(14695981039346656037);
    size_t total = 0, n;
    int written;
    FILE *file;
    if (!root || !import_path) return false;
    written = snprintf(path, sizeof(path), "%s%s/polysynth.py", root, import_path);
    if (written < 0 || (size_t)written >= sizeof(path)) return false;
    file = fopen(path, "rb");
    if (!file) return false;
    while ((n = fread(buffer, 1, sizeof(buffer), file)) != 0) {
        total += n;
        if (total > 20856) break;
        for (size_t i = 0; i < n; ++i) { hash ^= buffer[i]; hash *= UINT64_C(1099511628211); }
    }
    bool valid = false;
    if (!ferror(file)) for (size_t i = 0; i < sizeof(supported) / sizeof(supported[0]); ++i)
        if (total == supported[i].length && hash == supported[i].hash) { valid = true; break; }
    fclose(file);
    return valid;
}
