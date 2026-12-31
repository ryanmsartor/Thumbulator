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
        "    return left + right\n"
        "@micropython.viper\n"
        "def read(data:ptr8):\n"
        "    return data[0], data[-1], data[1]\n"
        "@micropython.viper\n"
        "def shifted(y:int):\n"
        "    return (1 << y)\n";
    static const char executed[] =
        "@micropython.viper\n"
        "def dynamic_shift(y:int):\n"
        "    return (1 << y - 32)\n";
    static const tetracheilostoma_process_file files[] = {
        { "pkg/__init__.py", (const uint8_t *)package_init, sizeof(package_init) - 1 },
        { "pkg/helpers.py", (const uint8_t *)helpers, sizeof(helpers) - 1 },
        { "pkg/nested.py", (const uint8_t *)nested, sizeof(nested) - 1 },
        { "dynamic.py", (const uint8_t *)executed, sizeof(executed) - 1 },
    };
    tetracheilostoma_process_start start = { .name = "game.py", .files = files,
                                               .file_count = sizeof(files) / sizeof(files[0]) };
    thumby_framebuffer buffer;
    tetracheilostoma_config config = { .framebuffer = &buffer };
    char directory[64];
    tetracheilostoma_status status;
    CHECK(tetracheilostoma_worker_files_stage(&start, directory, sizeof(directory)) == 0);
    config.filesystem_root = directory;
    status = tetracheilostoma_run(&config, "@micropython.viper\n"
                                "def direct(a:ptr8, b:ptr16, c:ptr32):\n"
                                "    return a[-1], a[1], b[0], c[0]\n"
                                "assert direct(bytearray([1]), bytearray([1, 2]), bytearray([3, 0, 0, 0])) == (0, 0, 513, 3)\n"
                                "try:\n"
                                "    ptr8(bytearray(1))[-1] = 1\n"
                                "    assert False\n"
                                "except IndexError:\n"
                                "    pass\n"
                                "import pkg\nassert pkg.answer() == 42\n"
                                "from pkg.nested import read, shifted\n"
                                "assert read(bytearray([9])) == (9, 0, 0)\n"
                                "assert shifted(-1) == 0 and shifted(256) == 1\n"
                                "exec(open('dynamic.py').read())\n"
                                "assert dynamic_shift(31) == 0 and dynamic_shift(32) == 1\n"
                                "@micropython.viper\n"
                                "def direct_shift(y:int):\n"
                                "    return (1 << y)\n"
                                "assert direct_shift(-1) == 0 and direct_shift(31) == -2147483648\n"
                                "def ordinary(y:int):\n"
                                "    return (1 << y)\n"
                                "try:\n"
                                "    ordinary(-1)\n"
                                "    assert False\n"
                                "except ValueError:\n"
                                "    pass\n"
                                "@micropython.viper\n"
                                "def nested_scope(y:int):\n"
                                "    return [x for x in ((1 << y),)]\n"
                                "try:\n"
                                "    nested_scope(-1)\n"
                                "    assert False\n"
                                "except ValueError:\n"
                                "    pass\n"
                                "text = '''\n@micropython.viper\ndef not_code(y:int):\n    return (1 << y)\n'''\n"
                                "assert '(1 << y)' in text\n");
    tetracheilostoma_worker_files_remove(&start, directory);
    CHECK(status == TETRACHEILOSTOMA_OK);
    return 0;
}
