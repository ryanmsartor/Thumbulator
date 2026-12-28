// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_JIT_MULTIPLE_H
#define THUMBULATOR_JIT_MULTIPLE_H

#include "rp2040_internal.h"

static inline bool rp2040_jit_multiple(uint16_t opcode)
{
    return (opcode & 0xf000u) == 0xc000u || (opcode & 0xf600u) == 0xb400u;
}

/* Validate the entire transfer before changing state. A rejected operation
 * must start from the original CPU and memory state on the bus path. */
static inline bool rp2040_jit_transfer_multiple(rp2040 *chip, uint32_t pc, uint16_t opcode)
{
    uint32_t *regs = chip->cpu.registers;
    bool stack = (opcode & 0xf000u) == 0xb000u;
    bool load = (opcode & 0x0800u) != 0;
    bool extra = stack && (opcode & 0x0100u) != 0;
    unsigned base = stack ? REG_SP : (opcode >> 8) & 7u;
    unsigned list = opcode & 255u;
    bool base_in_list = (list & (1u << base)) != 0;
    if ((!list && !extra) || (!load && base_in_list)) return false;

    unsigned count = extra;
    for (unsigned bits = list; bits; bits &= bits - 1u) ++count;
    unsigned size = count * 4u;
    uint32_t start = regs[base];
    if (stack && !load) start -= size;
    uint32_t offset = start - RP2040_SRAM_BASE;
    bool xip_load = false;
    if ((offset & 3u) || offset > RP2040_SRAM_SIZE - size) {
        if (!load || stack || start < RP2040_XIP_BASE ||
            start - RP2040_XIP_BASE > RP2040_FLASH_SIZE - size ||
            !chip->flash.xip_read_ready || chip->flash.image == NULL) return false;
        offset = start - RP2040_XIP_BASE;
        if ((offset & 3u) != 0) return false;
        xip_load = true;
    }

    const uint8_t *read_word = xip_load ? &chip->flash.image[offset] : &chip->sram[offset];
    uint8_t *write_word = xip_load ? NULL : &chip->sram[offset];
    uint32_t next_pc = pc + 2;
    if (extra && load) {
        uint32_t target = rp2040_read_le32(read_word + size - 4);
        if (!(target & 1u) || (chip->cpu.active_exception && target >= UINT32_C(0xfffffff0)))
            return false;
        next_pc = target & ~UINT32_C(1);
    }
    for (unsigned reg = 0; list >> reg; ++reg) {
        if (!(list & (1u << reg))) continue;
        if (load) regs[reg] = rp2040_read_le32(read_word);
        else rp2040_write_le32(write_word, regs[reg]);
        read_word += 4;
        if (write_word != NULL) write_word += 4;
    }
    if (extra && !load) rp2040_write_le32(write_word, regs[REG_LR]);
    if (!base_in_list) regs[base] = stack && !load ? start : start + size;
    regs[REG_PC] = next_pc;
    return true;
}

#endif
