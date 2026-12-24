// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "python_game.h"
#include "lfs2.h"

#include <string.h>

enum { BLOCK_SIZE = 4096,
       BLOCK_COUNT = (RP2040_FLASH_SIZE - THUMBULATOR_STORAGE_OFFSET) / BLOCK_SIZE,
       MAIN_LIMIT = 4096 };

static const char game_dir[] = "/Games/ThumbulatorContent";
static const char game_path[] = "/Games/ThumbulatorContent/ThumbulatorContent.py";

static int read_block(const struct lfs2_config *config, lfs2_block_t block,
                      lfs2_off_t offset, void *buffer, lfs2_size_t size)
{
    const uint8_t *flash = config->context;
    if (block >= BLOCK_COUNT || offset > BLOCK_SIZE || size > BLOCK_SIZE - offset)
        return LFS2_ERR_INVAL;
    memcpy(buffer, flash + THUMBULATOR_STORAGE_OFFSET + block * BLOCK_SIZE + offset, size);
    return 0;
}

static int program_block(const struct lfs2_config *config, lfs2_block_t block,
                         lfs2_off_t offset, const void *buffer, lfs2_size_t size)
{
    uint8_t *flash = config->context;
    const uint8_t *bytes = buffer;
    size_t i;
    if (block >= BLOCK_COUNT || offset > BLOCK_SIZE || size > BLOCK_SIZE - offset)
        return LFS2_ERR_INVAL;
    flash += THUMBULATOR_STORAGE_OFFSET + block * BLOCK_SIZE + offset;
    for (i = 0; i < size; ++i) {
        if ((flash[i] & bytes[i]) != bytes[i]) return LFS2_ERR_CORRUPT;
    }
    for (i = 0; i < size; ++i) flash[i] &= bytes[i];
    return 0;
}

static int erase_block(const struct lfs2_config *config, lfs2_block_t block)
{
    uint8_t *flash = config->context;
    if (block >= BLOCK_COUNT) return LFS2_ERR_INVAL;
    memset(flash + THUMBULATOR_STORAGE_OFFSET + block * BLOCK_SIZE, 0xff, BLOCK_SIZE);
    return 0;
}

static int sync_blocks(const struct lfs2_config *config)
{
    (void)config;
    return 0;
}

static int write_file(lfs2_t *fs, const char *path, const void *data, size_t size)
{
    lfs2_file_t file;
    lfs2_ssize_t written;
    int status, close_status;
    status = lfs2_file_open(fs, &file, path, LFS2_O_WRONLY | LFS2_O_CREAT | LFS2_O_TRUNC);
    if (status < 0) return status;
    written = lfs2_file_write(fs, &file, data, (lfs2_size_t)size);
    close_status = lfs2_file_close(fs, &file);
    if (written < 0) return (int)written;
    if ((size_t)written != size) return LFS2_ERR_IO;
    return close_status;
}

static int update_main(lfs2_t *fs)
{
    static const char original[] = "import menu\n";
    static const char replacement[] = "__import__('/Games/ThumbulatorContent/ThumbulatorContent.py')\n";
    char source[MAIN_LIMIT + sizeof(replacement)];
    char *found, *staged;
    lfs2_file_t file;
    lfs2_ssize_t length, extra;
    int status;
    status = lfs2_file_open(fs, &file, "/main.py", LFS2_O_RDONLY);
    if (status < 0) return status;
    length = lfs2_file_read(fs, &file, source, MAIN_LIMIT);
    extra = length >= 0 ? lfs2_file_read(fs, &file, source + MAIN_LIMIT, 1) : 0;
    status = lfs2_file_close(fs, &file);
    if (length < 0) return (int)length;
    if (extra < 0) return (int)extra;
    if (extra != 0 || status < 0 || memchr(source, '\0', (size_t)length) != NULL)
        return status < 0 ? status : LFS2_ERR_INVAL;
    source[length] = '\0';
    found = strstr(source, original);
    staged = strstr(source, replacement);
    if (staged != NULL) {
        if (found != NULL || strstr(staged + sizeof(replacement) - 1, replacement) != NULL ||
            (staged != source && staged[-1] != '\n')) return LFS2_ERR_INVAL;
        return 0;
    }
    if (found == NULL || strstr(found + sizeof(original) - 1, original) != NULL ||
        (found != source && found[-1] != '\n')) return LFS2_ERR_INVAL;
    memmove(found + sizeof(replacement) - 1, found + sizeof(original) - 1,
            (size_t)(source + length - (found + sizeof(original) - 1)));
    memcpy(found, replacement, sizeof(replacement) - 1);
    length += (lfs2_ssize_t)(sizeof(replacement) - sizeof(original));
    return write_file(fs, "/main.py", source, (size_t)length);
}

int thumbulator_firmware_stage_game(thumbulator_firmware_session *session,
                                   const void *source, size_t size)
{
    lfs2_t fs;
    int status, unmount_status;
    struct lfs2_config config = {
        .read = read_block, .prog = program_block, .erase = erase_block, .sync = sync_blocks,
        .read_size = 32, .prog_size = 32, .block_size = BLOCK_SIZE, .block_count = BLOCK_COUNT,
        .block_cycles = 100, .cache_size = 128, .lookahead_size = 32
    };
    if (session == NULL || source == NULL || size == 0 || size > LFS2_FILE_MAX ||
        memchr(source, '\0', size) != NULL) return LFS2_ERR_INVAL;
    config.context = session->flash;
    status = lfs2_mount(&fs, &config);
    if (status < 0) return status;
    status = lfs2_mkdir(&fs, game_dir);
    if (status == LFS2_ERR_EXIST) status = 0;
    if (status == 0) status = write_file(&fs, game_path, source, size);
    if (status == 0) status = update_main(&fs);
    unmount_status = lfs2_unmount(&fs);
    return status < 0 ? status : unmount_status;
}
