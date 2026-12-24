// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_TETRACHEILOSTOMA_WORKER_FILES_H
#define THUMBULATOR_TETRACHEILOSTOMA_WORKER_FILES_H

#include "process_protocol.h"

int thumbulator_worker_files_stage(const thumbulator_process_start *start, char *directory, size_t capacity);
void thumbulator_worker_files_remove(const thumbulator_process_start *start, const char *directory);
void thumbulator_worker_files_remove_directory(const char *directory);

#endif
