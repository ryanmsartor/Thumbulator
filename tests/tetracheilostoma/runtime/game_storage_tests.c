// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#define _POSIX_C_SOURCE 200809L
#include "game_storage.h"
#include "storage_snapshot.h"
#include "worker_files.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

static int write_text(const char *path, const char *value)
{
    FILE *f = fopen(path, "w");
    if (!f) return 0;
    if (fputs(value, f) < 0) { fclose(f); return 0; }
    return fclose(f) == 0;
}
static int has_text(const char *path, const char *value)
{
    char text[128];
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    int ok = fgets(text, sizeof(text), f) != NULL && strcmp(text, value) == 0;
    return fclose(f) == 0 && ok;
}
int main(void)
{
    char parent[] = "/tmp/tetra-game-store-XXXXXX", save_root[512], staged[128], import[512], path[512];
    char snapshot_root[512], nested[512];
    uint8_t *snapshot = NULL;
    size_t snapshot_length = 0;
    const char *source = "pass\n";
    tetracheilostoma_process_file files[] = {
        { "Games/Demo/asset.txt", (const uint8_t *)"original", 8 },
        { "Games/Demo/sub/save.cfg", (const uint8_t *)"default", 7 },
        { "Games/Demo/delete.txt", (const uint8_t *)"delete", 6 }
    };
    tetracheilostoma_process_start start = {
        .name = "/Games/Demo/Demo.py", .source = source, .source_length = 5,
        .files = files, .file_count = 3
    };
    CHECK(mkdtemp(parent) != NULL);
    snprintf(snapshot_root, sizeof(snapshot_root), "%s/snapshot", parent);
    snprintf(nested, sizeof(nested), "%s/nested", snapshot_root);
    CHECK(mkdir(snapshot_root, 0700) == 0 && mkdir(nested, 0700) == 0);
    snprintf(nested, sizeof(nested), "%s/empty", snapshot_root);
    CHECK(mkdir(nested, 0700) == 0);
    snprintf(path, sizeof(path), "%s/root.txt", snapshot_root); CHECK(write_text(path, "root"));
    snprintf(path, sizeof(path), "%s/nested/value.txt", snapshot_root); CHECK(write_text(path, "nested"));
    CHECK(tetracheilostoma_storage_snapshot_capture(snapshot_root, &snapshot, &snapshot_length) == 0);
    snprintf(path, sizeof(path), "%s/root.txt", snapshot_root); CHECK(write_text(path, "changed"));
    snprintf(path, sizeof(path), "%s/nested/value.txt", snapshot_root); CHECK(unlink(path) == 0);
    snprintf(path, sizeof(path), "%s/new.txt", snapshot_root); CHECK(write_text(path, "new"));
    snprintf(path, sizeof(path), "%s/empty", snapshot_root); CHECK(rmdir(path) == 0);
    CHECK(tetracheilostoma_storage_snapshot_restore(snapshot_root, snapshot, snapshot_length));
    snprintf(path, sizeof(path), "%s/root.txt", snapshot_root); CHECK(has_text(path, "root"));
    snprintf(path, sizeof(path), "%s/nested/value.txt", snapshot_root); CHECK(has_text(path, "nested"));
    snprintf(path, sizeof(path), "%s/new.txt", snapshot_root); CHECK(access(path, F_OK) != 0);
    snprintf(path, sizeof(path), "%s/empty", snapshot_root);
    CHECK(access(path, F_OK) == 0);
    snapshot[8] ^= 1;
    CHECK(!tetracheilostoma_storage_snapshot_restore(snapshot_root, snapshot, snapshot_length));
    snprintf(path, sizeof(path), "%s/root.txt", snapshot_root); CHECK(has_text(path, "root"));
    free(snapshot);
    snprintf(save_root, sizeof(save_root), "%s/Saves", parent); CHECK(mkdir(save_root, 0700) == 0);
    CHECK(tetracheilostoma_worker_files_stage(&start, staged, sizeof(staged)) == 0);
    CHECK(tetracheilostoma_game_storage_prepare(&start, staged, save_root, import, sizeof(import)) == 0);
    CHECK(strcmp(import, "/Games/Demo") == 0);
    snprintf(path, sizeof(path), "%s/Games/Demo/asset.txt", staged); CHECK(has_text(path, "original"));
    CHECK(write_text(path, "modified"));
    snprintf(path, sizeof(path), "%s/Games/Demo/sub/save.cfg", staged); CHECK(write_text(path, "saved"));
    snprintf(path, sizeof(path), "%s/Games/Demo/delete.txt", staged); CHECK(unlink(path) == 0);
    snprintf(path, sizeof(path), "%s/Games/Demo/score.sav", staged); CHECK(write_text(path, "123"));
    tetracheilostoma_worker_files_remove_directory(staged);
    files[0].data = (const uint8_t *)"updated!"; files[0].length = 8;
    CHECK(tetracheilostoma_worker_files_stage(&start, staged, sizeof(staged)) == 0);
    CHECK(tetracheilostoma_game_storage_prepare(&start, staged, save_root, import, sizeof(import)) == 0);
    snprintf(path, sizeof(path), "%s/Games/Demo/asset.txt", staged); CHECK(has_text(path, "modified"));
    snprintf(path, sizeof(path), "%s/Games/Demo/sub/save.cfg", staged); CHECK(has_text(path, "saved"));
    snprintf(path, sizeof(path), "%s/Games/Demo/delete.txt", staged); CHECK(access(path, F_OK) != 0);
    snprintf(path, sizeof(path), "%s/Games/Demo/score.sav", staged); CHECK(has_text(path, "123"));
    tetracheilostoma_worker_files_remove_directory(staged);
    /* An unmodified seed receives the next version of the host asset. */
    files[0].name = "Games/Other/asset.txt"; files[0].data = (const uint8_t *)"original";
    start.files = files; start.file_count = 1;
    CHECK(tetracheilostoma_worker_files_stage(&start, staged, sizeof(staged)) == 0);
    CHECK(tetracheilostoma_game_storage_prepare(&start, staged, save_root, import, sizeof(import)) == 0);
    tetracheilostoma_worker_files_remove_directory(staged);
    files[0].data = (const uint8_t *)"updated!";
    CHECK(tetracheilostoma_worker_files_stage(&start, staged, sizeof(staged)) == 0);
    CHECK(tetracheilostoma_game_storage_prepare(&start, staged, save_root, import, sizeof(import)) == 0);
    snprintf(path, sizeof(path), "%s/Games/Other/asset.txt", staged); CHECK(has_text(path, "updated!"));
    tetracheilostoma_worker_files_remove_directory(staged);
    /* A single-file game still receives a writable directory without a save path. */
    files[0].name = "lib/font.bin"; files[0].data = (const uint8_t *)"font"; files[0].length = 4;
    start.name = "/Games/Solo/Solo.py";
    CHECK(tetracheilostoma_worker_files_stage(&start, staged, sizeof(staged)) == 0);
    CHECK(tetracheilostoma_game_storage_prepare(&start, staged, NULL, import, sizeof(import)) == 0);
    CHECK(strcmp(import, "/Games/Solo") == 0);
    snprintf(path, sizeof(path), "%s/Games/Solo/score.sav", staged); CHECK(write_text(path, "temporary"));
    tetracheilostoma_worker_files_remove_directory(staged);
    tetracheilostoma_worker_files_remove_directory(parent);
    return 0;
}
