// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef TETRACHEILOSTOMA_POLY_SYNTH_H
#define TETRACHEILOSTOMA_POLY_SYNTH_H

#include "poly_protocol.h"
#include <stdbool.h>
#include <stddef.h>

enum { TETRACHEILOSTOMA_POLY_QUEUE = 1024, TETRACHEILOSTOMA_POLY_FIFO = 4 };
typedef struct {
    uint32_t tick_hz, count, pending[TETRACHEILOSTOMA_POLY_FIFO];
    unsigned read, used;
    uint64_t phase;
    uint32_t noise;
    bool configured, noise_mode, high;
} tetracheilostoma_poly_voice;
typedef struct {
    uint64_t frame;
    tetracheilostoma_poly_event event;
} tetracheilostoma_poly_queued;
typedef struct {
    tetracheilostoma_poly_voice voices[TETRACHEILOSTOMA_POLY_CHANNELS];
    tetracheilostoma_poly_queued queue[TETRACHEILOSTOMA_POLY_QUEUE];
    size_t read, count;
    uint64_t frames, anchor_ns, anchor_frame;
    uint32_t sample_rate, enabled;
    bool anchored;
} tetracheilostoma_poly_synth;

bool tetracheilostoma_poly_init(tetracheilostoma_poly_synth *synth, uint32_t sample_rate);
bool tetracheilostoma_poly_enqueue(tetracheilostoma_poly_synth *synth, const tetracheilostoma_poly_event *event);
/* Mix into an existing interleaved stereo buffer. */
void tetracheilostoma_poly_render(tetracheilostoma_poly_synth *synth, int16_t *samples, size_t frames);

#endif
