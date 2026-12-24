// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_TETRACHEILOSTOMA_GAME_FILES_H
#define THUMBULATOR_TETRACHEILOSTOMA_GAME_FILES_H

#include "../runtime/process_protocol.h"

typedef struct {
    thumbulator_process_file *items;
    size_t count;
} thumbulator_game_files;

/* Read supported regular sibling files for an existing game path. */
int thumbulator_game_files_load(const char *game_path, thumbulator_game_files *files);
void thumbulator_game_files_free(thumbulator_game_files *files);

#endif
