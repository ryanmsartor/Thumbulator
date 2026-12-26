// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_CPU_DISPATCH_H
#define THUMBULATOR_CPU_DISPATCH_H

/* The top five bits select a family. Shared prefixes need a second check
 * inside the handler before any architectural state changes. */
#define THUMB_OPCODE_CLASSES(ENTRY) \
    ENTRY(0x00, shift_left_imm) \
    ENTRY(0x01, shift_right_imm) \
    ENTRY(0x02, arithmetic_shift_right_imm) \
    ENTRY(0x03, register_arithmetic) \
    ENTRY(0x04, mov_imm) \
    ENTRY(0x05, cmp_imm) \
    ENTRY(0x06, add_imm) \
    ENTRY(0x07, sub_imm) \
    ENTRY(0x08, data_processing) \
    ENTRY(0x09, ldr_literal) \
    ENTRY(0x0a, register_memory) \
    ENTRY(0x0b, register_memory) \
    ENTRY(0x0c, str_imm) \
    ENTRY(0x0d, ldr_imm) \
    ENTRY(0x0e, byte_store) \
    ENTRY(0x0f, byte_load) \
    ENTRY(0x10, halfword_store) \
    ENTRY(0x11, halfword_load) \
    ENTRY(0x12, sp_store) \
    ENTRY(0x13, sp_load) \
    ENTRY(0x14, pc_address) \
    ENTRY(0x15, sp_address) \
    ENTRY(0x16, misc) \
    ENTRY(0x17, misc) \
    ENTRY(0x18, store_multiple) \
    ENTRY(0x19, load_multiple) \
    ENTRY(0x1a, conditional_branch) \
    ENTRY(0x1b, conditional_branch) \
    ENTRY(0x1c, unconditional_branch) \
    ENTRY(0x1d, unsupported) \
    ENTRY(0x1e, thumb32) \
    ENTRY(0x1f, unsupported)

#endif
