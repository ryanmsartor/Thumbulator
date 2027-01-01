// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "checkpoint.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

int main(void)
{
    static const uint8_t replay[] = { 1, 2, 3, 4, 5 };
    static const uint8_t storage[] = { 9, 8, 7 };
    const uint8_t *read_replay, *read_storage;
    size_t replay_length, storage_length;
    size_t size = tetracheilostoma_checkpoint_size(sizeof(replay), sizeof(storage));
    uint8_t *data;
    CHECK(size == TETRACHEILOSTOMA_CHECKPOINT_HEADER_SIZE + sizeof(replay) + sizeof(storage));
    data = malloc(size);
    CHECK(data != NULL);
    CHECK(tetracheilostoma_checkpoint_write(data, size, replay, sizeof(replay),
                                            storage, sizeof(storage)));
    CHECK(tetracheilostoma_checkpoint_read(data, size, &read_replay, &replay_length,
                                           &read_storage, &storage_length));
    CHECK(replay_length == sizeof(replay) && storage_length == sizeof(storage) &&
          memcmp(read_replay, replay, sizeof(replay)) == 0 &&
          memcmp(read_storage, storage, sizeof(storage)) == 0);
    data[0] ^= 1;
    CHECK(!tetracheilostoma_checkpoint_read(data, size, &read_replay, &replay_length,
                                            &read_storage, &storage_length));
    data[0] ^= 1;
    data[size - 1] ^= 1;
    CHECK(tetracheilostoma_checkpoint_read(data, size, &read_replay, &replay_length,
                                           &read_storage, &storage_length));
    CHECK(!tetracheilostoma_checkpoint_read(data, size - 1, &read_replay, &replay_length,
                                            &read_storage, &storage_length));
    free(data);
    return 0;
}
