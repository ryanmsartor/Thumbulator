// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_RP2040_JIT_H
#define THUMBULATOR_RP2040_JIT_H

#include "rp2040.h"

rp2040_status rp2040_jit_step_batch(rp2040 *chip, size_t limit, size_t *steps,
                                    bool *handled);
bool rp2040_jit_try_fetched(rp2040 *chip, uint16_t first_opcode, size_t limit, size_t *steps);
void rp2040_jit_cache_destroy(rp2040 *chip);
void rp2040_jit_cache_invalidate(rp2040 *chip);
bool rp2040_jit_host_supported(void);
#ifdef THUMBULATOR_JIT_PROFILE
void rp2040_jit_profile_fallback(size_t steps);
bool rp2040_jit_profile_sample(void);
void rp2040_jit_profile_time(bool fallback, unsigned long long ns);
#endif

#endif
