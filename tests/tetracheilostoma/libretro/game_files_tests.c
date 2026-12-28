// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "game_files.h"

#include <errno.h>
#include <fcntl.h>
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

static int write_file(const char *path, const void *data, size_t length)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    size_t done = 0;
    if (fd < 0) return errno;
    while (done < length) {
        ssize_t count = write(fd, (const uint8_t *)data + done, length - done);
        if (count < 0 && errno == EINTR) continue;
        if (count <= 0) {
            int error = count == 0 ? EIO : errno;
            close(fd);
            return error;
        }
        done += (size_t)count;
    }
    return close(fd) == 0 ? 0 : errno;
}

static const tetracheilostoma_process_file *find_file(const tetracheilostoma_game_files *files, const char *name)
{
    size_t i;
    for (i = 0; i < files->count; ++i) {
        const char *candidate = files->items[i].name;
        const char *relative = strncmp(candidate, "Games/", 6) == 0 ? strchr(candidate + 6, '/') : NULL;
        if (strcmp(candidate, name) == 0 || (relative != NULL && strcmp(relative + 1, name) == 0))
            return &files->items[i];
    }
    return NULL;
}

int main(void)
{
    static const char main_source[] = "import events\n";
    static const char event_source[] = "VALUE = 42\n";
    static const uint8_t asset[] = { 0, 1, 0xff };
    char directory[] = "/tmp/thumbulator-game-files-XXXXXX";
    char path[256], target[256];
    uint8_t *large;
    tetracheilostoma_game_files files;
    const tetracheilostoma_process_file *file;
    CHECK(mkdtemp(directory) != NULL);
    CHECK(snprintf(path, sizeof(path), "%s/main.py", directory) < (int)sizeof(path));
    CHECK(write_file(path, main_source, sizeof(main_source) - 1) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/events.py", directory) < (int)sizeof(path));
    CHECK(write_file(path, event_source, sizeof(event_source) - 1) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/asset.bin", directory) < (int)sizeof(path));
    CHECK(write_file(path, asset, sizeof(asset)) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/ignored.md", directory) < (int)sizeof(path));
    CHECK(write_file(path, "ignored", 7) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/empty.txt", directory) < (int)sizeof(path));
    CHECK(write_file(path, "", 0) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/settings.cfg", directory) < (int)sizeof(path));
    CHECK(write_file(path, "settings", 8) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/scores.sav", directory) < (int)sizeof(path));
    CHECK(write_file(path, "scores", 6) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/video.mvf", directory) < (int)sizeof(path));
    CHECK(write_file(path, asset, sizeof(asset)) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/audio.zdp", directory) < (int)sizeof(path));
    CHECK(write_file(path, asset, sizeof(asset)) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/assets", directory) < (int)sizeof(path));
    CHECK(mkdir(path, 0700) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/assets/asset.bin", directory) < (int)sizeof(path));
    CHECK(write_file(path, "nested", 6) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/assets/main.py", directory) < (int)sizeof(path));
    CHECK(write_file(path, "nested main", 11) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/assets/loop", directory) < (int)sizeof(path));
    CHECK(symlink("..", path) == 0);
    CHECK(snprintf(target, sizeof(target), "%s/linked.py", directory) < (int)sizeof(target));
    CHECK(snprintf(path, sizeof(path), "%s/events.py", directory) < (int)sizeof(path));
    CHECK(symlink(path, target) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/main.py", directory) < (int)sizeof(path));
    CHECK(tetracheilostoma_game_files_load(path, &files) == 0 && files.count == 9);
    file = find_file(&files, "events.py");
    CHECK(file != NULL && file->length == sizeof(event_source) - 1 &&
          memcmp(file->data, event_source, file->length) == 0);
    CHECK(strncmp(file->name, "Games/", 6) == 0);
    CHECK(strstr(file->name, "/main.py/") == NULL);
    CHECK(strstr(file->name, strrchr(directory, '/') + 1) != NULL);
    file = find_file(&files, "asset.bin");
    CHECK(file != NULL && file->length == sizeof(asset) && memcmp(file->data, asset, sizeof(asset)) == 0);
    file = find_file(&files, "empty.txt");
    CHECK(file != NULL && file->length == 0);
    file = find_file(&files, "assets/asset.bin");
    CHECK(file != NULL && file->length == 6 && memcmp(file->data, "nested", 6) == 0);
    CHECK(find_file(&files, "assets/main.py") != NULL);
    CHECK(find_file(&files, "settings.cfg") != NULL && find_file(&files, "scores.sav") != NULL);
    CHECK(find_file(&files, "assets/loop/events.py") == NULL);
    CHECK(find_file(&files, "video.mvf") != NULL && find_file(&files, "audio.zdp") != NULL);
    CHECK(find_file(&files, "ignored.md") == NULL && find_file(&files, "linked.py") == NULL &&
          find_file(&files, "main.py") == NULL);
    tetracheilostoma_game_files_free(&files);
    CHECK(tetracheilostoma_game_files_load(NULL, &files) == 0 && files.count == 0);
    tetracheilostoma_game_files_free(&files);
    large = malloc(1024 * 1024 + 1);
    CHECK(large != NULL);
    memset(large, 'x', 1024 * 1024 + 1);
    CHECK(snprintf(path, sizeof(path), "%s/large.bin", directory) < (int)sizeof(path));
    CHECK(write_file(path, large, 1024 * 1024 + 1) == 0);
    free(large);
    CHECK(snprintf(path, sizeof(path), "%s/main.py", directory) < (int)sizeof(path));
    CHECK(tetracheilostoma_game_files_load(path, &files) == EFBIG && files.count == 0);
    CHECK(snprintf(path, sizeof(path), "%s/main.py", directory) < (int)sizeof(path));
    CHECK(unlink(path) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/events.py", directory) < (int)sizeof(path));
    CHECK(unlink(path) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/asset.bin", directory) < (int)sizeof(path));
    CHECK(unlink(path) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/ignored.md", directory) < (int)sizeof(path));
    CHECK(unlink(path) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/empty.txt", directory) < (int)sizeof(path));
    CHECK(unlink(path) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/video.mvf", directory) < (int)sizeof(path));
    CHECK(unlink(path) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/audio.zdp", directory) < (int)sizeof(path));
    CHECK(unlink(path) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/assets/asset.bin", directory) < (int)sizeof(path)); CHECK(unlink(path) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/assets/main.py", directory) < (int)sizeof(path)); CHECK(unlink(path) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/assets/loop", directory) < (int)sizeof(path)); CHECK(unlink(path) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/assets", directory) < (int)sizeof(path)); CHECK(rmdir(path) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/settings.cfg", directory) < (int)sizeof(path)); CHECK(unlink(path) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/scores.sav", directory) < (int)sizeof(path)); CHECK(unlink(path) == 0);
    CHECK(unlink(target) == 0);
    CHECK(snprintf(path, sizeof(path), "%s/large.bin", directory) < (int)sizeof(path));
    CHECK(unlink(path) == 0 && rmdir(directory) == 0);
    return 0;
}
