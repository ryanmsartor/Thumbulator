// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_RP2040_JIT_H
#define THUMBULATOR_RP2040_JIT_H

#include "rp2040.h"
#include "jit_multiple.h"

#ifndef THUMBULATOR_JIT_EARLY_REJECT
#define THUMBULATOR_JIT_EARLY_REJECT 1
#endif

static inline bool rp2040_jit_control_transfer(uint16_t opcode)
{
    return (opcode & 0xff07u) == 0x4700u ||
           ((opcode & 0xf800u) == 0xf000u && opcode != 0xf3efu &&
            opcode != 0xf3bfu && (opcode & 0xfff0u) != 0xf380u);
}

static inline bool rp2040_jit_candidate(uint16_t opcode, size_t limit)
{
#if THUMBULATOR_JIT_EARLY_REJECT
    if (rp2040_jit_control_transfer(opcode) || rp2040_jit_multiple(opcode)) return true;
    /* Standalone direct branches terminate translation. The interpreter can follow them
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
bool rp2040_jit_try_block(rp2040 *chip, uint16_t first_opcode, size_t limit, size_t *steps);
/* Execute a straight-line, one-cycle-per-instruction block within a cycle budget. */
bool rp2040_jit_try_cycle_block(rp2040 *chip, size_t limit, size_t *cycles);
#ifdef THUMBULATOR_JIT_PROFILE
void rp2040_jit_profile_transfer(void);
#endif

bool rp2040_jit_fetch_opcode(const rp2040 *chip, uint32_t pc, uint16_t *opcode);

/* Leave invalid targets and
 * exception returns to the interpreter, which owns fault handling. */
static inline bool finish_control_transfer(rp2040 *chip, uint32_t pc, uint16_t opcode)
{
    uint32_t *regs = chip->cpu.registers;
    if ((opcode & 0xf800u) == 0xf000u) {
        uint16_t second;
        if (!rp2040_jit_fetch_opcode(chip, pc + 2, &second) || (second & 0xd000u) != 0xd000u)
            return false;
        regs[REG_LR] = (pc + 4) | 1u;
        regs[REG_PC] = rp2040_bl_target(pc, opcode, second);
    } else {
        unsigned source = (opcode >> 3) & 15u;
        uint32_t target = regs[source];
        if (source == REG_PC || !(target & 1u) ||
            (chip->cpu.active_exception && target >= UINT32_C(0xfffffff0)))
            return false;
        if ((opcode & 0x80u) != 0) regs[REG_LR] = (pc + 2) | 1u;
        regs[REG_PC] = target & ~UINT32_C(1);
    }
    return true;
}

void rp2040_jit_continue_control(rp2040 *chip, size_t limit, size_t *steps);

static inline bool rp2040_jit_try_fetched(rp2040 *chip, uint16_t opcode, size_t limit, size_t *steps)
{
    uint32_t pc = chip->cpu.registers[REG_PC];
    if (rp2040_jit_multiple(opcode)) {
        if (!rp2040_jit_transfer_multiple(chip, pc, opcode)) return false;
    } else if (rp2040_jit_control_transfer(opcode)) {
        if (!finish_control_transfer(chip, pc, opcode)) return false;
        if (limit > 1 && chip->jit_cache != NULL) {
            chip->fault_instruction = opcode;
            rp2040_jit_continue_control(chip, limit, steps);
            return true;
        }
    } else {
        return rp2040_jit_try_block(chip, opcode, limit, steps);
    }
    chip->fault_instruction = opcode;
    *steps = 1;
#ifdef THUMBULATOR_JIT_PROFILE
    rp2040_jit_profile_transfer();
#endif
    return true;
}

void rp2040_jit_cache_destroy(rp2040 *chip);
void rp2040_jit_cache_invalidate(rp2040 *chip);
bool rp2040_jit_host_supported(void);
#ifdef THUMBULATOR_JIT_PROFILE
void rp2040_jit_profile_fallback(size_t steps);
void rp2040_jit_profile_interpreted_opcode(uint16_t opcode);
bool rp2040_jit_profile_sample(void);
void rp2040_jit_profile_time(bool fallback, unsigned long long ns);
#endif

#endif
