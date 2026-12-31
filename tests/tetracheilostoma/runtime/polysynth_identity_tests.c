// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#define _POSIX_C_SOURCE 200809L
#include "polysynth_identity.h"
#include "source_compat.h"
#include "../file_helpers.h"
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
int main(int argc, char **argv)
{
    char root[] = "/tmp/tetra-poly-identity-XXXXXX", dir[128], path[160];
    CHECK(argc > 1 && mkdtemp(root) != NULL);
    CHECK(snprintf(dir, sizeof(dir), "%s/AnotherGame", root) < (int)sizeof(dir));
    CHECK(mkdir(dir, 0700) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/polysynth.py", dir) < (int)sizeof(path));
    CHECK(!tetracheilostoma_polysynth_supported(root, "/AnotherGame"));
    for (int i = 1; i < argc; ++i) {
        size_t length, normalized_length;
        unsigned char *source = read_file(argv[i], &length);
        CHECK(source != NULL);
        char *normalized = tetracheilostoma_source_strip_emit_decorators((const char *)source, length, &normalized_length);
        CHECK(normalized != NULL);
        FILE *file = fopen(path, "wb");
        CHECK(file != NULL && fwrite(normalized, 1, normalized_length, file) == normalized_length && fclose(file) == 0);
        CHECK(tetracheilostoma_polysynth_supported(root, "/AnotherGame"));
        file = fopen(path, "r+b");
        CHECK(file != NULL);
        int first = fgetc(file);
        CHECK(first != EOF && fseek(file, 0, SEEK_SET) == 0 && fputc(first ^ 1, file) != EOF && fclose(file) == 0);
        CHECK(!tetracheilostoma_polysynth_supported(root, "/AnotherGame"));
        free(normalized); free(source);
    }
    CHECK(unlink(path) == 0 && rmdir(dir) == 0 && rmdir(root) == 0);
    return 0;
}
