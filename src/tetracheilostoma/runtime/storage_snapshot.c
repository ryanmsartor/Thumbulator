// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "storage_snapshot.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum {
    SNAPSHOT_MAX_SIZE = 32 * 1024 * 1024,
    SNAPSHOT_MAX_FILES = 4096,
    SNAPSHOT_MAX_PATH = 1024,
    SNAPSHOT_MAX_FILE = 4 * 1024 * 1024
};

static const uint8_t snapshot_magic[8] = { 'T', 'E', 'T', 'A', 'F', 'I', 'L', 'E' };

typedef struct {
    char *path;
    uint8_t *data;
    size_t length;
    bool directory;
} snapshot_file;

typedef struct {
    snapshot_file *files;
    size_t count, capacity, length;
} snapshot_list;

static int add_entry(snapshot_list *list, const char *path, const uint8_t *data,
                     size_t length, bool directory)
{
    size_t path_length = strlen(path) + 1;
    snapshot_file *files;
    uint8_t *copy_data;
    char *copy_path;
    if (list->count >= SNAPSHOT_MAX_FILES || path_length > SNAPSHOT_MAX_PATH ||
        length > SNAPSHOT_MAX_FILE ||
        list->length > SNAPSHOT_MAX_SIZE - 12 - path_length - length)
        return EFBIG;
    if (list->count == list->capacity) {
        size_t capacity = list->capacity == 0 ? 16 : list->capacity * 2;
        if (capacity > SNAPSHOT_MAX_FILES) capacity = SNAPSHOT_MAX_FILES;
        files = realloc(list->files, capacity * sizeof(*files));
        if (files == NULL) return ENOMEM;
        list->files = files;
        list->capacity = capacity;
    }
    copy_path = malloc(path_length);
    copy_data = length == 0 ? malloc(1) : malloc(length);
    if (copy_path == NULL || copy_data == NULL) {
        free(copy_path);
        free(copy_data);
        return ENOMEM;
    }
    memcpy(copy_path, path, path_length);
    if (length != 0) memcpy(copy_data, data, length);
    list->files[list->count++] = (snapshot_file){ copy_path, copy_data, length, directory };
    list->length += 12 + path_length + length;
    return 0;
}

static void free_list(snapshot_list *list)
{
    for (size_t i = 0; i < list->count; ++i) {
        free(list->files[i].path);
        free(list->files[i].data);
    }
    free(list->files);
    *list = (snapshot_list){ 0 };
}

static int read_regular(int directory, const char *name, uint8_t **data, size_t *length)
{
    struct stat status;
    uint8_t *bytes;
    size_t used = 0;
    int fd = openat(directory, name, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) return errno;
    if (fstat(fd, &status) != 0 || !S_ISREG(status.st_mode) ||
        status.st_size < 0 || status.st_size > SNAPSHOT_MAX_FILE) {
        int error = errno == 0 ? EINVAL : errno;
        close(fd);
        return error;
    }
    bytes = malloc(status.st_size == 0 ? 1 : (size_t)status.st_size);
    if (bytes == NULL) { close(fd); return ENOMEM; }
    while (used < (size_t)status.st_size) {
        ssize_t count = read(fd, bytes + used, (size_t)status.st_size - used);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            int error = count == 0 ? EIO : errno;
            close(fd);
            free(bytes);
            return error;
        }
        used += (size_t)count;
    }
    if (close(fd) != 0) { free(bytes); return errno; }
    *data = bytes;
    *length = used;
    return 0;
}

