// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_TETRACHEILOSTOMA_WORKER_FILES_H
#define THUMBULATOR_TETRACHEILOSTOMA_WORKER_FILES_H

#include "process_protocol.h"

int tetracheilostoma_worker_files_stage_with_saves(const tetracheilostoma_process_start *start, const char *save_root, char *directory, size_t capacity);
int tetracheilostoma_worker_files_stage(const tetracheilostoma_process_start *start, char *directory, size_t capacity);
void tetracheilostoma_worker_files_remove(const tetracheilostoma_process_start *start, const char *directory);
void tetracheilostoma_worker_files_remove_directory(const char *directory);

#endif
