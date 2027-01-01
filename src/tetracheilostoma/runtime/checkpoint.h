// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_CHECKPOINT_H
#define TETRACHEILOSTOMA_CHECKPOINT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum { TETRACHEILOSTOMA_CHECKPOINT_HEADER_SIZE = 32 };

size_t tetracheilostoma_checkpoint_size(size_t replay_length, size_t storage_length);
bool tetracheilostoma_checkpoint_write(void *data, size_t size,
                                       const uint8_t *replay, size_t replay_length,
                                       const uint8_t *storage, size_t storage_length);
bool tetracheilostoma_checkpoint_read(const void *data, size_t size,
                                      const uint8_t **replay, size_t *replay_length,
                                      const uint8_t **storage, size_t *storage_length);

#endif
