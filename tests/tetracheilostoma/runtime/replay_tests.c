// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "replay.h"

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
    const uint8_t source[] = "import thumby\n";
    tetracheilostoma_replay replay, decoded;
    uint8_t *bytes;
    size_t size;

    tetracheilostoma_replay_init(&replay, tetracheilostoma_replay_hash(source, sizeof(source) - 1),
                                 UINT64_C(0x123456789abcdef0));
    CHECK(tetracheilostoma_replay_append(&replay, 0, 1));
    CHECK(tetracheilostoma_replay_append(&replay, 7, 2));
    replay.framebuffer_hash = UINT64_C(0xaaaaaaaa55555555);
    replay.audio_hash = UINT64_C(0x0123456789abcdef);
    replay.storage_hash = UINT64_C(0xfedcba9876543210);
    replay.checkpoint_frames = 2;
    size = tetracheilostoma_replay_size(&replay);
    CHECK(size == TETRACHEILOSTOMA_REPLAY_HEADER_SIZE + 2 * TETRACHEILOSTOMA_REPLAY_RECORD_SIZE);
    bytes = malloc(size);
    CHECK(bytes != NULL);
    CHECK(tetracheilostoma_replay_write(&replay, bytes, size));
    CHECK(tetracheilostoma_replay_read(bytes, size, &decoded));
    CHECK(decoded.source_hash == replay.source_hash &&
          decoded.random_seed == replay.random_seed &&
          decoded.framebuffer_hash == replay.framebuffer_hash &&
          decoded.audio_hash == replay.audio_hash &&
          decoded.storage_hash == replay.storage_hash &&
          decoded.checkpoint_frames == replay.checkpoint_frames &&
          decoded.frame_count == replay.frame_count);
    CHECK(decoded.frames[0].buttons == 0 && decoded.frames[0].clock_rate == 1 &&
          decoded.frames[1].buttons == 7 && decoded.frames[1].clock_rate == 2);
    CHECK(tetracheilostoma_replay_read(bytes, size, &decoded));
    CHECK(decoded.frame_count == 2);

    bytes[8] ^= 1;
    CHECK(!tetracheilostoma_replay_read(bytes, size, &decoded));
    bytes[8] ^= 1;
    bytes[12] ^= 1;
    CHECK(!tetracheilostoma_replay_read(bytes, size, &decoded));
    bytes[12] ^= 1;
    bytes[TETRACHEILOSTOMA_REPLAY_HEADER_SIZE + 4] = 0;
    bytes[TETRACHEILOSTOMA_REPLAY_HEADER_SIZE + 5] = 0;
    bytes[TETRACHEILOSTOMA_REPLAY_HEADER_SIZE + 6] = 0;
    bytes[TETRACHEILOSTOMA_REPLAY_HEADER_SIZE + 7] = 0;
    CHECK(!tetracheilostoma_replay_read(bytes, size, &decoded));
    CHECK(!tetracheilostoma_replay_append(&decoded, 1, 0));

    tetracheilostoma_replay_destroy(&decoded);
    tetracheilostoma_replay_destroy(&replay);
    free(bytes);
    return 0;
}
