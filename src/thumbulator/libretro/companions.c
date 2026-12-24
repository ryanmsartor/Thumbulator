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

enum { MAX_COMPANION_FILES = 256, MAX_COMPANION_SIZE = 1024 * 1024,
       MAX_COMPANION_DIRS = 64, MAX_COMPANION_DEPTH = 8, MAX_GUEST_PATH = 4096,
       MAX_MANIFEST_SIZE = 256 * 1024, MAX_MANIFEST_RECORDS = 4096,
       BASELINE_ATTRIBUTE = 0x74, BASELINE_SIZE = 13 };

static const char manifest_path[] = "/.thumbulator-companions";
static const uint8_t manifest_magic[] = { 'T', 'C', 'M', 1 };

typedef struct {
    unsigned files;
    unsigned directories;
    bool *preserved;
} companion_context;

static int manifest_contains(lfs2_t *fs, const char *path, bool *found, size_t *record_count)
{
    uint8_t header[2], magic[sizeof(manifest_magic)];
    char entry[MAX_GUEST_PATH];
    lfs2_file_t file;
    lfs2_ssize_t count;
    lfs2_soff_t size;
    size_t records = 0, length;
    int status, close_status;
    *found = false;
    *record_count = 0;
    status = lfs2_file_open(fs, &file, manifest_path, LFS2_O_RDONLY);
    if (status == LFS2_ERR_NOENT) return 0;
    if (status < 0) return status;
    size = lfs2_file_size(fs, &file);
    if (size < 0 || size > MAX_MANIFEST_SIZE) {
        status = size < 0 ? (int)size : LFS2_ERR_CORRUPT;
        lfs2_file_close(fs, &file);
        return status;
    }
    count = lfs2_file_read(fs, &file, magic, sizeof(magic));
    if (count < 0) status = (int)count;
    else if (count != sizeof(magic) || memcmp(magic, manifest_magic, sizeof(magic)) != 0)
        status = LFS2_ERR_CORRUPT;
    while (status == 0) {
        count = lfs2_file_read(fs, &file, header, sizeof(header));
        if (count < 0) { status = (int)count; break; }
        if (count == 0) break;
        if (count != sizeof(header) || ++records > MAX_MANIFEST_RECORDS) {
            status = LFS2_ERR_CORRUPT;
            break;
        }
        length = (size_t)header[0] | ((size_t)header[1] << 8);
        if (length == 0 || length >= sizeof(entry)) { status = LFS2_ERR_CORRUPT; break; }
        count = lfs2_file_read(fs, &file, entry, (lfs2_size_t)length);
        if (count < 0) { status = (int)count; break; }
        if ((size_t)count != length || memchr(entry, '\0', length) != NULL) {
            status = LFS2_ERR_CORRUPT;
            break;
        }
        entry[length] = '\0';
        if (strcmp(entry, path) == 0) *found = true;
    }
    close_status = lfs2_file_close(fs, &file);
    *record_count = records;
    return status < 0 ? status : close_status;
}

static int manifest_add(lfs2_t *fs, const char *path)
{
    size_t length = strlen(path);
    uint8_t header[2] = { (uint8_t)length, (uint8_t)(length >> 8) };
    lfs2_file_t file;
    lfs2_soff_t size;
    lfs2_ssize_t count;
    int status, close_status;
    status = lfs2_file_open(fs, &file, manifest_path, LFS2_O_WRONLY | LFS2_O_CREAT | LFS2_O_APPEND);
    if (status < 0) return status;
    size = lfs2_file_size(fs, &file);
    if (size < 0) status = (int)size;
    else if ((size_t)size + (size == 0 ? sizeof(manifest_magic) : 0) +
             sizeof(header) + length > MAX_MANIFEST_SIZE)
        status = LFS2_ERR_FBIG;
    if (status == 0 && size == 0) {
        count = lfs2_file_write(fs, &file, manifest_magic, sizeof(manifest_magic));
        if (count != sizeof(manifest_magic)) status = count < 0 ? (int)count : LFS2_ERR_IO;
    }
    if (status == 0) {
        count = lfs2_file_write(fs, &file, header, sizeof(header));
        if (count != sizeof(header)) status = count < 0 ? (int)count : LFS2_ERR_IO;
    }
    if (status == 0) {
        count = lfs2_file_write(fs, &file, path, (lfs2_size_t)length);
        if (count != (lfs2_ssize_t)length) status = count < 0 ? (int)count : LFS2_ERR_IO;
    }
    close_status = lfs2_file_close(fs, &file);
    return status < 0 ? status : close_status;
}

static uint64_t update_fingerprint(uint64_t value, const void *data, size_t size)
{
    const uint8_t *bytes = data;
    size_t i;
    for (i = 0; i < size; ++i) value = (value ^ bytes[i]) * UINT64_C(1099511628211);
    return value;
}

