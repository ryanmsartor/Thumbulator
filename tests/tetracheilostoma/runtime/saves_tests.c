// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "runtime.h"
#include "worker_files.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

int main(void)
{
    char directory[] = "/tmp/tetra-saves-test-XXXXXX";
    char save_root[256], staged[128], path[512];
    thumby_framebuffer framebuffer = {0};
    tetracheilostoma_config config = { .framebuffer = &framebuffer };
    tetracheilostoma_process_start start = {0};
    FILE *file;
    config.filesystem_root = NULL;
    CHECK(tetracheilostoma_run(&config,
        "import thumby\n"
        "s=thumby.saveData\n"
        "s.setName('a'); s.setItem('x',1); s.save()\n"
        "s.setName('b'); s.setName('a'); assert s.getItem('x') == 1\n") == TETRACHEILOSTOMA_OK);
    CHECK(mkdtemp(directory) != NULL);
    CHECK(snprintf(save_root, sizeof(save_root), "%s/persistent", directory) > 0);
    CHECK(mkdir(save_root, 0700) == 0);
    CHECK(tetracheilostoma_worker_files_stage_with_saves(&start, save_root, staged, sizeof(staged)) == 0);
    config.filesystem_root = staged;
    CHECK(tetracheilostoma_run(&config,
        "import thumby, thumbySaves\n"
        "s=thumby.saveData\n"
        "assert s is thumbySaves.saveData\n"
        "s.setName('test')\n"
        "assert s.getName() == '/Saves/test'\n"
        "s.setItem('number',42)\n"
        "s.setItem('bytes',bytes([0,1,255]))\n"
        "s.setItem('array',bytearray([2,3]))\n"
        "s.setItem('nested',{'x':[1,2]})\n"
        "s.setItem('delete', 7)\n"
        "assert s.delItem('delete') == 7 and not s.hasItem('delete')\n"
        "s.save()\n"
        "s.setItem('number',99)\n"
        "s.setName('other')\n"
        "s.setName('test')\n"
        "assert s.getItem('number') == 42\n"
        "s.setItem('number', 43)\n"
        "s.save(True)\n") == TETRACHEILOSTOMA_OK);
    tetracheilostoma_worker_files_remove_directory(staged);
    CHECK(tetracheilostoma_worker_files_stage_with_saves(&start, save_root, staged, sizeof(staged)) == 0);
    CHECK(tetracheilostoma_run(&config,
        "import thumbySaves\n"
        "s=thumbySaves.saveData\n"
        "s.setName('test')\n"
        "assert s.getItem('number') == 43\n"
        "assert s.getItem('bytes') == bytes([0,1,255])\n"
        "assert s.delItem('array') == bytes([2,3])\n"
        "assert s.getItem('nested') == {'x':[1,2]}\n") == TETRACHEILOSTOMA_OK);
    snprintf(path, sizeof(path), "%s/test/persistent.json", save_root);
    file = fopen(path, "w"); CHECK(file != NULL); CHECK(fputs("broken", file) >= 0); CHECK(fclose(file) == 0);
    CHECK(tetracheilostoma_run(&config,
        "import thumby\n"
        "thumby.saveData.setName('test')\n"
        "assert thumby.saveData.getItem('number') == 42\n") == TETRACHEILOSTOMA_OK);
    tetracheilostoma_worker_files_remove_directory(staged);
    CHECK(unlink(path) == 0);
    snprintf(path, sizeof(path), "%s/test/backup.json", save_root); CHECK(unlink(path) == 0);
    snprintf(path, sizeof(path), "%s/test", save_root); CHECK(rmdir(path) == 0);
    snprintf(path, sizeof(path), "%s/other/persistent.json", save_root); CHECK(unlink(path) == 0);
    snprintf(path, sizeof(path), "%s/other", save_root); CHECK(rmdir(path) == 0);
    CHECK(rmdir(save_root) == 0); CHECK(rmdir(directory) == 0);
    config.filesystem_root = NULL;
    CHECK(tetracheilostoma_run(&config,
        "import thumby\n"
        "s=thumby.saveData\n"
        "s.setName('a'); s.setItem('x',1); s.save()\n"
        "s.setName('b'); s.setName('a'); assert s.getItem('x') == 1\n") == TETRACHEILOSTOMA_OK);
    return 0;
}
