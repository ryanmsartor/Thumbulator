// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "replay.h"

#include <stdlib.h>
#include <string.h>

static const uint8_t replay_magic[8] = { 'T', 'E', 'T', 'R', 'E', 'P', 'L', 'Y' };
enum {
    TETRACHEILOSTOMA_REPLAY_VERSION = 2,
    TETRACHEILOSTOMA_REPLAY_FLAG_NONE = 0
};

static void put_u32(uint8_t *output, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) output[i] = (uint8_t)(value >> (i * 8));
}

static void put_u64(uint8_t *output, uint64_t value)
{
    for (unsigned i = 0; i < 8; ++i) output[i] = (uint8_t)(value >> (i * 8));
}

static uint32_t get_u32(const uint8_t *input)
{
    return (uint32_t)input[0] | (uint32_t)input[1] << 8 |
           (uint32_t)input[2] << 16 | (uint32_t)input[3] << 24;
}

static uint64_t get_u64(const uint8_t *input)
{
    return (uint64_t)get_u32(input) | (uint64_t)get_u32(input + 4) << 32;
}

uint64_t tetracheilostoma_replay_hash_step(uint64_t hash,
                                           const void *data, size_t length)
{
    const uint8_t *bytes = data;
    for (size_t i = 0; i < length; ++i)
        hash = (hash ^ bytes[i]) * UINT64_C(1099511628211);
    return hash;
}

uint64_t tetracheilostoma_replay_hash(const void *data, size_t length)
{
    return tetracheilostoma_replay_hash_step(
        UINT64_C(14695981039346656037), data, length);
}

void tetracheilostoma_replay_init(tetracheilostoma_replay *replay, uint64_t source_hash,
                                  uint64_t random_seed)
{
    if (replay == NULL) return;
    tetracheilostoma_replay_destroy(replay);
    *replay = (tetracheilostoma_replay){
        .source_hash = source_hash, .random_seed = random_seed
    };
}

bool tetracheilostoma_replay_append(tetracheilostoma_replay *replay,
                                    uint32_t buttons, uint32_t clock_rate)
{
    tetracheilostoma_replay_frame *frames;
    size_t capacity;
    if (replay == NULL || clock_rate == 0 ||
        (replay->frame_count != 0 && replay->owned == false) ||
        replay->frame_count >= TETRACHEILOSTOMA_REPLAY_MAX_FRAMES)
        return false;
    if (replay->frame_count == replay->capacity) {
        capacity = replay->capacity == 0 ? 64 : replay->capacity * 2;
        if (capacity > TETRACHEILOSTOMA_REPLAY_MAX_FRAMES)
            capacity = TETRACHEILOSTOMA_REPLAY_MAX_FRAMES;
        frames = realloc(replay->frames, capacity * sizeof(*replay->frames));
        if (frames == NULL) return false;
        replay->frames = frames;
        replay->capacity = capacity;
    }
    replay->frames[replay->frame_count++] = (tetracheilostoma_replay_frame){
        buttons, clock_rate
    };
    replay->owned = true;
    return true;
}

void tetracheilostoma_replay_destroy(tetracheilostoma_replay *replay)
{
    if (replay == NULL) return;
    if (replay->owned) free(replay->frames);
    *replay = (tetracheilostoma_replay){ 0 };
}

size_t tetracheilostoma_replay_size(const tetracheilostoma_replay *replay)
{
    if (replay == NULL || replay->frame_count > TETRACHEILOSTOMA_REPLAY_MAX_FRAMES)
        return 0;
    return TETRACHEILOSTOMA_REPLAY_HEADER_SIZE +
           replay->frame_count * TETRACHEILOSTOMA_REPLAY_RECORD_SIZE;
}

