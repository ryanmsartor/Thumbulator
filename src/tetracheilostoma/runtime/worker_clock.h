// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdint.h>

enum { TETRACHEILOSTOMA_CLOCK_ONE = 65536, TETRACHEILOSTOMA_CLOCK_MIN = TETRACHEILOSTOMA_CLOCK_ONE / 8,
       TETRACHEILOSTOMA_CLOCK_MAX = 4 * TETRACHEILOSTOMA_CLOCK_ONE };

#ifdef __linux__
void tetracheilostoma_worker_clock_wait(void);
void tetracheilostoma_worker_clock_resume(void);
void tetracheilostoma_worker_clock_resume_at_rate(uint32_t rate);
void tetracheilostoma_worker_clock_heartbeat(uint32_t rate);
void tetracheilostoma_worker_clock_checkpoint(void);
#else
static inline void tetracheilostoma_worker_clock_wait(void) {}
static inline void tetracheilostoma_worker_clock_resume(void) {}
static inline void tetracheilostoma_worker_clock_resume_at_rate(uint32_t rate) { (void)rate; }
static inline void tetracheilostoma_worker_clock_heartbeat(uint32_t rate) { (void)rate; }
static inline void tetracheilostoma_worker_clock_checkpoint(void) {}
#endif
