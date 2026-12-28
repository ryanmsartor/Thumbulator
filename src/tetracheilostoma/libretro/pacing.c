// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#define _POSIX_C_SOURCE 200809L
#include "pacing.h"
#include "worker_clock.h"
#include <errno.h>
#include <math.h>
#include <time.h>

uint32_t tetracheilostoma_pacing_update(tetracheilostoma_pacing *pacing,
                                        retro_environment_t environment, unsigned fps)
{
#ifdef __linux__
    struct retro_throttle_state throttle = { 0 };
#endif
    struct timespec now, delay;
    bool enabled = false;
    double multiplier = 1.0;
    uint32_t rate;
    uint64_t current, interval;
    if (pacing == NULL || fps == 0) return TETRACHEILOSTOMA_CLOCK_ONE;
    if (environment != NULL) environment(RETRO_ENVIRONMENT_GET_FASTFORWARDING, &enabled);
    if (enabled) {
#ifdef __linux__
        multiplier = 4.0;
        if (environment != NULL && environment(RETRO_ENVIRONMENT_GET_THROTTLE_STATE, &throttle) &&
            throttle.mode == RETRO_THROTTLE_FAST_FORWARD && isfinite(throttle.rate) && throttle.rate > 0) {
            multiplier = throttle.rate / fps;
            if (multiplier < 1.0) multiplier = 1.0;
            if (multiplier > 4.0) multiplier = 4.0;
        }
#endif
    }
    rate = (uint32_t)(multiplier * TETRACHEILOSTOMA_CLOCK_ONE);
    if (rate != pacing->target_rate || enabled != pacing->fastforward) {
        pacing->target_rate = pacing->measured_rate = rate;
        pacing->fastforward = enabled;
        pacing->deadline_ns = pacing->sample_start_ns = pacing->previous_ns = 0;
        pacing->sample_ticks = 0;
    }
    interval = (uint64_t)(1000000000.0 / (fps * multiplier));
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return pacing->measured_rate;
    current = (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec;
    if (enabled) {
        if (pacing->deadline_ns > current && pacing->deadline_ns - current <= interval) {
            uint64_t wait = pacing->deadline_ns - current;
            delay.tv_sec = (time_t)(wait / UINT64_C(1000000000));
            delay.tv_nsec = (long)(wait % UINT64_C(1000000000));
            while (nanosleep(&delay, &delay) != 0 && errno == EINTR) {}
            if (clock_gettime(CLOCK_MONOTONIC, &now) == 0)
                current = (uint64_t)now.tv_sec * UINT64_C(1000000000) + (uint64_t)now.tv_nsec;
        }
        if (pacing->deadline_ns == 0 || current - pacing->deadline_ns > interval)
            pacing->deadline_ns = current + interval;
        else
            pacing->deadline_ns += interval;
    }
#ifdef __linux__
    /* Follow sustained frontend throughput. Reset after a long gap so a menu
     * pause does not turn into slow motion or an elapsed-time catch-up. */
    if (pacing->previous_ns == 0 || current < pacing->previous_ns ||
        current - pacing->previous_ns > UINT64_C(250000000)) {
        pacing->sample_start_ns = current;
        pacing->sample_ticks = 0;
        pacing->measured_rate = rate;
    } else {
        ++pacing->sample_ticks;
        if (current - pacing->sample_start_ns >= UINT64_C(250000000)) {
            double observed = (double)pacing->sample_ticks * 1000000000.0 * TETRACHEILOSTOMA_CLOCK_ONE /
                              ((double)(current - pacing->sample_start_ns) * fps);
            if (observed < TETRACHEILOSTOMA_CLOCK_MIN) observed = TETRACHEILOSTOMA_CLOCK_MIN;
            if (observed > rate) observed = rate;
            pacing->measured_rate = (uint32_t)observed;
            pacing->sample_start_ns = current;
            pacing->sample_ticks = 0;
        }
    }
    pacing->previous_ns = current;
#endif
    return pacing->measured_rate;
}
