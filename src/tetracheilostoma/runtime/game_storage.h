// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef TETRACHEILOSTOMA_GAME_STORAGE_H
#define TETRACHEILOSTOMA_GAME_STORAGE_H

#include "process_protocol.h"

/* Prepare the game's writable directory and return its guest import path. */
int tetracheilostoma_game_storage_prepare(const tetracheilostoma_process_start *start,
                                          const char *root, const char *save_root,
                                          char *import_path, size_t import_capacity);
int tetracheilostoma_game_storage_data_path(const tetracheilostoma_process_start *start,
                                            const char *save_root, char *path,
                                            size_t capacity);
#endif
