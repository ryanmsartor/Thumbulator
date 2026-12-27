// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_RP2040_JIT_H
#define THUMBULATOR_RP2040_JIT_H

#include "rp2040.h"

#ifndef THUMBULATOR_JIT_EARLY_REJECT
#define THUMBULATOR_JIT_EARLY_REJECT 1
#endif

static inline bool rp2040_jit_control_transfer(uint16_t opcode)
{
    return (opcode & 0xf800u) == 0xf000u || (opcode & 0xff87u) == 0x4700u;
}

static inline bool rp2040_jit_candidate(uint16_t opcode, size_t limit)
{
#if THUMBULATOR_JIT_EARLY_REJECT
    if (rp2040_jit_control_transfer(opcode)) return true;
    /* Branches terminate translation. The interpreter can follow them
     * within this batch instead of compiling a single PC update. */
    if (opcode >= 0xd000u || (opcode >= 0x4700u && opcode < 0xa000u))
        return false;
    if (limit < 3 && (opcode < 0x4400u || (opcode & 0xff00u) == 0x4600u))
        return false;
#else
    (void)opcode;
    (void)limit;
#endif
    return true;
}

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
