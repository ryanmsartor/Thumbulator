// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "python_game.h"
#include "companions.h"
#include "lfs2.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { BLOCK_SIZE = 4096,
       BLOCK_COUNT = (RP2040_FLASH_SIZE - THUMBULATOR_STORAGE_OFFSET) / BLOCK_SIZE,
       MAIN_LIMIT = 4096, GAME_PATH_SIZE = 2 * THUMBULATOR_GAME_NAME_MAX + 20 };

static bool safe_game_name(const char *name, size_t length)
{
    size_t i;
    if (length == 0 || length > THUMBULATOR_GAME_NAME_MAX ||
        (length == 1 && name[0] == '.') ||
        (length == 2 && name[0] == '.' && name[1] == '.')) return false;
    for (i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (c < 32 || c == 127 || c == '\'' || c == '\\') return false;
    }
    return true;
}

bool thumbulator_firmware_set_game_path(thumbulator_firmware_session *session, const char *path,
                                       bool use_parent)
{
    const char *name, *parent = NULL, *directory_name;
    size_t i, length, directory_length = 0, parent_length = 0;
    if (session == NULL) return false;
    if (path == NULL || path[0] == '\0') return true;
    name = path;
    for (i = 0; path[i] != '\0'; ++i)
        if (path[i] == '/' || path[i] == '\\') name = path + i + 1;
    length = strlen(name);
    if (length < 4 || name[length - 3] != '.' ||
        (name[length - 2] != 'p' && name[length - 2] != 'P') ||
        (name[length - 1] != 'y' && name[length - 1] != 'Y')) return false;
    length -= 3;
    if (!safe_game_name(name, length)) return false;
    directory_name = name;
    session->python_host_dir[0] = '\0';
    if (name != path) {
        parent = name - 1;
        while (parent != path && parent[-1] != '/' && parent[-1] != '\\') --parent;
        directory_length = (size_t)(name - path - 1);
        parent_length = (size_t)(name - 1 - parent);
        if (parent_length == length && memcmp(parent, name, length) == 0) {
            if (directory_length >= sizeof(session->python_host_dir)) return false;
            memcpy(session->python_host_dir, path, directory_length);
            session->python_host_dir[directory_length] = '\0';
        } else if (use_parent && parent_length != 0) {
            if (!safe_game_name(parent, parent_length) ||
                directory_length >= sizeof(session->python_host_dir)) return false;
            memcpy(session->python_host_dir, path, directory_length);
            session->python_host_dir[directory_length] = '\0';
            directory_name = parent;
        }
    }
    memcpy(session->python_file, name, length);
    session->python_file[length] = '\0';
    i = directory_name == name ? length : parent_length;
    memcpy(session->python_name, directory_name, i);
    session->python_name[i] = '\0';
    return true;
}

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

static int update_main(lfs2_t *fs, const char *game_path)
{
    static const char original[] = "import menu\n";
    static const char prefix[] = "__import__('/Games/";
    char replacement[GAME_PATH_SIZE + 20];
    char source[MAIN_LIMIT + sizeof(replacement)];
    char *found, *staged, *end;
    size_t old_length, replacement_length;
    int written;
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
    written = snprintf(replacement, sizeof(replacement), "__import__('%s')\n", game_path);
    if (written < 0 || (size_t)written >= sizeof(replacement)) return LFS2_ERR_INVAL;
    replacement_length = (size_t)written;
    found = strstr(source, original);
    staged = strstr(source, prefix);
    if (staged != NULL) {
        end = strstr(staged + sizeof(prefix) - 1, "')\n");
        if (found != NULL || end == NULL || strstr(staged + sizeof(prefix) - 1, prefix) != NULL ||
            (staged != source && staged[-1] != '\n')) return LFS2_ERR_INVAL;
        old_length = (size_t)(end + 3 - staged);
        if (old_length == replacement_length && memcmp(staged, replacement, old_length) == 0) return 0;
        found = staged;
    } else {
        if (found == NULL || strstr(found + sizeof(original) - 1, original) != NULL ||
            (found != source && found[-1] != '\n')) return LFS2_ERR_INVAL;
        old_length = sizeof(original) - 1;
    }
    memmove(found + replacement_length, found + old_length,
            (size_t)(source + length - (found + old_length)));
    memcpy(found, replacement, replacement_length);
    length = length - (lfs2_ssize_t)old_length + (lfs2_ssize_t)replacement_length;
    return write_file(fs, "/main.py", source, (size_t)length);
}

int thumbulator_firmware_stage_game(thumbulator_firmware_session *session,
                                   const void *source, size_t size)
{
    lfs2_t fs;
    char game_dir[THUMBULATOR_GAME_NAME_MAX + 8], game_path[GAME_PATH_SIZE];
    int status, unmount_status, written;
    struct lfs2_config config = {
        .read = read_block, .prog = program_block, .erase = erase_block, .sync = sync_blocks,
        .read_size = 32, .prog_size = 32, .block_size = BLOCK_SIZE, .block_count = BLOCK_COUNT,
        .block_cycles = 100, .cache_size = 128, .lookahead_size = 32
    };
    if (session == NULL || source == NULL || size == 0 || size > LFS2_FILE_MAX ||
        memchr(source, '\0', size) != NULL) return LFS2_ERR_INVAL;
    written = snprintf(game_dir, sizeof(game_dir), "/Games/%s", session->python_name);
    if (written < 0 || (size_t)written >= sizeof(game_dir)) return LFS2_ERR_INVAL;
    written = snprintf(game_path, sizeof(game_path), "%s/%s.py", game_dir, session->python_file);
    if (written < 0 || (size_t)written >= sizeof(game_path)) return LFS2_ERR_INVAL;
    config.context = session->flash;
    session->companion_preserved = false;
    status = lfs2_mount(&fs, &config);
    if (status < 0) return status;
    status = lfs2_mkdir(&fs, game_dir);
    if (status == LFS2_ERR_EXIST) status = 0;
    if (status == 0) status = thumbulator_stage_companions(&fs, session->python_host_dir,
                                                        game_dir, session->python_file,
                                                        &session->companion_preserved);
    if (status == 0) status = write_file(&fs, game_path, source, size);
    if (status == 0) status = update_main(&fs, game_path);
    unmount_status = lfs2_unmount(&fs);
    return status < 0 ? status : unmount_status;
}

int thumbulator_firmware_restage_game(thumbulator_firmware_session *session,
                                     const void *source, size_t size)
{
    const size_t storage_size = RP2040_FLASH_SIZE - THUMBULATOR_STORAGE_OFFSET;
    uint8_t *backup;
    int status;
    if (session == NULL) return LFS2_ERR_INVAL;
    backup = malloc(storage_size);
    if (backup == NULL) return LFS2_ERR_NOMEM;
    memcpy(backup, session->flash + THUMBULATOR_STORAGE_OFFSET, storage_size);
    status = thumbulator_firmware_stage_game(session, source, size);
    if (status != 0) memcpy(session->flash + THUMBULATOR_STORAGE_OFFSET, backup, storage_size);
    free(backup);
    return status;
}
