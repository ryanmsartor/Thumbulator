// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_TETRACHEILOSTOMA_GAME_FILES_H
#define THUMBULATOR_TETRACHEILOSTOMA_GAME_FILES_H

#include "../runtime/process_protocol.h"

typedef struct {
    tetracheilostoma_process_file *items;
    size_t count;
} tetracheilostoma_game_files;

/* Read supported regular files in the game directory and its subdirectories for an existing game path. */
int tetracheilostoma_game_files_load(const char *game_path, tetracheilostoma_game_files *files);
void tetracheilostoma_game_files_free(tetracheilostoma_game_files *files);

#endif
