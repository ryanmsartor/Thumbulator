// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "game_storage.h"
#include "worker_files.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Open a directory without ever following a link supplied by game content. */
static int directory_at(int parent, const char *name)
{
    if (mkdirat(parent, name, 0700) != 0 && errno != EEXIST) return -1;
    return openat(parent, name, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
}

static int same_file(int left_dir, int right_dir, const char *name, bool *same)
{
    char a[8192], b[8192];
    int left = -1, right = -1, error = 0;
    struct stat ls, rs;
    *same = false;
    left = openat(left_dir, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (left < 0) return errno;
    right = openat(right_dir, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (right < 0) { error = errno; goto done; }
    if (fstat(left, &ls) != 0 || fstat(right, &rs) != 0) { error = errno; goto done; }
    if (!S_ISREG(ls.st_mode) || !S_ISREG(rs.st_mode) || ls.st_size != rs.st_size) goto done;
    for (;;) {
        ssize_t x, total = 0;
        do { x = read(left, a, sizeof(a)); } while (x < 0 && errno == EINTR);
        if (x < 0) { error = errno; break; }
        while (total < x) {
            ssize_t y;
            do { y = read(right, b + total, (size_t)(x - total)); } while (y < 0 && errno == EINTR);
            if (y < 0) { error = errno; break; }
            if (y == 0) break;
            total += y;
        }
        if (error != 0 || total != x || memcmp(a, b, (size_t)x) != 0) break;
        if (x == 0) { *same = true; break; }
    }
done:
    if (left >= 0) close(left);
    if (right >= 0) close(right);
    return error;
}

/* Copy through a temporary file so an interrupted refresh cannot truncate data. */
static int copy_file(int source_dir, int target_dir, const char *name)
{
    static unsigned serial;
    char buffer[8192], temp[80];
    int source, target = -1, error = 0;
    unsigned attempt;
    source = openat(source_dir, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (source < 0) return errno;
    for (attempt = 0; attempt < 100; ++attempt) {
        snprintf(temp, sizeof(temp), ".tetra-seed-%ld-%u", (long)getpid(), serial++);
        target = openat(target_dir, temp, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (target >= 0 || errno != EEXIST) break;
    }
    if (target < 0) { error = errno; goto done; }
    for (;;) {
        ssize_t count, offset = 0;
        do { count = read(source, buffer, sizeof(buffer)); } while (count < 0 && errno == EINTR);
        if (count < 0) { error = errno; break; }
        if (count == 0) break;
        while (offset < count) {
            ssize_t written = write(target, buffer + offset, (size_t)(count - offset));
            if (written < 0 && errno == EINTR) continue;
            if (written <= 0) { error = written == 0 ? EIO : errno; break; }
            offset += written;
        }
        if (error != 0) break;
    }
    if (close(target) != 0 && error == 0) error = errno;
    target = -1;
    if (error == 0 && renameat(target_dir, temp, target_dir, name) != 0) error = errno;
    if (error != 0) (void)unlinkat(target_dir, temp, 0);
done:
    if (target >= 0) close(target);
    close(source);
    return error;
}

/* Refresh an asset only if the user has not modified or deleted its last seed. */
static int seed_tree(int source, int data, int baseline)
{
    int iterator = dup(source);
    DIR *stream;
    struct dirent *entry;
    int error = 0;
    if (iterator < 0) return errno;
    stream = fdopendir(iterator);
    if (stream == NULL) { error = errno; close(iterator); return error; }
    while ((entry = readdir(stream)) != NULL) {
        struct stat source_stat, data_stat, base_stat;
        bool data_exists, base_exists, same = false;
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        if (fstatat(source, entry->d_name, &source_stat, AT_SYMLINK_NOFOLLOW) != 0) { error = errno; break; }
        if (S_ISDIR(source_stat.st_mode)) {
            int s = openat(source, entry->d_name, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
            int d = -1, b = -1;
            if (s < 0) error = errno;
            if (error == 0 && (d = directory_at(data, entry->d_name)) < 0) error = errno;
            if (error == 0 && (b = directory_at(baseline, entry->d_name)) < 0) error = errno;
            if (error == 0) error = seed_tree(s, d, b);
            if (s >= 0) close(s);
            if (d >= 0) close(d);
            if (b >= 0) close(b);
            if (error != 0) break;
            continue;
        }
        if (!S_ISREG(source_stat.st_mode)) continue;
        data_exists = fstatat(data, entry->d_name, &data_stat, AT_SYMLINK_NOFOLLOW) == 0;
        if (!data_exists && errno != ENOENT) { error = errno; break; }
        base_exists = fstatat(baseline, entry->d_name, &base_stat, AT_SYMLINK_NOFOLLOW) == 0;
        if (!base_exists && errno != ENOENT) { error = errno; break; }
        if (data_exists && base_exists && S_ISREG(data_stat.st_mode) && S_ISREG(base_stat.st_mode)) {
            error = same_file(data, baseline, entry->d_name, &same);
            if (error != 0) break;
        }
        if (same) {
            bool unchanged = false;
            error = same_file(source, baseline, entry->d_name, &unchanged);
            if (error != 0) break;
            if (unchanged) continue;
        }
        if ((!data_exists && !base_exists) || same) {
            error = copy_file(source, data, entry->d_name);
            if (error == 0) error = copy_file(source, baseline, entry->d_name);
            if (error != 0) break;
        }
    }
    if (closedir(stream) != 0 && error == 0) error = errno;
    return error;
}

static bool valid_component(const char *name, size_t length)
{
    size_t i;
    if (length == 0 || length > 255 || (length == 1 && name[0] == '.') ||
        (length == 2 && name[0] == '.' && name[1] == '.')) return false;
    for (i = 0; i < length; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (c == '/' || c == '\\' || c < 32 || c == 127) return false;
    }
    return true;
}

static int game_name(const tetracheilostoma_process_start *start, char *name, size_t size)
{
    const char *begin = NULL, *end = NULL, *slash, *dot;
    size_t i, length;
    for (i = 0; i < start->file_count; ++i) {
        tetracheilostoma_process_file file;
        if (start->files != NULL) file = start->files[i];
        else if (!tetracheilostoma_process_start_file(start, i, &file)) return EPROTO;
        if (strncmp(file.name, "Games/", 6) == 0 && (end = strchr(file.name + 6, '/')) != NULL) {
            begin = file.name + 6;
            break;
        }
    }
    if (begin == NULL) {
        slash = strrchr(start->name, '/');
        if (slash != NULL && slash != start->name) {
            begin = slash;
            while (begin > start->name && begin[-1] != '/') --begin;
            end = slash;
        } else {
            begin = slash == NULL ? start->name : slash + 1;
            end = begin + strlen(begin);
            dot = strrchr(begin, '.');
            if (dot != NULL && dot != begin) end = dot;
        }
    }
    length = (size_t)(end - begin);
    if (!valid_component(begin, length) || length >= size) return EINVAL;
    memcpy(name, begin, length); name[length] = '\0';
    return 0;
}

int tetracheilostoma_game_storage_prepare(const tetracheilostoma_process_start *start,
                                          const char *root, const char *save_root,
                                          char *import_path, size_t import_capacity)
{
    char name[256], stage_path[512], storage_path[4096];
    int root_fd = -1, games_fd = -1, source_fd = -1, save_fd = -1, persistent_games = -1;
    int game_fd = -1, data_fd = -1, baseline_fd = -1, error, written;
    error = game_name(start, name, sizeof(name));
    if (error != 0) return error;
    written = snprintf(import_path, import_capacity, "/Games/%s", name);
    if (written < 0 || (size_t)written >= import_capacity) return ENAMETOOLONG;
    written = snprintf(stage_path, sizeof(stage_path), "%s/Games/%s", root, name);
    if (written < 0 || (size_t)written >= sizeof(stage_path)) return ENAMETOOLONG;
    root_fd = open(root, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
    if (root_fd < 0) return errno;
    games_fd = directory_at(root_fd, "Games");
    if (games_fd < 0) { error = errno; goto done; }
    source_fd = directory_at(games_fd, name);
    if (source_fd < 0) { error = errno; goto done; }
    if (save_root == NULL) { error = 0; goto done; }
    written = snprintf(storage_path, sizeof(storage_path), "%s/../Games/%s/data", save_root, name);
    if (written < 0 || (size_t)written >= sizeof(storage_path)) { error = ENAMETOOLONG; goto done; }
    save_fd = open(save_root, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
    if (save_fd < 0) { error = errno; goto done; }
    { int parent = openat(save_fd, "..", O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
      if (parent < 0) { error = errno; goto done; }
      persistent_games = directory_at(parent, "Games");
      close(parent); }
    if (persistent_games < 0) { error = errno; goto done; }
    game_fd = directory_at(persistent_games, name);
    if (game_fd < 0) { error = errno; goto done; }
    data_fd = directory_at(game_fd, "data");
    if (data_fd < 0) { error = errno; goto done; }
    baseline_fd = directory_at(game_fd, "baseline");
    if (baseline_fd < 0) { error = errno; goto done; }
    error = seed_tree(source_fd, data_fd, baseline_fd);
    if (error != 0) goto done;
    close(source_fd); source_fd = -1;
    tetracheilostoma_worker_files_remove_directory(stage_path);
    if (symlinkat(storage_path, games_fd, name) != 0) error = errno;
done:
    if (baseline_fd >= 0) close(baseline_fd);
    if (data_fd >= 0) close(data_fd);
    if (game_fd >= 0) close(game_fd);
    if (persistent_games >= 0) close(persistent_games);
    if (save_fd >= 0) close(save_fd);
    if (source_fd >= 0) close(source_fd);
    if (games_fd >= 0) close(games_fd);
    if (root_fd >= 0) close(root_fd);
    return error;
}

int tetracheilostoma_game_storage_data_path(const tetracheilostoma_process_start *start,
                                            const char *save_root, char *path,
                                            size_t capacity)
{
    char name[256];
    int error, written;
    if (save_root == NULL || path == NULL || capacity == 0) return EINVAL;
    error = game_name(start, name, sizeof(name));
    if (error != 0) return error;
    written = snprintf(path, capacity, "%s/../Games/%s/data", save_root, name);
    return written < 0 || (size_t)written >= capacity ? ENAMETOOLONG : 0;
}
