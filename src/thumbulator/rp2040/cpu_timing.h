// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_RP2040_CPU_TIMING_H
#define THUMBULATOR_RP2040_CPU_TIMING_H

#include "rp2040.h"

static inline bool rp2040_timing_branch_condition(const rp2040_cpu *cpu, unsigned condition)
{
    bool result;
    switch (condition >> 1) {
    case 0: result = cpu->zero; break;
    case 1: result = cpu->carry; break;
    case 2: result = cpu->negative; break;
    case 3: result = cpu->overflow; break;
    case 4: result = cpu->carry && !cpu->zero; break;
    case 5: result = cpu->negative == cpu->overflow; break;
    case 6: result = !cpu->zero && cpu->negative == cpu->overflow; break;
    default: return false;
    }
    return (condition & 1u) ? !result : result;
}

static inline unsigned rp2040_instruction_cycles(uint16_t opcode, const rp2040_cpu *cpu)
{
    unsigned count = 0;
    uint32_t address;
    /* Low-register arithmetic, shifts and moves all take one cycle. */
    if (opcode < 0x4400u) return 1;
    if ((opcode & 0xf800u) == 0xe000u) return 2;
    if ((opcode & 0xf000u) == 0xd000u && ((opcode >> 8) & 15u) < 14u)
        return rp2040_timing_branch_condition(cpu, (opcode >> 8) & 15u) ? 2 : 1;
    if ((opcode & 0xf800u) == 0xf000u) return 3; /* BL */
    if ((opcode & 0xff07u) == 0x4700u) return 2; /* BX / BLX */
    if (((opcode & 0xff00u) == 0x4400u || (opcode & 0xff00u) == 0x4600u) &&
        ((opcode & 7u) | ((opcode >> 4) & 8u)) == 15u) return 2;
    if ((opcode & 0xf000u) == 0xc000u || (opcode & 0xfe00u) == 0xb400u ||
        (opcode & 0xfe00u) == 0xbc00u) {
        unsigned registers = opcode & 0xffu;
        while (registers != 0) { registers &= registers - 1; ++count; }
        if ((opcode & 0xf000u) != 0xc000u && (opcode & 0x100u) != 0) ++count;
        return count + (((opcode & 0xff00u) == 0xbd00u) ? 3u : 1u);
    }
    if (opcode == 0xbf20u || opcode == 0xbf30u) return 2;
    if (opcode == 0xf3efu || opcode == 0xf3bfu || (opcode & 0xfff0u) == 0xf380u) return 3;
    if ((opcode & 0xf800u) == 0x4800u)
        address = ((cpu->registers[15] + 4u) & ~3u) + (opcode & 0xffu) * 4u;
    else if ((opcode & 0xf000u) == 0x5000u)
        address = cpu->registers[(opcode >> 3) & 7u] + cpu->registers[(opcode >> 6) & 7u];
    else if ((opcode & 0xe000u) == 0x6000u)
        address = cpu->registers[(opcode >> 3) & 7u] +
                  (((opcode >> 6) & 31u) << ((opcode & 0x1000u) ? 0 : 2));
    else if ((opcode & 0xf000u) == 0x8000u)
        address = cpu->registers[(opcode >> 3) & 7u] + (((opcode >> 6) & 31u) << 1);
    else if ((opcode & 0xf000u) == 0x9000u)
        address = cpu->registers[13] + ((opcode & 0xffu) << 2);
    else return 1;
    /* RP2040 SIO is on the single-cycle I/O port; other modeled accesses
     * use the zero-wait-state AHB timing. Bus contention is not modeled. */
    return address >= RP2040_SIO_BASE && address < RP2040_SIO_BASE + 0x1000u ? 1 : 2;
}

#endif
