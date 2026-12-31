// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#define _POSIX_C_SOURCE 200809L
#include "ssd1306grey_identity.h"
#include "source_compat.h"
#include "../file_helpers.h"
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)
static int write_file(const char *path, const void *data, size_t length)
{
    FILE *file = fopen(path, "wb");
    CHECK(file != NULL);
    CHECK(fwrite(data, 1, length, file) == length && fclose(file) == 0);
    return 0;
}
int main(int argc, char **argv)
{
    char root[] = "/tmp/tetra-grey-identity-XXXXXX", dir[128], path[160];
    size_t length, normalized_length;
    CHECK(argc == 2 && mkdtemp(root) != NULL);
    CHECK(snprintf(dir, sizeof(dir), "%s/AnotherGame", root) < (int)sizeof(dir));
    CHECK(mkdir(dir, 0700) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/ssd1306grey.py", dir) < (int)sizeof(path));
    CHECK(!tetracheilostoma_ssd1306grey_supported(root, "/AnotherGame"));
    unsigned char *source = read_file(argv[1], &length);
    CHECK(source != NULL && write_file(path, source, length) == 0);
    CHECK(tetracheilostoma_ssd1306grey_supported(root, "/AnotherGame"));
    char *normalized = tetracheilostoma_source_strip_emit_decorators((char *)source, length, &normalized_length);
    CHECK(normalized != NULL && write_file(path, normalized, normalized_length) == 0);
    CHECK(tetracheilostoma_ssd1306grey_supported(root, "/AnotherGame"));
    normalized[0] ^= 1;
    CHECK(write_file(path, normalized, normalized_length) == 0);
    CHECK(!tetracheilostoma_ssd1306grey_supported(root, "/AnotherGame"));
    free(source); free(normalized);
    CHECK(unlink(path) == 0 && rmdir(dir) == 0 && rmdir(root) == 0);
    return 0;
}
