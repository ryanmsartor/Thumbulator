// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "game_files.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

enum { GAME_FILE_LIMIT = 128, GAME_FILE_SIZE_LIMIT = 256 * 1024 };

static bool supported_name(const char *name)
{
    static const char *const extensions[] = {
        ".py", ".mpy", ".bin", ".txt", ".json", ".ujson", ".dat", ".ch8", ".mid", ".tsh", ".bas", ".ima"
    };
    const char *extension = strrchr(name, '.');
    size_t i;
    if (name[0] == '.' || extension == NULL) return false;
    for (i = 0; i < sizeof(extensions) / sizeof(extensions[0]); ++i)
        if (strcasecmp(extension, extensions[i]) == 0) return true;
    return false;
}

static int read_sibling(int directory_fd, const char *name, const char *staged_name,
                        tetracheilostoma_process_file *file)
{
    struct stat status;
    uint8_t *data;
    size_t done = 0;
    int fd, error = 0;
    fd = openat(directory_fd, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return errno;
    if (fstat(fd, &status) != 0) error = errno;
    else if (!S_ISREG(status.st_mode)) error = EINVAL;
    else if (status.st_size < 0 || (uint64_t)status.st_size > GAME_FILE_SIZE_LIMIT) error = EFBIG;
    if (error != 0) {
        close(fd);
        return error;
    }
    data = malloc(status.st_size == 0 ? 1 : (size_t)status.st_size);
    if (data == NULL) {
        close(fd);
        return ENOMEM;
    }
    while (done < (size_t)status.st_size) {
        ssize_t count = read(fd, data + done, (size_t)status.st_size - done);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            error = count == 0 ? EIO : errno;
            break;
        }
        done += (size_t)count;
    }
    if (close(fd) != 0 && error == 0) error = errno;
    if (error != 0) {
        free(data);
        return error;
    }
    file->name = strdup(staged_name);
    if (file->name == NULL) {
        free(data);
        return ENOMEM;
    }
    file->data = data;
    file->length = done;
    return 0;
}

void tetracheilostoma_game_files_free(tetracheilostoma_game_files *files)
{
    size_t i;
    if (files == NULL) return;
    for (i = 0; i < files->count; ++i) {
        free((void *)files->items[i].name);
        free((void *)files->items[i].data);
    }
    free(files->items);
    *files = (tetracheilostoma_game_files){ 0 };
}

int tetracheilostoma_game_files_load(const char *game_path, tetracheilostoma_game_files *files)
{
    char *directory = NULL, *base, *slash;
    char fallback_folder[256];
    const char *folder;
    struct stat status;
    DIR *stream = NULL;
    struct dirent *entry;
    size_t capacity = 0;
    int source_fd = -1, directory_fd = -1, error = 0;
    if (files == NULL) return EINVAL;
    *files = (tetracheilostoma_game_files){ 0 };
    if (game_path == NULL || game_path[0] == '\0') return 0;
    source_fd = open(game_path, O_RDONLY | O_CLOEXEC);
    if (source_fd < 0) return errno == ENOENT ? 0 : errno;
    if (fstat(source_fd, &status) != 0) error = errno;
    else if (!S_ISREG(status.st_mode)) error = 0;
    if (close(source_fd) != 0 && error == 0) error = errno;
    if (error != 0 || !S_ISREG(status.st_mode)) return error;
    directory = strdup(game_path);
    if (directory == NULL) return ENOMEM;
    folder = strrchr(directory, '/');
    folder = folder == NULL ? directory : folder + 1;
    if (folder[0] == '\0' || strcmp(folder, ".") == 0) {
        char *dot;
        size_t length = strlen(base);
        if (length >= sizeof(fallback_folder)) {
            free(directory);
            return ENAMETOOLONG;
        }
        memcpy(fallback_folder, base, length + 1);
        dot = strrchr(fallback_folder, '.');
        if (dot != NULL && dot != fallback_folder) *dot = '\0';
        folder = fallback_folder;
    }
    slash = strrchr(directory, '/');
    if (slash == NULL) {
        free(directory);
        directory = strdup(".");
        base = strrchr(game_path, '/');
        base = base == NULL ? (char *)game_path : base + 1;
    } else {
        base = slash + 1;
        if (slash == directory) slash[1] = '\0';
        else *slash = '\0';
    }
    if (directory == NULL) return ENOMEM;
    directory_fd = open(directory, O_RDONLY | O_CLOEXEC | O_DIRECTORY);
    if (directory_fd < 0) {
        error = errno;
        goto done;
    }
    stream = fdopendir(dup(directory_fd));
    if (stream == NULL) {
        error = errno;
        goto done;
    }
    while ((entry = readdir(stream)) != NULL) {
        struct stat item_status;
        tetracheilostoma_process_file file = { 0 };
        tetracheilostoma_process_file *items;
        char staged_name[1024];
        int written;
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0 ||
            strcmp(entry->d_name, base) == 0 || !supported_name(entry->d_name)) continue;
        if (fstatat(directory_fd, entry->d_name, &item_status, AT_SYMLINK_NOFOLLOW) != 0) {
            if (errno == ENOENT) continue;
            error = errno;
            break;
        }
        if (!S_ISREG(item_status.st_mode)) continue;
        if (files->count == GAME_FILE_LIMIT) {
            error = E2BIG;
            break;
        }
        written = snprintf(staged_name, sizeof(staged_name), "Games/%s/%s", folder, entry->d_name);
        if (written < 0 || (size_t)written >= sizeof(staged_name)) {
            error = ENAMETOOLONG;
            break;
        }
        error = read_sibling(directory_fd, entry->d_name, staged_name, &file);
        if (error != 0) break;
        if (files->count == capacity) {
            size_t next = capacity == 0 ? 8 : capacity * 2;
            items = realloc(files->items, next * sizeof(*items));
            if (items == NULL) {
                free((void *)file.name);
                free((void *)file.data);
                error = ENOMEM;
                break;
            }
            files->items = items;
            capacity = next;
        }
        files->items[files->count++] = file;
    }
done:
    if (stream != NULL) closedir(stream);
    if (directory_fd >= 0) close(directory_fd);
    free(directory);
    if (error != 0) tetracheilostoma_game_files_free(files);
    return error;
}
