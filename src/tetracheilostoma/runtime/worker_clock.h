// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <stdint.h>

enum { TETRACHEILOSTOMA_CLOCK_ONE = 65536, TETRACHEILOSTOMA_CLOCK_MIN = TETRACHEILOSTOMA_CLOCK_ONE / 8 };

#ifdef __linux__
void tetracheilostoma_worker_clock_wait(void);
void tetracheilostoma_worker_clock_resume(void);
void tetracheilostoma_worker_clock_resume_at_rate(uint32_t rate);
void tetracheilostoma_worker_clock_heartbeat(uint32_t rate);
void tetracheilostoma_worker_clock_checkpoint(void);
uint32_t tetracheilostoma_worker_clock_generation(void);
uint32_t tetracheilostoma_worker_clock_idle(uint32_t generation, uint64_t timeout_ns);
#else
static inline void tetracheilostoma_worker_clock_wait(void) {}
static inline void tetracheilostoma_worker_clock_resume(void) {}
static inline void tetracheilostoma_worker_clock_resume_at_rate(uint32_t rate) { (void)rate; }
static inline void tetracheilostoma_worker_clock_heartbeat(uint32_t rate) { (void)rate; }
static inline void tetracheilostoma_worker_clock_checkpoint(void) {}
static inline uint32_t tetracheilostoma_worker_clock_generation(void) { return 0; }
static inline uint32_t tetracheilostoma_worker_clock_idle(uint32_t generation, uint64_t timeout_ns)
{ (void)timeout_ns; return generation; }
#endif
