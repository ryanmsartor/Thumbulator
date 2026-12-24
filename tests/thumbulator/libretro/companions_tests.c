// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "companions.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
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
    char path[128], text_path[128], json_path[128], ujson_path[128], actual[6];
    char nested_dir[128], nested_path[128], link_path[128];
    char new_path[128];
    static const char *formats[] = { "mpy", "dat", "ch8", "mid", "tsh", "bas", "ima" };
    char format_paths[sizeof(formats) / sizeof(formats[0])][128], target[128];
    struct lfs2_info info;
    size_t i;
    lfs2_t fs;
    lfs2_file_t file;
    FILE *host;
    bool preserved = false;
    CHECK(mkdtemp(directory) != NULL);
    CHECK(snprintf(path, sizeof(path), "%s/asset.bin", directory) > 0);
    host = fopen(path, "wb");
    CHECK(host != NULL && fwrite("first", 1, 5, host) == 5 && fclose(host) == 0);
    CHECK(snprintf(text_path, sizeof(text_path), "%s/words.TXT", directory) > 0);
    CHECK(snprintf(json_path, sizeof(json_path), "%s/map.json", directory) > 0);
    CHECK(snprintf(ujson_path, sizeof(ujson_path), "%s/data.ujson", directory) > 0);
    host = fopen(text_path, "wb");
    CHECK(host != NULL && fwrite("words", 1, 5, host) == 5 && fclose(host) == 0);
    host = fopen(json_path, "wb");
    CHECK(host != NULL && fwrite("{\"a\":1}", 1, 7, host) == 7 && fclose(host) == 0);
    host = fopen(ujson_path, "wb");
    CHECK(host != NULL && fwrite("[1]", 1, 3, host) == 3 && fclose(host) == 0);
    for (i = 0; i < sizeof(formats) / sizeof(formats[0]); ++i) {
        CHECK(snprintf(format_paths[i], sizeof(format_paths[i]), "%s/test.%s", directory, formats[i]) > 0);
        host = fopen(format_paths[i], "wb");
        CHECK(host != NULL && fwrite("x", 1, 1, host) == 1 && fclose(host) == 0);
    }
    memset(storage, 0xff, sizeof(storage));
    CHECK(lfs2_format(&fs, &config) == 0 && lfs2_mount(&fs, &config) == 0);
    CHECK(lfs2_mkdir(&fs, "/Game") == 0);
    CHECK(thumbulator_stage_companions(&fs, directory, "/Game", "Game", &preserved) == 0 && !preserved);
    for (i = 0; i < sizeof(formats) / sizeof(formats[0]); ++i) {
        CHECK(snprintf(target, sizeof(target), "/Game/test.%s", formats[i]) > 0);
        CHECK(lfs2_stat(&fs, target, &info) == 0 && info.type == LFS2_TYPE_REG && info.size == 1);
    }
    CHECK(lfs2_file_open(&fs, &file, "/Game/words.TXT", LFS2_O_RDONLY) == 0);
    CHECK(lfs2_file_read(&fs, &file, actual, 5) == 5 && memcmp(actual, "words", 5) == 0);
    CHECK(lfs2_file_close(&fs, &file) == 0);
    CHECK(lfs2_file_open(&fs, &file, "/Game/map.json", LFS2_O_RDONLY) == 0);
    CHECK(lfs2_file_read(&fs, &file, actual, 5) == 5 && memcmp(actual, "{\"a\":", 5) == 0);
    CHECK(lfs2_file_close(&fs, &file) == 0);
    CHECK(lfs2_file_open(&fs, &file, "/Game/data.ujson", LFS2_O_RDONLY) == 0);
    CHECK(lfs2_file_read(&fs, &file, actual, 3) == 3 && memcmp(actual, "[1]", 3) == 0);
    CHECK(lfs2_file_close(&fs, &file) == 0);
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
    CHECK(lfs2_file_close(&fs, &file) == 0);
    CHECK(snprintf(nested_dir, sizeof(nested_dir), "%s/sub", directory) > 0);
    CHECK(snprintf(nested_path, sizeof(nested_path), "%s/sub/Game.py", directory) > 0);
    CHECK(snprintf(link_path, sizeof(link_path), "%s/linked", directory) > 0);
    CHECK(mkdir(nested_dir, 0700) == 0);
    host = fopen(nested_path, "wb");
    CHECK(host != NULL && fwrite("nested", 1, 6, host) == 6 && fclose(host) == 0);
    CHECK(symlink("sub", link_path) == 0);
    CHECK(thumbulator_stage_companions(&fs, directory, "/Game", "Game", &preserved) == LFS2_ERR_INVAL);
    CHECK(unlink(link_path) == 0);
    CHECK(thumbulator_stage_companions(&fs, directory, "/Game", "Game", &preserved) == 0);
    CHECK(lfs2_file_open(&fs, &file, "/Game/sub/Game.py", LFS2_O_RDONLY) == 0);
    CHECK(lfs2_file_read(&fs, &file, actual, 6) == 6 && memcmp(actual, "nested", 6) == 0);
    CHECK(lfs2_file_close(&fs, &file) == 0);
    CHECK(lfs2_remove(&fs, "/Game/test.mpy") == 0);
    CHECK(lfs2_unmount(&fs) == 0 && lfs2_mount(&fs, &config) == 0);
    CHECK(snprintf(new_path, sizeof(new_path), "%s/new.bin", directory) > 0);
    host = fopen(new_path, "wb");
    CHECK(host != NULL && fwrite("new", 1, 3, host) == 3 && fclose(host) == 0);
    preserved = false;
    CHECK(thumbulator_stage_companions(&fs, directory, "/Game", "Game", &preserved) == 0 && preserved);
    CHECK(lfs2_stat(&fs, "/Game/test.mpy", &info) == LFS2_ERR_NOENT);
    CHECK(lfs2_stat(&fs, "/Game/new.bin", &info) == 0 && info.size == 3);
    CHECK(lfs2_remove(&fs, "/Game/sub/Game.py") == 0);
    CHECK(lfs2_remove(&fs, "/Game/sub") == 0);
    CHECK(lfs2_unmount(&fs) == 0 && lfs2_mount(&fs, &config) == 0);
    preserved = false;
    CHECK(thumbulator_stage_companions(&fs, directory, "/Game", "Game", &preserved) == 0 && preserved);
    CHECK(lfs2_stat(&fs, "/Game/sub", &info) == LFS2_ERR_NOENT);
    CHECK(lfs2_file_open(&fs, &file, "/.thumbulator-companions", LFS2_O_WRONLY | LFS2_O_TRUNC) == 0);
    CHECK(lfs2_file_write(&fs, &file, "bad!", 4) == 4 && lfs2_file_close(&fs, &file) == 0);
    CHECK(thumbulator_stage_companions(&fs, directory, "/Game", "Game", &preserved) == LFS2_ERR_CORRUPT);
    CHECK(lfs2_unmount(&fs) == 0);
    for (i = 0; i < sizeof(formats) / sizeof(formats[0]); ++i) CHECK(unlink(format_paths[i]) == 0);
    CHECK(unlink(path) == 0 && unlink(text_path) == 0 && unlink(json_path) == 0 &&
          unlink(ujson_path) == 0 && unlink(new_path) == 0 && unlink(nested_path) == 0 &&
          rmdir(nested_dir) == 0 && rmdir(directory) == 0);
    return 0;
}