bool tetracheilostoma_replay_write(const tetracheilostoma_replay *replay,
                                   void *data, size_t size)
{
    uint8_t *bytes = data;
    size_t expected = tetracheilostoma_replay_size(replay);
    if (replay == NULL || bytes == NULL || expected == 0 || size != expected ||
        replay->frame_count > UINT32_MAX ||
        replay->checkpoint_frames > UINT32_MAX)
        return false;
    memcpy(bytes, replay_magic, sizeof(replay_magic));
    put_u32(bytes + 8, TETRACHEILOSTOMA_REPLAY_VERSION);
    put_u32(bytes + 12, TETRACHEILOSTOMA_REPLAY_HEADER_SIZE);
    put_u64(bytes + 16, replay->source_hash);
    put_u64(bytes + 24, replay->random_seed);
    put_u64(bytes + 32, replay->framebuffer_hash);
    put_u64(bytes + 40, replay->audio_hash);
    put_u64(bytes + 48, replay->storage_hash);
    put_u32(bytes + 56, replay->checkpoint_frames);
    put_u32(bytes + 60, (uint32_t)replay->frame_count);
    put_u32(bytes + 64, TETRACHEILOSTOMA_REPLAY_FLAG_NONE);
    put_u32(bytes + 68, 0);
    for (size_t i = 0; i < replay->frame_count; ++i) {
        size_t offset = TETRACHEILOSTOMA_REPLAY_HEADER_SIZE +
                        i * TETRACHEILOSTOMA_REPLAY_RECORD_SIZE;
        if (replay->frames[i].clock_rate == 0) return false;
        put_u32(bytes + offset, replay->frames[i].buttons);
        put_u32(bytes + offset + 4, replay->frames[i].clock_rate);
    }
    return true;
}

bool tetracheilostoma_replay_read(const void *data, size_t size,
                                  tetracheilostoma_replay *replay)
{
    const uint8_t *bytes = data;
    uint32_t version, header_size, checkpoint_frames, count, flags;
    tetracheilostoma_replay_frame *frames;
    if (replay == NULL || bytes == NULL || size < TETRACHEILOSTOMA_REPLAY_HEADER_SIZE ||
        memcmp(bytes, replay_magic, sizeof(replay_magic)) != 0)
        return false;
    version = get_u32(bytes + 8);
    header_size = get_u32(bytes + 12);
    checkpoint_frames = get_u32(bytes + 56);
    count = get_u32(bytes + 60);
    flags = get_u32(bytes + 64);
    if (version != TETRACHEILOSTOMA_REPLAY_VERSION ||
        header_size != TETRACHEILOSTOMA_REPLAY_HEADER_SIZE ||
        flags != TETRACHEILOSTOMA_REPLAY_FLAG_NONE ||
        get_u32(bytes + 68) != 0 || count > TETRACHEILOSTOMA_REPLAY_MAX_FRAMES ||
        size != TETRACHEILOSTOMA_REPLAY_HEADER_SIZE +
                (size_t)count * TETRACHEILOSTOMA_REPLAY_RECORD_SIZE)
        return false;
    frames = count == 0 ? NULL : malloc((size_t)count * sizeof(*frames));
    if (count != 0 && frames == NULL) return false;
    for (uint32_t i = 0; i < count; ++i) {
        size_t offset = TETRACHEILOSTOMA_REPLAY_HEADER_SIZE +
                        (size_t)i * TETRACHEILOSTOMA_REPLAY_RECORD_SIZE;
        frames[i].buttons = get_u32(bytes + offset);
        frames[i].clock_rate = get_u32(bytes + offset + 4);
        if (frames[i].clock_rate == 0) {
            free(frames);
            return false;
        }
    }
    *replay = (tetracheilostoma_replay){
        .source_hash = get_u64(bytes + 16),
        .random_seed = get_u64(bytes + 24),
        .framebuffer_hash = get_u64(bytes + 32),
        .audio_hash = get_u64(bytes + 40),
        .storage_hash = get_u64(bytes + 48),
        .checkpoint_frames = checkpoint_frames,
        .frames = frames,
        .frame_count = count,
        .capacity = count,
        .owned = count != 0
    };
    return true;
}