static void encode_baseline(uint8_t baseline[BASELINE_SIZE], uint64_t fingerprint, uint32_t size)
{
    unsigned i;
    baseline[0] = 1;
    for (i = 0; i < 8; ++i) baseline[i + 1] = (uint8_t)(fingerprint >> (8 * i));
    for (i = 0; i < 4; ++i) baseline[i + 9] = (uint8_t)(size >> (8 * i));
}

static int file_baseline(lfs2_t *fs, const char *path, uint8_t baseline[BASELINE_SIZE])
{
    uint64_t fingerprint = UINT64_C(14695981039346656037);
    lfs2_file_t file;
    char buffer[1024];
    lfs2_ssize_t count;
    uint32_t size = 0;
    int status, close_status;
    status = lfs2_file_open(fs, &file, path, LFS2_O_RDONLY);
    if (status < 0) return status;
    for (;;) {
        count = lfs2_file_read(fs, &file, buffer, sizeof(buffer));
        if (count < 0) { status = (int)count; break; }
        if (count == 0) break;
        size += (uint32_t)count;
        fingerprint = update_fingerprint(fingerprint, buffer, (size_t)count);
    }
    close_status = lfs2_file_close(fs, &file);
    if (status == 0 && close_status < 0) status = close_status;
    if (status == 0) encode_baseline(baseline, fingerprint, size);
    return status;
}

static bool supported_file(const char *name)
{
    static const char *extensions[] = {
        "py", "mpy", "bin", "txt", "json", "ujson",
        "dat", "ch8", "mid", "tsh", "bas", "ima"
    };
    const char *extension = strrchr(name, '.');
    size_t i, j;
    if (extension == NULL) return false;
    ++extension;
    for (i = 0; i < sizeof(extensions) / sizeof(extensions[0]); ++i) {
        for (j = 0; extension[j] != '\0' && extensions[i][j] != '\0'; ++j)
            if (tolower((unsigned char)extension[j]) != extensions[i][j]) break;
        if (extension[j] == '\0' && extensions[i][j] == '\0') return true;
    }
    return false;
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

static int copy_file(lfs2_t *fs, int directory, const char *name, const char *game_dir, bool *preserved)
{
    char target[MAX_GUEST_PATH], buffer[1024];
    struct stat info;
    lfs2_file_t file;
    size_t total = 0;
    uint8_t baseline[BASELINE_SIZE], current[BASELINE_SIZE];
    uint64_t fingerprint = UINT64_C(14695981039346656037);
    struct lfs2_info stored_info;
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
    if (status < 0) {
        if (close(fd) != 0 && status == 0) status = LFS2_ERR_IO;
        return status;
    }
    status = lfs2_stat(fs, target, &stored_info);
    if (status == 0) {
        result = (int)lfs2_getattr(fs, target, BASELINE_ATTRIBUTE, baseline, sizeof(baseline));
        if (result != LFS2_ERR_NOATTR && (result != BASELINE_SIZE || baseline[0] != 1)) {
            close(fd);
            return result < 0 ? result : LFS2_ERR_CORRUPT;
        }
        if (stored_info.size > MAX_COMPANION_SIZE) {
            *preserved = true;
            if (close(fd) != 0) return LFS2_ERR_IO;
            return 0;
        }
        status = file_baseline(fs, target, current);
        if (status < 0) { close(fd); return status; }
        if (matches) {
            if (result == LFS2_ERR_NOATTR || memcmp(baseline, current, sizeof(current)) != 0)
                status = lfs2_setattr(fs, target, BASELINE_ATTRIBUTE, current, sizeof(current));
            if (close(fd) != 0 && status == 0) status = LFS2_ERR_IO;
            return status;
        }
        if (result == LFS2_ERR_NOATTR || memcmp(baseline, current, sizeof(current)) != 0) {
            *preserved = true;
            if (close(fd) != 0) return LFS2_ERR_IO;
            return 0;
        }
    } else if (status != LFS2_ERR_NOENT) {
        close(fd);
        return status;
    }
    status = 0;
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
        fingerprint = update_fingerprint(fingerprint, buffer, (size_t)count);
        result = (int)lfs2_file_write(fs, &file, buffer, (lfs2_size_t)count);
        if (result != count) status = result < 0 ? result : LFS2_ERR_IO;
    }
    if (status == 0 && total != (size_t)info.st_size) status = LFS2_ERR_IO;
    result = lfs2_file_close(fs, &file);
    if (status == 0 && result < 0) status = result;
    if (status == 0) {
        encode_baseline(baseline, fingerprint, (uint32_t)total);
        status = lfs2_setattr(fs, target, BASELINE_ATTRIBUTE, baseline, sizeof(baseline));
    }
    if (close(fd) != 0 && status == 0) status = LFS2_ERR_IO;
    return status;
}

