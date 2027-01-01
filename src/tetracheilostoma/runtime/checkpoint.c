// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "checkpoint.h"

#include <string.h>

static const uint8_t checkpoint_magic[8] = { 'T', 'E', 'T', 'A', 'S', 'A', 'V', 'E' };

static void put_u32(uint8_t *data, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) data[i] = (uint8_t)(value >> (i * 8));
}

static uint32_t get_u32(const uint8_t *data)
{
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 |
           (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

size_t tetracheilostoma_checkpoint_size(size_t replay_length, size_t storage_length)
{
    if (replay_length > UINT32_MAX || storage_length > UINT32_MAX ||
        replay_length > SIZE_MAX - storage_length -
            TETRACHEILOSTOMA_CHECKPOINT_HEADER_SIZE)
        return 0;
    return TETRACHEILOSTOMA_CHECKPOINT_HEADER_SIZE + replay_length + storage_length;
}

bool tetracheilostoma_checkpoint_write(void *data, size_t size,
                                       const uint8_t *replay, size_t replay_length,
                                       const uint8_t *storage, size_t storage_length)
{
    uint8_t *bytes = data;
    size_t expected = tetracheilostoma_checkpoint_size(replay_length, storage_length);
    if (bytes == NULL || replay == NULL || (storage == NULL && storage_length != 0) ||
        expected == 0 || size != expected)
        return false;
    memcpy(bytes, checkpoint_magic, sizeof(checkpoint_magic));
    put_u32(bytes + 8, 1);
    put_u32(bytes + 12, TETRACHEILOSTOMA_CHECKPOINT_HEADER_SIZE);
    put_u32(bytes + 16, (uint32_t)replay_length);
    put_u32(bytes + 20, (uint32_t)storage_length);
    put_u32(bytes + 24, 0);
    put_u32(bytes + 28, 0);
    memcpy(bytes + TETRACHEILOSTOMA_CHECKPOINT_HEADER_SIZE, replay, replay_length);
    if (storage_length != 0)
        memcpy(bytes + TETRACHEILOSTOMA_CHECKPOINT_HEADER_SIZE + replay_length,
               storage, storage_length);
    return true;
}

bool tetracheilostoma_checkpoint_read(const void *data, size_t size,
                                      const uint8_t **replay, size_t *replay_length,
                                      const uint8_t **storage, size_t *storage_length)
{
    const uint8_t *bytes = data;
    uint32_t replay_size, storage_size;
    if (bytes == NULL || replay == NULL || replay_length == NULL ||
        storage == NULL || storage_length == NULL ||
        size < TETRACHEILOSTOMA_CHECKPOINT_HEADER_SIZE ||
        memcmp(bytes, checkpoint_magic, sizeof(checkpoint_magic)) != 0 ||
        get_u32(bytes + 8) != 1 ||
        get_u32(bytes + 12) != TETRACHEILOSTOMA_CHECKPOINT_HEADER_SIZE ||
        get_u32(bytes + 24) != 0 || get_u32(bytes + 28) != 0)
        return false;
    replay_size = get_u32(bytes + 16);
    storage_size = get_u32(bytes + 20);
    if (tetracheilostoma_checkpoint_size(replay_size, storage_size) != size)
        return false;
    *replay = bytes + TETRACHEILOSTOMA_CHECKPOINT_HEADER_SIZE;
    *replay_length = replay_size;
    *storage = *replay + replay_size;
    *storage_length = storage_size;
    return true;
}
