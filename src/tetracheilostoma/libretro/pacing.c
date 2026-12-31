// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "pacing.h"
#include "worker_clock.h"
#include <time.h>

uint32_t tetracheilostoma_pacing_update(tetracheilostoma_pacing *pacing,
                                        retro_environment_t environment, unsigned fps)
{
    struct timespec now;
    bool enabled = false;
    uint64_t current;
    if (pacing == NULL || fps == 0) return TETRACHEILOSTOMA_CLOCK_ONE;
    if (environment != NULL) environment(RETRO_ENVIRONMENT_GET_FASTFORWARDING, &enabled);
    if (pacing->measured_rate == 0 || enabled != pacing->fastforward) {
        pacing->measured_rate = TETRACHEILOSTOMA_CLOCK_ONE;
        pacing->fastforward = enabled;
        pacing->sample_start_ns = pacing->previous_ns = 0;
        pacing->sample_ticks = 0;
    }
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return pacing->measured_rate;
    current = (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec;
#ifdef __linux__
    /* Follow sustained frontend throughput. Reset after a long gap so a menu
     * pause does not turn into slow motion or an elapsed-time catch-up. */
    if (pacing->previous_ns == 0 || current < pacing->previous_ns ||
        current - pacing->previous_ns > UINT64_C(250000000)) {
        pacing->sample_start_ns = current;
        pacing->sample_ticks = 0;
        pacing->measured_rate = TETRACHEILOSTOMA_CLOCK_ONE;
    } else {
        ++pacing->sample_ticks;
        if (current - pacing->sample_start_ns >= UINT64_C(250000000)) {
            double observed = (double)pacing->sample_ticks * 1000000000.0 * TETRACHEILOSTOMA_CLOCK_ONE /
                              ((double)(current - pacing->sample_start_ns) * fps);
            if (observed < TETRACHEILOSTOMA_CLOCK_MIN) observed = TETRACHEILOSTOMA_CLOCK_MIN;
            if (!enabled && observed > TETRACHEILOSTOMA_CLOCK_ONE) observed = TETRACHEILOSTOMA_CLOCK_ONE;
            if (observed > UINT32_MAX) observed = UINT32_MAX;
            pacing->measured_rate = (uint32_t)observed;
            pacing->sample_start_ns = current;
            pacing->sample_ticks = 0;
        }
    }
    pacing->previous_ns = current;
#endif
    return pacing->measured_rate;
}
