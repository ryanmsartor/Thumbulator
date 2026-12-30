// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "worker_files.h"
#include "source_compat.h"

#include <errno.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int write_file_at(int directory_fd, const char *path, const uint8_t *data, size_t length)
{
    size_t done = 0;
    int fd, parent_fd = directory_fd, error = 0;
    char *path_copy = malloc(strlen(path) + 1), *component, *next;
    if (path_copy == NULL) return ENOMEM;
    strcpy(path_copy, path);
    component = path_copy;
    for (;;) {
        int child_fd;
        next = strchr(component, '/');
        if (next == NULL) break;
        *next = '\0';
        if (mkdirat(parent_fd, component, 0700) != 0 && errno != EEXIST) {
            error = errno;
            break;
        }
        child_fd = openat(parent_fd, component, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
        if (child_fd < 0) {
            error = errno;
            break;
        }
        if (parent_fd != directory_fd) close(parent_fd);
        parent_fd = child_fd;
        component = next + 1;
    }
    if (error != 0) {
        if (parent_fd != directory_fd) close(parent_fd);
        free(path_copy);
        return error;
    }
    fd = openat(parent_fd, component, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (parent_fd != directory_fd) close(parent_fd);
    free(path_copy);
    if (fd < 0) return errno;
    while (done < length) {
        ssize_t count = write(fd, data + done, length - done);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            error = count == 0 ? EIO : errno;
            break;
        }
        done += (size_t)count;
    }
    if (close(fd) != 0 && error == 0) error = errno;
    return error;
}

int tetracheilostoma_worker_files_stage_with_saves(const tetracheilostoma_process_start *start, const char *save_root, char *directory, size_t capacity)
{
    size_t i;
    int directory_fd, error = 0, written;
    unsigned attempt;
    if (start == NULL || directory == NULL || capacity == 0) return EINVAL;
    if (start->file_count == 0 && save_root == NULL) {
        directory[0] = '\0';
        return 0;
    }
    for (attempt = 0; attempt < 1000; ++attempt) {
        written = snprintf(directory, capacity, "/tmp/thumbulator-game-%ld-%u", (long)getpid(), attempt);
        if (written < 0 || (size_t)written >= capacity) return ENAMETOOLONG;
        if (mkdir(directory, 0700) == 0) break;
        if (errno != EEXIST) return errno;
    }
    if (attempt == 1000) return EEXIST;
    directory_fd = open(directory, O_RDONLY | O_CLOEXEC | O_DIRECTORY);
    if (directory_fd < 0) {
        error = errno;
        rmdir(directory);
        return error;
    }
    for (i = 0; i < start->file_count; ++i) {
        tetracheilostoma_process_file file;
        const char *basename;
        char *compatible_source = NULL;
        const uint8_t *file_data;
        size_t file_length;
        if (start->files != NULL) file = start->files[i];
        else if (!tetracheilostoma_process_start_file(start, i, &file)) {
            error = EPROTO;
            break;
        }
        file_data = file.data;
        file_length = file.length;
        {
            size_t name_length = strlen(file.name);
            if (name_length >= 3 && strcmp(file.name + name_length - 3, ".py") == 0) {
                compatible_source = tetracheilostoma_source_strip_emit_decorators(
                    (const char *)file.data, file.length, &file_length);
                if (compatible_source == NULL) {
                    error = ENOMEM;
                    break;
                }
                file_data = (const uint8_t *)compatible_source;
            }
        }
        error = write_file_at(directory_fd, file.name, file_data, file_length);
        basename = strrchr(file.name, '/');
        /* Mirror direct game companions for relative opens, but retain nested
         * paths only in their game directory to avoid basename collisions. */
        if (error == 0 && basename != NULL) {
            const char *relative = file.name;
            if (strncmp(relative, "Games/", 6) == 0) {
                relative = strchr(relative + 6, '/');
                if (relative != NULL) ++relative;
            } else {
                relative = basename + 1;
            }
            if (relative != NULL && strchr(relative, '/') == NULL)
                error = write_file_at(directory_fd, basename + 1, file_data, file_length);
        }
        free(compatible_source);
        if (error != 0) break;
    }
    if (error == 0 && save_root != NULL && symlinkat(save_root, directory_fd, "Saves") != 0) error = errno;
    if (close(directory_fd) != 0 && error == 0) error = errno;
    if (error != 0) tetracheilostoma_worker_files_remove(start, directory);
    return error;
}

int tetracheilostoma_worker_files_stage(const tetracheilostoma_process_start *start, char *directory, size_t capacity)
{
    return tetracheilostoma_worker_files_stage_with_saves(start, NULL, directory, capacity);
}

void tetracheilostoma_worker_files_remove(const tetracheilostoma_process_start *start, const char *directory)
{
    (void)start;
    tetracheilostoma_worker_files_remove_directory(directory);
}

static void remove_entries(int directory_fd)
{
    DIR *stream = fdopendir(dup(directory_fd));
    struct dirent *entry;
    if (stream == NULL) return;
    while ((entry = readdir(stream)) != NULL) {
        struct stat status;
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0 ||
            fstatat(directory_fd, entry->d_name, &status, AT_SYMLINK_NOFOLLOW) != 0) continue;
        if (S_ISDIR(status.st_mode)) {
            int child = openat(directory_fd, entry->d_name, O_RDONLY | O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW);
            if (child >= 0) {
                remove_entries(child);
                close(child);
            }
            (void)unlinkat(directory_fd, entry->d_name, AT_REMOVEDIR);
        } else {
            (void)unlinkat(directory_fd, entry->d_name, 0);
        }
    }
    closedir(stream);
}

void tetracheilostoma_worker_files_remove_directory(const char *directory)
{
    int fd;
    if (directory == NULL || directory[0] == '\0') return;
    fd = open(directory, O_RDONLY | O_CLOEXEC | O_DIRECTORY);
    if (fd < 0) return;
    remove_entries(fd);
    close(fd);
    (void)rmdir(directory);
}