static int collect_directory(int directory, const char *prefix, snapshot_list *list)
{
    int iterator = dup(directory), error = 0;
    DIR *stream;
    struct dirent *entry;
    if (iterator < 0) return errno;
    stream = fdopendir(iterator);
    if (stream == NULL) { close(iterator); return errno; }
    while ((entry = readdir(stream)) != NULL) {
        struct stat status;
        char path[SNAPSHOT_MAX_PATH + 1];
        uint8_t *data;
        size_t length;
        int written;
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) continue;
        if (fstatat(directory, entry->d_name, &status, AT_SYMLINK_NOFOLLOW) != 0) {
            error = errno;
            break;
        }
        written = snprintf(path, sizeof(path), "%s%s%s", prefix,
                           prefix[0] == '\0' ? "" : "/", entry->d_name);
        if (written < 0 || (size_t)written >= sizeof(path)) { error = ENAMETOOLONG; break; }
        if (S_ISDIR(status.st_mode)) {
            int child = openat(directory, entry->d_name,
                               O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
            if (child < 0) { error = errno; break; }
            error = add_entry(list, path, NULL, 0, true);
            if (error != 0) { close(child); break; }
            error = collect_directory(child, path, list);
            close(child);
            if (error != 0) break;
        } else if (S_ISREG(status.st_mode)) {
            error = read_regular(directory, entry->d_name, &data, &length);
            if (error == 0) error = add_entry(list, path, data, length, false);
            free(data);
            if (error != 0) break;
        } else {
            error = ELOOP;
            break;
        }
    }
    if (closedir(stream) != 0 && error == 0) error = errno;
    return error;
}

static void put_u32(uint8_t *data, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) data[i] = (uint8_t)(value >> (i * 8));
}

static int compare_files(const void *left, const void *right)
{
    const snapshot_file *a = left, *b = right;
    return strcmp(a->path, b->path);
}

