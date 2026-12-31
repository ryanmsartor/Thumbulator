// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_PACING_H
#define TETRACHEILOSTOMA_PACING_H

#include "libretro.h"
#include <stdint.h>

typedef struct {
    uint64_t sample_start_ns, previous_ns;
    uint32_t measured_rate, sample_ticks;
    bool fastforward;
} tetracheilostoma_pacing;

/* Follow frontend throughput and return the worker clock rate in Q16. */
uint32_t tetracheilostoma_pacing_update(tetracheilostoma_pacing *pacing,
                                        retro_environment_t environment, unsigned fps);

#endif
