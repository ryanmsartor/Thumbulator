// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_STORAGE_SNAPSHOT_H
#define TETRACHEILOSTOMA_STORAGE_SNAPSHOT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

int tetracheilostoma_storage_snapshot_capture(const char *root, uint8_t **data,
                                              size_t *length);
bool tetracheilostoma_storage_snapshot_restore(const char *root,
                                               const uint8_t *data, size_t length);

#endif