static uint32_t get_u32(const uint8_t *data)
{
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 |
           (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

int tetracheilostoma_storage_snapshot_capture(const char *root, uint8_t **data,
                                              size_t *length)
{
    snapshot_list list = { 0 };
    int directory, error;
    uint8_t *output;
    size_t offset = 24, total;
    if (root == NULL || data == NULL || length == NULL) return EINVAL;
    *data = NULL;
    *length = 0;
    directory = open(root, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
    if (directory < 0) return errno;
    error = collect_directory(directory, "", &list);
    close(directory);
    if (error != 0) { free_list(&list); return error; }
    qsort(list.files, list.count, sizeof(*list.files), compare_files);
    total = 24 + list.length;
    output = malloc(total);
    if (output == NULL) { free_list(&list); return ENOMEM; }
    memcpy(output, snapshot_magic, sizeof(snapshot_magic));
    put_u32(output + 8, 1);
    put_u32(output + 12, (uint32_t)list.count);
    put_u32(output + 16, (uint32_t)total);
    put_u32(output + 20, 0);
    for (size_t i = 0; i < list.count; ++i) {
        size_t path_length = strlen(list.files[i].path) + 1;
        put_u32(output + offset, (uint32_t)path_length);
        put_u32(output + offset + 4, (uint32_t)list.files[i].length);
        put_u32(output + offset + 8, list.files[i].directory ? 1u : 0u);
        memcpy(output + offset + 12, list.files[i].path, path_length);
        offset += 12 + path_length;
        memcpy(output + offset, list.files[i].data, list.files[i].length);
        offset += list.files[i].length;
    }
    free_list(&list);
    *data = output;
    *length = total;
    return 0;
}

static bool valid_path(const uint8_t *path, size_t length)
{
    if (length < 2 || length > SNAPSHOT_MAX_PATH || path[0] == '/' ||
        path[length - 1] != '\0') return false;
    for (size_t begin = 0, i = 0; i < length - 1; ++i) {
        if (path[i] == '\\' || path[i] < 32 || path[i] == 127) return false;
        if (path[i] == '/') {
            size_t segment = i - begin;
            if (segment == 0 || (segment == 1 && path[begin] == '.') ||
                (segment == 2 && path[begin] == '.' && path[begin + 1] == '.'))
                return false;
            begin = i + 1;
        } else if (i + 1 == length - 1) {
            size_t segment = i + 1 - begin;
            if (segment == 0 || (segment == 1 && path[begin] == '.') ||
                (segment == 2 && path[begin] == '.' && path[begin + 1] == '.'))
                return false;
        }
    }
    return true;
}

static void remove_contents(int directory)
{
    int iterator = dup(directory);
    DIR *stream = fdopendir(iterator);
    struct dirent *entry;
    if (stream == NULL) { if (iterator >= 0) close(iterator); return; }
    while ((entry = readdir(stream)) != NULL) {
        struct stat status;
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0 ||
            fstatat(directory, entry->d_name, &status, AT_SYMLINK_NOFOLLOW) != 0) continue;
        if (S_ISDIR(status.st_mode)) {
            int child = openat(directory, entry->d_name,
                               O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
            if (child >= 0) {
                remove_contents(child);
                close(child);
            }
            (void)unlinkat(directory, entry->d_name, AT_REMOVEDIR);
        } else {
            (void)unlinkat(directory, entry->d_name, 0);
        }
    }
    closedir(stream);
}

static int write_snapshot_entry(int root, const char *path, const uint8_t *data,
                                size_t length, bool is_directory)
{
    char component[SNAPSHOT_MAX_PATH + 1];
    const char *cursor = path;
    int directory_fd = dup(root), file = -1, error = 0;
    if (directory_fd < 0) return errno;
    while ((cursor = strchr(cursor, '/')) != NULL) {
        size_t length_component = (size_t)(cursor - path);
        int next;
        memcpy(component, path, length_component);
        component[length_component] = '\0';
        if (mkdirat(directory_fd, component, 0700) != 0 && errno != EEXIST) {
            error = errno;
            break;
        }
        next = openat(directory_fd, component, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
        if (next < 0) { error = errno; break; }
        close(directory_fd);
        directory_fd = next;
        path = cursor + 1;
        cursor = path;
    }
    if (error == 0 && is_directory) {
        if (mkdirat(directory_fd, path, 0700) != 0 && errno != EEXIST) error = errno;
    } else if (error == 0) {
        file = openat(directory_fd, path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
    }
    if (!is_directory && file < 0 && error == 0) error = errno;
    for (size_t offset = 0; !is_directory && error == 0 && offset < length;) {
        ssize_t count = write(file, data + offset, length - offset);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) { error = count == 0 ? EIO : errno; break; }
        offset += (size_t)count;
    }
    if (file >= 0 && close(file) != 0 && error == 0) error = errno;
    close(directory_fd);
    return error;
}

bool tetracheilostoma_storage_snapshot_restore(const char *root,
                                               const uint8_t *data, size_t length)
{
    uint32_t count, total;
    snapshot_file *files = NULL;
    size_t offset = 24;
    int directory, error = 0;
    if (root == NULL || data == NULL || length < 24 || length > SNAPSHOT_MAX_SIZE ||
        memcmp(data, snapshot_magic, sizeof(snapshot_magic)) != 0 ||
        get_u32(data + 8) != 1 || get_u32(data + 16) != length ||
        get_u32(data + 20) != 0)
        return false;
    count = get_u32(data + 12);
    total = count;
    if (total > SNAPSHOT_MAX_FILES) return false;
    files = calloc(total == 0 ? 1 : total, sizeof(*files));
    if (files == NULL) return false;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t path_length, file_length;
        if (length - offset < 12) goto invalid;
        path_length = get_u32(data + offset);
        file_length = get_u32(data + offset + 4);
        uint32_t type = get_u32(data + offset + 8);
        if (type > 1 ||
            path_length > length - offset - 12 ||
            file_length > SNAPSHOT_MAX_FILE ||
            file_length > length - offset - 12 - path_length ||
            !valid_path(data + offset + 12, path_length)) goto invalid;
        if (type == 1 && file_length != 0) goto invalid;
        files[i].path = malloc(path_length);
        if (files[i].path == NULL) goto invalid;
        memcpy(files[i].path, data + offset + 12, path_length);
        files[i].length = file_length;
        files[i].directory = type == 1;
        offset += 12 + path_length;
        files[i].data = (uint8_t *)(data + offset);
        offset += file_length;
    }
    if (offset != length) goto invalid;
    directory = open(root, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
    if (directory < 0) goto invalid;
    remove_contents(directory);
    for (uint32_t i = 0; i < count; ++i) {
        error = write_snapshot_entry(directory, files[i].path, files[i].data,
                                     files[i].length, files[i].directory);
        if (error != 0) break;
    }
    close(directory);
    for (uint32_t i = 0; i < count; ++i) free(files[i].path);
    free(files);
    return error == 0;
invalid:
    for (uint32_t i = 0; i < count; ++i) free(files[i].path);
    free(files);
    return false;
}