static int copy_directory(lfs2_t *fs, int fd, const char *game_dir, const char *game_name,
                          unsigned depth, companion_context *context)
{
    struct dirent *entry;
    struct stat info;
    DIR *dir;
    int status = 0;
    dir = fdopendir(fd);
    if (dir == NULL) { close(fd); return LFS2_ERR_IO; }
    for (;;) {
        char child[MAX_GUEST_PATH];
        struct lfs2_info guest_info;
        bool tracked;
        size_t length, records;
        int child_fd, written;
        errno = 0;
        entry = readdir(dir);
        if (entry == NULL) {
            if (errno != 0) status = LFS2_ERR_IO;
            break;
        }
        if (entry->d_name[0] == '.') continue;
        if (fstatat(fd, entry->d_name, &info, AT_SYMLINK_NOFOLLOW) != 0) {
            status = LFS2_ERR_IO;
            break;
        }
        if (S_ISLNK(info.st_mode)) { status = LFS2_ERR_INVAL; break; }
        if (S_ISDIR(info.st_mode)) {
            if (depth >= MAX_COMPANION_DEPTH || ++context->directories > MAX_COMPANION_DIRS) {
                status = LFS2_ERR_FBIG;
                break;
            }
            written = snprintf(child, sizeof(child), "%s/%s", game_dir, entry->d_name);
            if (written < 0 || (size_t)written >= sizeof(child)) {
                status = LFS2_ERR_NAMETOOLONG;
                break;
            }
            if ((size_t)written + 1 >= sizeof(child)) { status = LFS2_ERR_NAMETOOLONG; break; }
            child[written] = '/';
            child[written + 1] = '\0';
            status = manifest_contains(fs, child, &tracked, &records);
            child[written] = '\0';
            if (status < 0) break;
            status = lfs2_stat(fs, child, &guest_info);
            if (status == LFS2_ERR_NOENT && tracked) {
                *context->preserved = true;
                status = 0;
                continue;
            }
            if (status < 0 && status != LFS2_ERR_NOENT) break;
            if (!tracked && records >= MAX_MANIFEST_RECORDS) { status = LFS2_ERR_FBIG; break; }
            child_fd = openat(fd, entry->d_name, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
            if (child_fd < 0) { status = LFS2_ERR_IO; break; }
            status = lfs2_mkdir(fs, child);
            if (status == LFS2_ERR_EXIST) {
                struct lfs2_info guest_info;
                status = lfs2_stat(fs, child, &guest_info);
                if (status == 0 && guest_info.type != LFS2_TYPE_DIR) status = LFS2_ERR_NOTDIR;
            }
            if (status < 0) { close(child_fd); break; }
            if (!tracked) {
                child[written] = '/';
                child[written + 1] = '\0';
                status = manifest_add(fs, child);
                child[written] = '\0';
                if (status < 0) { close(child_fd); break; }
            }
            status = copy_directory(fs, child_fd, child, game_name, depth + 1, context);
            if (status < 0) break;
            continue;
        }
        if (!supported_file(entry->d_name)) continue;
        length = strlen(entry->d_name);
        if (depth == 0 && length == strlen(game_name) + 3 && entry->d_name[length - 3] == '.' &&
            memcmp(entry->d_name, game_name, length - 3) == 0 &&
            tolower((unsigned char)entry->d_name[length - 2]) == 'p' &&
            tolower((unsigned char)entry->d_name[length - 1]) == 'y') continue;
        if (++context->files > MAX_COMPANION_FILES) { status = LFS2_ERR_FBIG; break; }
        written = snprintf(child, sizeof(child), "%s/%s", game_dir, entry->d_name);
        if (written < 0 || (size_t)written >= sizeof(child)) {
            status = LFS2_ERR_NAMETOOLONG;
            break;
        }
        status = manifest_contains(fs, child, &tracked, &records);
        if (status < 0) break;
        status = lfs2_stat(fs, child, &guest_info);
        if (status == LFS2_ERR_NOENT && tracked) {
            *context->preserved = true;
            status = 0;
            continue;
        }
        if (status < 0 && status != LFS2_ERR_NOENT) break;
        if (!tracked && records >= MAX_MANIFEST_RECORDS) { status = LFS2_ERR_FBIG; break; }
        status = copy_file(fs, fd, entry->d_name, game_dir, context->preserved);
        if (status < 0) break;
        if (!tracked) {
            status = manifest_add(fs, child);
            if (status < 0) break;
        }
    }
    if (closedir(dir) != 0 && status == 0) status = LFS2_ERR_IO;
    return status;
}

int thumbulator_stage_companions(lfs2_t *fs, const char *host_dir,
                                const char *game_dir, const char *game_name, bool *preserved)
{
    companion_context context = { 0, 0, preserved };
    int fd;
    if (host_dir[0] == '\0') return 0;
    fd = open(host_dir, O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (fd < 0) return LFS2_ERR_IO;
    return copy_directory(fs, fd, game_dir, game_name, 0, &context);
}
#else
int thumbulator_stage_companions(lfs2_t *fs, const char *host_dir,
                                const char *game_dir, const char *game_name, bool *preserved)
{
    (void)fs; (void)game_dir; (void)game_name; (void)preserved;
    return host_dir[0] == '\0' ? 0 : LFS2_ERR_INVAL;
}
#endif
