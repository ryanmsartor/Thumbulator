// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "companions.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#if defined(__unix__) || defined(__APPLE__)
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

enum { MAX_COMPANION_FILES = 256, MAX_COMPANION_SIZE = 1024 * 1024 };

static bool supported_file(const char *name)
{
    size_t n = strlen(name);
    if (n >= 3 && name[n - 3] == '.' &&
        tolower((unsigned char)name[n - 2]) == 'p' &&
        tolower((unsigned char)name[n - 1]) == 'y') return true;
    return n >= 4 && name[n - 4] == '.' &&
           tolower((unsigned char)name[n - 3]) == 'b' &&
           tolower((unsigned char)name[n - 2]) == 'i' &&
           tolower((unsigned char)name[n - 1]) == 'n';
}

static int file_matches(lfs2_t *fs, const char *path, int fd, size_t size, bool *matches)
{
    struct lfs2_info info;
    lfs2_file_t file;
    char host[1024], stored[1024];
    size_t total = 0;
    ssize_t count;
    lfs2_ssize_t read_count;
    int status, close_status;
    *matches = false;
    status = lfs2_stat(fs, path, &info);
    if (status == LFS2_ERR_NOENT) return 0;
    if (status < 0) return status;
    if (info.type != LFS2_TYPE_REG) return LFS2_ERR_INVAL;
    if (info.size != size) return 0;
    status = lfs2_file_open(fs, &file, path, LFS2_O_RDONLY);
    if (status < 0) return status;
    *matches = true;
    for (;;) {
        count = read(fd, host, sizeof(host));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) { status = LFS2_ERR_IO; break; }
        if (count == 0) {
            if (total != size) status = LFS2_ERR_IO;
            break;
        }
        total += (size_t)count;
        if (total > size) { status = LFS2_ERR_IO; break; }
        read_count = lfs2_file_read(fs, &file, stored, (lfs2_size_t)count);
        if (read_count < 0) { status = (int)read_count; break; }
        if (read_count != count || memcmp(host, stored, (size_t)count) != 0) {
            *matches = false;
            break;
        }
    }
    close_status = lfs2_file_close(fs, &file);
    if (status == 0 && close_status < 0) status = close_status;
    if (lseek(fd, 0, SEEK_SET) < 0 && status == 0) status = LFS2_ERR_IO;
    return status;
}

static int copy_file(lfs2_t *fs, int directory, const char *name, const char *game_dir)
{
    char target[LFS2_NAME_MAX + 120], buffer[1024];
    struct stat info;
    lfs2_file_t file;
    size_t total = 0;
    ssize_t count;
    int fd, status, result, written;
    bool matches;
    fd = openat(directory, name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return LFS2_ERR_IO;
    if (fstat(fd, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0) {
        close(fd);
        return LFS2_ERR_IO;
    }
    if ((uint64_t)info.st_size > MAX_COMPANION_SIZE) {
        close(fd);
        return LFS2_ERR_FBIG;
    }
    written = snprintf(target, sizeof(target), "%s/%s", game_dir, name);
    if (written < 0 || (size_t)written >= sizeof(target)) {
        close(fd);
        return LFS2_ERR_NAMETOOLONG;
    }
    status = file_matches(fs, target, fd, (size_t)info.st_size, &matches);
    if (status < 0 || matches) {
        if (close(fd) != 0 && status == 0) status = LFS2_ERR_IO;
        return status;
    }
    status = lfs2_file_open(fs, &file, target, LFS2_O_WRONLY | LFS2_O_CREAT | LFS2_O_TRUNC);
    if (status < 0) {
        close(fd);
        return status;
    }
    while (status == 0) {
        count = read(fd, buffer, sizeof(buffer));
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) { status = LFS2_ERR_IO; break; }
        if (count == 0) break;
        total += (size_t)count;
        if (total > MAX_COMPANION_SIZE || total > (size_t)info.st_size) {
            status = LFS2_ERR_FBIG;
            break;
        }
        result = (int)lfs2_file_write(fs, &file, buffer, (lfs2_size_t)count);
        if (result != count) status = result < 0 ? result : LFS2_ERR_IO;
    }
    if (status == 0 && total != (size_t)info.st_size) status = LFS2_ERR_IO;
    result = lfs2_file_close(fs, &file);
    if (status == 0 && result < 0) status = result;
    if (close(fd) != 0 && status == 0) status = LFS2_ERR_IO;
    return status;
}

int thumbulator_stage_companions(lfs2_t *fs, const char *host_dir,
                                const char *game_dir, const char *game_name)
{
    struct dirent *entry;
    DIR *dir;
    int fd, status = 0;
    unsigned files = 0;
    if (host_dir[0] == '\0') return 0;
    fd = open(host_dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (fd < 0) return LFS2_ERR_IO;
    dir = fdopendir(fd);
    if (dir == NULL) { close(fd); return LFS2_ERR_IO; }
    for (;;) {
        size_t length;
        errno = 0;
        entry = readdir(dir);
        if (entry == NULL) {
            if (errno != 0) status = LFS2_ERR_IO;
            break;
        }
        if (!supported_file(entry->d_name)) continue;
        length = strlen(entry->d_name);
        if (length == strlen(game_name) + 3 && entry->d_name[length - 3] == '.' &&
            memcmp(entry->d_name, game_name, length - 3) == 0 &&
            tolower((unsigned char)entry->d_name[length - 2]) == 'p' &&
            tolower((unsigned char)entry->d_name[length - 1]) == 'y') continue;
        if (++files > MAX_COMPANION_FILES) { status = LFS2_ERR_FBIG; break; }
        status = copy_file(fs, fd, entry->d_name, game_dir);
        if (status < 0) break;
    }
    if (closedir(dir) != 0 && status == 0) status = LFS2_ERR_IO;
    return status;
}
#else
int thumbulator_stage_companions(lfs2_t *fs, const char *host_dir,
                                const char *game_dir, const char *game_name)
{
    (void)fs; (void)game_dir; (void)game_name;
    return host_dir[0] == '\0' ? 0 : LFS2_ERR_INVAL;
}
#endif
