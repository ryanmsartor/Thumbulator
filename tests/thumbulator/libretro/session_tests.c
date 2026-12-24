// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "image_files.h"
#include "python_game.h"
#include "session.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static uint8_t rom[RP2040_BOOTROM_SIZE];
static uint8_t uf2[RP2040_FLASH_SIZE * 2];

int main(int argc, char **argv)
{
    thumbulator_firmware_session *session = NULL;
    FILE *file;
    size_t completed;
    uint8_t *backup, *oversized;
    const size_t storage_size = RP2040_FLASH_SIZE - THUMBULATOR_STORAGE_OFFSET;
    const thumby_machine_timing timing = { 1, 2, 0 };
    CHECK(argc == 3 && thumbulator_read_bootrom(argv[1], rom) == 0);
    file = fopen(argv[2], "rb");
    CHECK(file != NULL && fread(uf2, 1, sizeof(uf2), file) == sizeof(uf2));
    CHECK(fgetc(file) == EOF && !ferror(file) && fclose(file) == 0);
    CHECK(thumbulator_firmware_create(NULL, sizeof(rom), uf2, sizeof(uf2), &session) ==
          THUMBULATOR_FIRMWARE_INVALID_ARGUMENT && session == NULL);
    CHECK(thumbulator_firmware_create(rom, sizeof(rom), uf2, sizeof(uf2) - 1, &session) ==
          THUMBULATOR_FIRMWARE_INVALID_IMAGE && session == NULL);
    rom[4] &= 0xfe;
    CHECK(thumbulator_firmware_create(rom, sizeof(rom), uf2, sizeof(uf2), &session) ==
          THUMBULATOR_FIRMWARE_MACHINE_ERROR && session == NULL);
    rom[4] |= 1;
    CHECK(thumbulator_firmware_create(rom, sizeof(rom), uf2, sizeof(uf2), &session) ==
          THUMBULATOR_FIRMWARE_OK && session != NULL);
    CHECK(session->machine.chip.flash.image == session->flash);
    CHECK(session->machine.chip.flash.writable_image == session->flash);
    CHECK(session->machine.chip.cpu.registers[15] == UINT32_C(0xea));
    CHECK(thumby_machine_run(&session->machine, 19, 0, &timing, &completed) == THUMBY_MACHINE_OK);
    CHECK(completed == 19 && session->machine.chip.cpu.registers[15] == UINT32_C(0xf8));
    CHECK(thumbulator_firmware_stage_game(session, "x = 1\n", 6) == 0);
    CHECK(!thumbulator_firmware_set_game_path(session, "/Games/../'.py", false));
    CHECK(strcmp(session->python_name, "ThumbulatorContent") == 0);
    CHECK(thumbulator_firmware_set_game_path(session, "C:\\Games\\Example\\Example.PY", false));
    CHECK(strcmp(session->python_host_dir, "C:\\Games\\Example") == 0);
    CHECK(thumbulator_firmware_set_game_path(session, "/Games/Thexecutor/Thexecuter.py", true));
    CHECK(strcmp(session->python_name, "Thexecutor") == 0 &&
          strcmp(session->python_file, "Thexecuter") == 0 &&
          strcmp(session->python_host_dir, "/Games/Thexecutor") == 0);
    CHECK(thumbulator_firmware_set_game_path(session, "Example.PY", false));
    CHECK(thumbulator_firmware_stage_game(session, "x = 2\n", 6) == 0);
    backup = malloc(storage_size);
    oversized = malloc(storage_size);
    CHECK(backup != NULL && oversized != NULL);
    memcpy(backup, session->flash + THUMBULATOR_STORAGE_OFFSET, storage_size);
    memset(oversized, 'x', storage_size);
    CHECK(thumbulator_firmware_restage_game(session, oversized, storage_size) != 0);
    CHECK(memcmp(backup, session->flash + THUMBULATOR_STORAGE_OFFSET, storage_size) == 0);
    free(oversized);
    free(backup);
    thumbulator_firmware_destroy(session);
    return 0;
}
