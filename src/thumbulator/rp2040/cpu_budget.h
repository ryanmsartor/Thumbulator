// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_RP2040_CPU_BUDGET_H
#define THUMBULATOR_RP2040_CPU_BUDGET_H

#include "rp2040.h"
#include "cpu_timing.h"

/* For budget-eligible loads and stores, the address check below has already
 * excluded SIO and every other peripheral. Those accesses always use the
 * two-cycle zero-wait-state memory path, so avoid calculating the address a
 * second time in the generic timing helper. */
static inline unsigned rp2040_budget_instruction_cycles(uint16_t opcode,
                                                         const rp2040_cpu *cpu)
{
    if (opcode >= 0x4800u && opcode < 0xa000u) return 2;
    return rp2040_instruction_cycles(opcode, cpu);
}

/* These instructions have no externally visible effects other than CPU and
 * SRAM state. Anything else returns to the cycle-by-cycle scheduler. */
#if defined(__GNUC__) || defined(__clang__)
__attribute__((always_inline))
#endif
static inline bool rp2040_budget_opcode(const rp2040 *chip, uint16_t opcode)
{
    const rp2040_cpu *cpu = &chip->cpu;
    uint32_t pc = cpu->registers[15], address;
    unsigned width;
    bool load = false;
    if (opcode < 0x4400u || (opcode >= 0xd000u && opcode < 0xde00u) ||
        (opcode >= 0xe000u && opcode < 0xe800u) ||
        (opcode >= 0xa000u && opcode < 0xb000u) ||
        (opcode & 0xff00u) == 0xb000u || (opcode & 0xff00u) == 0xb200u ||
        ((opcode & 0xff00u) == 0xba00u && ((opcode >> 6) & 3u) != 2u) ||
        opcode == 0xbf00u) return true;
    if ((opcode & 0xf800u) == 0xf000u && opcode != 0xf3efu && opcode != 0xf3bfu &&
        (opcode & 0xfff0u) != 0xf380u) {
        const uint8_t *second;
        uint32_t at = pc + 2;
        if (at < RP2040_BOOTROM_SIZE - 1) second = &chip->bootrom[at];
        else if (at >= RP2040_SRAM_BASE && at - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 2)
            second = &chip->sram[at - RP2040_SRAM_BASE];
        else if (at >= RP2040_XIP_BASE && at - RP2040_XIP_BASE <= RP2040_FLASH_SIZE - 2 &&
                 chip->flash.xip_read_ready && chip->flash.image != NULL)
            second = &chip->flash.image[at - RP2040_XIP_BASE];
        else return false;
        return (((uint16_t)second[0] | (uint16_t)second[1] << 8) & 0xd000u) == 0xd000u;
    }
    if ((opcode & 0xf000u) == 0xc000u || (opcode & 0xfe00u) == 0xb400u ||
        (opcode & 0xfe00u) == 0xbc00u) {
        unsigned registers = opcode & 0xffu, count = 0;
        bool multiple = (opcode & 0xf000u) == 0xc000u;
        bool pop = (opcode & 0xfe00u) == 0xbc00u;
        unsigned base = (opcode >> 8) & 7u;
        for (unsigned mask = registers; mask; mask &= mask - 1u) ++count;
        if (!multiple && (opcode & 0x100u)) ++count;
        if (!count || (multiple && !(opcode & 0x0800u) && (registers & (1u << base)))) return false;
        width = count * 4u;
        address = multiple ? cpu->registers[base] : cpu->registers[13];
        if (!multiple && !pop) address -= width;
        if ((address & 3u) || address < RP2040_SRAM_BASE ||
            address - RP2040_SRAM_BASE > RP2040_SRAM_SIZE - width) return false;
        if (pop && (opcode & 0x100u)) {
            const uint8_t *word = &chip->sram[address - RP2040_SRAM_BASE + width - 4];
            uint32_t target = (uint32_t)word[0] | (uint32_t)word[1] << 8 |
                              (uint32_t)word[2] << 16 | (uint32_t)word[3] << 24;
            if (!(target & 1u) || (cpu->active_exception && target >= UINT32_C(0xfffffff0))) return false;
        }
        return true;
    }
    if ((opcode & 0xff00u) == 0x4400u || (opcode & 0xff00u) == 0x4600u) return true;
    if ((opcode & 0xff00u) == 0x4500u) {
        unsigned dest = (opcode & 7u) | ((opcode >> 4) & 8u);
        unsigned source = (opcode >> 3) & 15u;
        return dest != 15 && source != 15 && (dest >= 8 || source >= 8);
    }
    if ((opcode & 0xff07u) == 0x4700u) {
        unsigned source = (opcode >> 3) & 15u;
        uint32_t target = cpu->registers[source];
        return source != 15 && (target & 1u) && !(cpu->active_exception && target >= UINT32_C(0xfffffff0));
    }
    if ((opcode & 0xf800u) == 0x4800u) {
        width = 4; load = true;
        address = ((pc + 4u) & ~3u) + ((opcode & 0xffu) << 2);
    } else if ((opcode & 0xf000u) == 0x5000u) {
        unsigned kind = (opcode >> 9) & 7u;
        address = cpu->registers[(opcode >> 3) & 7u] + cpu->registers[(opcode >> 6) & 7u];
        width = kind == 0 || kind == 4 ? 4 : kind == 1 || kind == 5 || kind == 7 ? 2 : 1;
        load = kind >= 3;
    } else if ((opcode & 0xe000u) == 0x6000u) {
        width = (opcode & 0x1000u) ? 1 : 4;
        load = (opcode & 0x0800u) != 0;
        address = cpu->registers[(opcode >> 3) & 7u] + (((opcode >> 6) & 31u) * width);
    } else if ((opcode & 0xf000u) == 0x8000u) {
        width = 2;
        load = (opcode & 0x0800u) != 0;
        address = cpu->registers[(opcode >> 3) & 7u] + (((opcode >> 6) & 31u) << 1);
    } else if ((opcode & 0xf000u) == 0x9000u) {
        width = 4;
        load = (opcode & 0x0800u) != 0;
        address = cpu->registers[13] + ((opcode & 0xffu) << 2);
    } else return false;
    if (address & (width - 1u)) return false;
    if (address >= RP2040_SRAM_BASE && address - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - width)
        return true;
    if (!load) return false;
    if (address <= RP2040_BOOTROM_SIZE - width) return true;
    return address >= RP2040_XIP_BASE && address - RP2040_XIP_BASE <= RP2040_FLASH_SIZE - width &&
           chip->flash.xip_read_ready && chip->flash.image != NULL;
}

#endif
