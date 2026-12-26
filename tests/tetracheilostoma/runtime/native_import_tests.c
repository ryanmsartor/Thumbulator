// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "runtime.h"
#include "worker_files.h"

#include <stdio.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(void)
{
    static const char package_init[] = "from .helpers import answer\n";
    static const char helpers[] =
        "from .nested import plus\n"
        "@micropython.native\n"
        "def answer():\n"
        "    return plus(19, 23)\n";
    static const char nested[] =
        "@micropython.native\n"
        "def plus(left, right):\n"
        "    return left + right\n";
    static const tetracheilostoma_process_file files[] = {
        { "pkg/__init__.py", (const uint8_t *)package_init, sizeof(package_init) - 1 },
        { "pkg/helpers.py", (const uint8_t *)helpers, sizeof(helpers) - 1 },
        { "pkg/nested.py", (const uint8_t *)nested, sizeof(nested) - 1 },
    };
    tetracheilostoma_process_start start = { .name = "game.py", .files = files,
                                               .file_count = sizeof(files) / sizeof(files[0]) };
    thumby_framebuffer buffer;
    tetracheilostoma_config config = { .framebuffer = &buffer };
    char directory[64];
    tetracheilostoma_status status;
    CHECK(tetracheilostoma_worker_files_stage(&start, directory, sizeof(directory)) == 0);
    config.filesystem_root = directory;
    status = tetracheilostoma_run(&config, "import pkg\nassert pkg.answer() == 42\n");
    tetracheilostoma_worker_files_remove(&start, directory);
    CHECK(status == TETRACHEILOSTOMA_OK);
    return 0;
}
