// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "companions.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

enum { BLOCK_SIZE = 4096, BLOCK_COUNT = 32 };
static uint8_t storage[BLOCK_SIZE * BLOCK_COUNT];
static unsigned programs;

static int read_block(const struct lfs2_config *config, lfs2_block_t block,
                      lfs2_off_t offset, void *buffer, lfs2_size_t size)
{
    (void)config;
    memcpy(buffer, storage + block * BLOCK_SIZE + offset, size);
    return 0;
}

static int program_block(const struct lfs2_config *config, lfs2_block_t block,
                         lfs2_off_t offset, const void *buffer, lfs2_size_t size)
{
    const uint8_t *bytes = buffer;
    lfs2_size_t i;
    (void)config;
    ++programs;
    for (i = 0; i < size; ++i) storage[block * BLOCK_SIZE + offset + i] &= bytes[i];
    return 0;
}

static int erase_block(const struct lfs2_config *config, lfs2_block_t block)
{
    (void)config;
    memset(storage + block * BLOCK_SIZE, 0xff, BLOCK_SIZE);
    return 0;
}

static int sync_blocks(const struct lfs2_config *config)
{
    (void)config;
    return 0;
}

int main(void)
{
    struct lfs2_config config = {
        .read = read_block, .prog = program_block, .erase = erase_block, .sync = sync_blocks,
        .read_size = 16, .prog_size = 16, .block_size = BLOCK_SIZE, .block_count = BLOCK_COUNT,
        .block_cycles = 100, .cache_size = 64, .lookahead_size = 16
    };
    char directory[] = "/tmp/thumbulator-companion-unit-XXXXXX";
    char path[128], actual[6];
    lfs2_t fs;
    lfs2_file_t file;
    FILE *host;
    bool preserved = false;
    CHECK(mkdtemp(directory) != NULL);
    CHECK(snprintf(path, sizeof(path), "%s/asset.bin", directory) > 0);
    host = fopen(path, "wb");
    CHECK(host != NULL && fwrite("first", 1, 5, host) == 5 && fclose(host) == 0);
    memset(storage, 0xff, sizeof(storage));
    CHECK(lfs2_format(&fs, &config) == 0 && lfs2_mount(&fs, &config) == 0);
    CHECK(lfs2_mkdir(&fs, "/Game") == 0);
    CHECK(thumbulator_stage_companions(&fs, directory, "/Game", "Game", &preserved) == 0 && !preserved);
    programs = 0;
    CHECK(thumbulator_stage_companions(&fs, directory, "/Game", "Game", &preserved) == 0 && !preserved);
    CHECK(programs == 0);
    host = fopen(path, "wb");
    CHECK(host != NULL && fwrite("other", 1, 5, host) == 5 && fclose(host) == 0);
    CHECK(thumbulator_stage_companions(&fs, directory, "/Game", "Game", &preserved) == 0 && !preserved);
    CHECK(lfs2_file_open(&fs, &file, "/Game/asset.bin", LFS2_O_RDONLY) == 0);
    CHECK(lfs2_file_read(&fs, &file, actual, 5) == 5 && memcmp(actual, "other", 5) == 0);
    CHECK(lfs2_file_close(&fs, &file) == 0);
    CHECK(lfs2_file_open(&fs, &file, "/Game/asset.bin", LFS2_O_WRONLY | LFS2_O_TRUNC) == 0);
    CHECK(lfs2_file_write(&fs, &file, "guest", 5) == 5 && lfs2_file_close(&fs, &file) == 0);
    host = fopen(path, "wb");
    CHECK(host != NULL && fwrite("third", 1, 5, host) == 5 && fclose(host) == 0);
    CHECK(thumbulator_stage_companions(&fs, directory, "/Game", "Game", &preserved) == 0 && preserved);
    CHECK(lfs2_file_open(&fs, &file, "/Game/asset.bin", LFS2_O_RDONLY) == 0);
    CHECK(lfs2_file_read(&fs, &file, actual, 5) == 5 && memcmp(actual, "guest", 5) == 0);
    CHECK(lfs2_file_close(&fs, &file) == 0);
    CHECK(lfs2_removeattr(&fs, "/Game/asset.bin", 0x74) == 0);
    preserved = false;
    CHECK(thumbulator_stage_companions(&fs, directory, "/Game", "Game", &preserved) == 0 && preserved);
    CHECK(lfs2_file_open(&fs, &file, "/Game/asset.bin", LFS2_O_RDONLY) == 0);
    CHECK(lfs2_file_read(&fs, &file, actual, 5) == 5 && memcmp(actual, "guest", 5) == 0);
    CHECK(lfs2_file_close(&fs, &file) == 0);
    host = fopen(path, "wb");
    CHECK(host != NULL && fwrite("guest", 1, 5, host) == 5 && fclose(host) == 0);
    preserved = false;
    CHECK(thumbulator_stage_companions(&fs, directory, "/Game", "Game", &preserved) == 0 && !preserved);
    host = fopen(path, "wb");
    CHECK(host != NULL && fwrite("final", 1, 5, host) == 5 && fclose(host) == 0);
    CHECK(thumbulator_stage_companions(&fs, directory, "/Game", "Game", &preserved) == 0 && !preserved);
    CHECK(lfs2_file_open(&fs, &file, "/Game/asset.bin", LFS2_O_RDONLY) == 0);
    CHECK(lfs2_file_read(&fs, &file, actual, 5) == 5 && memcmp(actual, "final", 5) == 0);
    CHECK(lfs2_file_close(&fs, &file) == 0 && lfs2_unmount(&fs) == 0);
    CHECK(unlink(path) == 0 && rmdir(directory) == 0);
    return 0;
}
