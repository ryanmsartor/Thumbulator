// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_REPLAY_H
#define TETRACHEILOSTOMA_REPLAY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum {
    TETRACHEILOSTOMA_REPLAY_HEADER_SIZE = 72,
    TETRACHEILOSTOMA_REPLAY_RECORD_SIZE = 8,
    TETRACHEILOSTOMA_REPLAY_MAX_FRAMES = 1000000
};

typedef struct {
    uint32_t buttons;
    uint32_t clock_rate;
} tetracheilostoma_replay_frame;

typedef struct {
    uint64_t source_hash;
    uint64_t random_seed;
    uint64_t framebuffer_hash;
    uint64_t audio_hash;
    uint64_t storage_hash;
    uint32_t checkpoint_frames;
    tetracheilostoma_replay_frame *frames;
    size_t frame_count;
    size_t capacity;
    bool owned;
} tetracheilostoma_replay;

uint64_t tetracheilostoma_replay_hash(const void *data, size_t length);
uint64_t tetracheilostoma_replay_hash_step(uint64_t hash,
                                           const void *data, size_t length);
void tetracheilostoma_replay_init(tetracheilostoma_replay *replay, uint64_t source_hash,
                                  uint64_t random_seed);
bool tetracheilostoma_replay_append(tetracheilostoma_replay *replay,
                                    uint32_t buttons, uint32_t clock_rate);
void tetracheilostoma_replay_destroy(tetracheilostoma_replay *replay);
size_t tetracheilostoma_replay_size(const tetracheilostoma_replay *replay);
bool tetracheilostoma_replay_write(const tetracheilostoma_replay *replay,
                                   void *data, size_t size);
bool tetracheilostoma_replay_read(const void *data, size_t size,
                                  tetracheilostoma_replay *replay);

#endif
