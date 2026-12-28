// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

/* ARMv7 A32 emitter. r0 holds the CPU; r1 and r2 are caller-saved scratch.
 * The generated function is a leaf and can be entered from Thumb via BLX. */
static bool arm32_supports(rp2040_jit_operation op)
{
    switch (op) {
    case JIT_MOVS_IMMEDIATE: case JIT_LSL_IMMEDIATE: case JIT_LSR_IMMEDIATE:
    case JIT_ASR_IMMEDIATE: case JIT_HIGH_MOV_REGISTER: case JIT_HIGH_ADD_REGISTER:
    case JIT_HIGH_COMPARE: case JIT_COMPARE_IMMEDIATE: case JIT_COMPARE_REGISTER:
    case JIT_ADD_SUB_IMMEDIATE: case JIT_ADD_SUB_THREE_OPERAND:
    case JIT_AND_REGISTER: case JIT_EOR_REGISTER: case JIT_TEST_REGISTER:
    case JIT_CMN_REGISTER: case JIT_OR_REGISTER: case JIT_BIC_REGISTER:
    case JIT_NEG_REGISTER: case JIT_MVN_REGISTER: case JIT_MUL_REGISTER:
    case JIT_ADC_REGISTER: case JIT_SBC_REGISTER:
    case JIT_LSL_REGISTER: case JIT_LSR_REGISTER: case JIT_ASR_REGISTER: case JIT_ROR_REGISTER:
    case JIT_ADDRESS_IMMEDIATE: case JIT_SP_ADJUST:
    case JIT_SIGN_EXTEND_BYTE: case JIT_SIGN_EXTEND_HALF:
    case JIT_ZERO_EXTEND_BYTE: case JIT_ZERO_EXTEND_HALF:
    case JIT_REVERSE_BYTES: case JIT_REVERSE_HALFWORDS: case JIT_REVERSE_SIGNED_HALF:
    case JIT_BRANCH: case JIT_CONDITIONAL_BRANCH: case JIT_NOP:
        return true;
    default: return false;
    }
}

static bool arm32_word(rp2040_jit_code *code, uint32_t word)
{
    return rp2040_jit_code_emit(code, &word, sizeof(word)) != NULL;
}

static bool arm32_constant(rp2040_jit_code *code, unsigned reg, uint32_t value)
{
    uint32_t lo = value & 0xffffu, hi = value >> 16;
    return arm32_word(code, 0xe3000000u | (reg << 12) | ((lo & 0xf000u) << 4) | (lo & 0xfffu)) &&
           (!hi || arm32_word(code, 0xe3400000u | (reg << 12) | ((hi & 0xf000u) << 4) | (hi & 0xfffu)));
}

static bool arm32_flags(rp2040_jit_code *code, unsigned count)
{
    static const unsigned condition[] = {4, 0, 2, 6}; /* MI, EQ, CS, VS */
    const unsigned offsets[] = {offsetof(rp2040_cpu, negative), offsetof(rp2040_cpu, zero),
                                offsetof(rp2040_cpu, carry), offsetof(rp2040_cpu, overflow)};
    for (unsigned i = 0; i < count; ++i) {
        if (!arm32_word(code, 0xe3a02000u) ||
            !arm32_word(code, (condition[i] << 28) | 0x03a02001u) ||
            !arm32_word(code, 0xe5c02000u | offsets[i])) return false;
    }
    return true;
}

static bool emit_arm32(rp2040_jit_block *block)
{
    rp2040_jit_code *code = &block->code;
    const unsigned base = offsetof(rp2040_cpu, registers);
    for (unsigned i = 0; i < block->count; ++i) {
        rp2040_jit_instruction ins;
        if (!decode_instruction(block->opcodes[i], &ins) || !arm32_supports(ins.operation)) return false;
        rp2040_jit_operation op = ins.operation;
        unsigned dest = base + ins.destination * 4u;
        if (op == JIT_BRANCH || op == JIT_CONDITIONAL_BRANCH || op == JIT_NOP) continue;
        if (op == JIT_LSL_REGISTER || op == JIT_LSR_REGISTER ||
            op == JIT_ASR_REGISTER || op == JIT_ROR_REGISTER) {
            if (!arm32_word(code, 0xe92d4001u) ||
                !arm32_constant(code, 1, block->opcodes[i]) ||
                !arm32_constant(code, 12, (uintptr_t)jit_apply_register_shift) ||
                !arm32_word(code, 0xe12fff3cu) || !arm32_word(code, 0xe8bd4001u)) return false;
        } else if (op == JIT_ADDRESS_IMMEDIATE || op == JIT_SP_ADJUST) {
            if (op == JIT_ADDRESS_IMMEDIATE && ins.left == REG_PC) {
                uint32_t value = ((block->guest_pc + i * 2u + 4u) & ~3u) + ins.immediate;
                if (!arm32_constant(code, 1, value)) return false;
            } else {
                if (!arm32_word(code, 0xe5901000u | (base + REG_SP * 4u)) ||
                    !arm32_constant(code, 2, ins.immediate) ||
                    !arm32_word(code, ins.subtract ? 0xe0411002u : 0xe0811002u)) return false;
            }
            if (!arm32_word(code, 0xe5801000u | dest)) return false;
        } else if (op == JIT_SIGN_EXTEND_BYTE || op == JIT_SIGN_EXTEND_HALF ||
                   op == JIT_ZERO_EXTEND_BYTE || op == JIT_ZERO_EXTEND_HALF ||
                   op == JIT_REVERSE_BYTES || op == JIT_REVERSE_HALFWORDS || op == JIT_REVERSE_SIGNED_HALF) {
            uint32_t word = op == JIT_SIGN_EXTEND_BYTE ? 0xe6af1071u :
                            op == JIT_SIGN_EXTEND_HALF ? 0xe6bf1071u :
                            op == JIT_ZERO_EXTEND_BYTE ? 0xe6ef1071u :
                            op == JIT_ZERO_EXTEND_HALF ? 0xe6ff1071u :
                            op == JIT_REVERSE_BYTES ? 0xe6bf1f31u :
                            op == JIT_REVERSE_HALFWORDS ? 0xe6bf1fb1u : 0xe6ff1fb1u;
            if (!arm32_word(code, 0xe5901000u | (base + ins.right * 4u)) ||
                !arm32_word(code, word) || !arm32_word(code, 0xe5801000u | dest)) return false;
        } else if (op == JIT_ADC_REGISTER || op == JIT_SBC_REGISTER) {
            if (!arm32_word(code, 0xe5901000u | dest) ||
                !arm32_word(code, 0xe5d02000u | offsetof(rp2040_cpu, carry)) ||
                !arm32_word(code, 0xe3520001u) ||
                !arm32_word(code, 0xe5902000u | (base + ins.right * 4u)) ||
                !arm32_word(code, op == JIT_ADC_REGISTER ? 0xe0b11002u : 0xe0d11002u) ||
                !arm32_word(code, 0xe5801000u | dest) || !arm32_flags(code, 4)) return false;
        } else if (op == JIT_MUL_REGISTER) {
            if (!arm32_word(code, 0xe5901000u | dest) ||
                !arm32_word(code, 0xe5902000u | (base + ins.right * 4u)) ||
                !arm32_word(code, 0xe0110192u) || !arm32_word(code, 0xe5801000u | dest) ||
                !arm32_flags(code, 2)) return false;
        } else if (op == JIT_MOVS_IMMEDIATE) {
            if (!arm32_word(code, 0xe3b01000u | ins.immediate) ||
                !arm32_word(code, 0xe5801000u | dest) || !arm32_flags(code, 2)) return false;
        } else if (op == JIT_LSL_IMMEDIATE || op == JIT_LSR_IMMEDIATE || op == JIT_ASR_IMMEDIATE) {
            unsigned type = op == JIT_LSL_IMMEDIATE ? 0 : op == JIT_LSR_IMMEDIATE ? 1 : 2;
            if (!arm32_word(code, 0xe5901000u | (base + ins.right * 4u)) ||
                !arm32_word(code, 0xe1b01001u | (ins.immediate << 7) | (type << 5)) ||
                !arm32_word(code, 0xe5801000u | dest) ||
                !arm32_flags(code, op == JIT_LSL_IMMEDIATE && ins.immediate == 0 ? 2 : 3)) return false;
        } else if (op == JIT_HIGH_MOV_REGISTER || op == JIT_HIGH_ADD_REGISTER) {
            if (!arm32_word(code, 0xe5901000u | (base + ins.right * 4u))) return false;
            if (op == JIT_HIGH_ADD_REGISTER &&
                (!arm32_word(code, 0xe5902000u | dest) || !arm32_word(code, 0xe0811002u))) return false;
            if (ins.destination == REG_SP && !arm32_word(code, 0xe3c11003u)) return false;
            if (!arm32_word(code, 0xe5801000u | dest)) return false;
        } else {
            bool compare = op == JIT_COMPARE_IMMEDIATE || op == JIT_COMPARE_REGISTER ||
                           op == JIT_HIGH_COMPARE || op == JIT_TEST_REGISTER || op == JIT_CMN_REGISTER;
            bool logic = op == JIT_AND_REGISTER || op == JIT_EOR_REGISTER ||
                         op == JIT_TEST_REGISTER || op == JIT_OR_REGISTER ||
                         op == JIT_BIC_REGISTER || op == JIT_MVN_REGISTER;
            unsigned left = base + ins.left * 4u;
            if (op == JIT_NEG_REGISTER || op == JIT_MVN_REGISTER) {
                if (!arm32_word(code, 0xe5902000u | (base + ins.right * 4u))) return false;
            } else {
                if (!arm32_word(code, 0xe5901000u | left)) return false;
                if (ins.right_is_immediate) {
                    if (!arm32_constant(code, 2, ins.immediate)) return false;
                } else if (!arm32_word(code, 0xe5902000u | (base + ins.right * 4u))) return false;
            }
            uint32_t instruction = op == JIT_NEG_REGISTER ? 0xe2721000u :
                                   op == JIT_MVN_REGISTER ? 0xe1f01002u :
                                   op == JIT_AND_REGISTER || op == JIT_TEST_REGISTER ? 0xe0111002u :
                                   op == JIT_EOR_REGISTER ? 0xe0311002u :
                                   op == JIT_OR_REGISTER ? 0xe1911002u :
                                   op == JIT_BIC_REGISTER ? 0xe1d11002u :
                                   op == JIT_CMN_REGISTER ? 0xe0911002u :
                                   (compare || ins.subtract) ? 0xe0511002u : 0xe0911002u;
            if (!arm32_word(code, instruction) ||
                (!compare && !arm32_word(code, 0xe5801000u | dest)) ||
                !arm32_flags(code, logic ? 2 : 4)) return false;
        }
    }
    uint16_t last = block->opcodes[block->count - 1];
    uint32_t delta = block->count * 2u;
    if ((last & 0xf800u) == 0xe000u)
        delta = (uint32_t)((int32_t)delta + 2 + (int32_t)((last & 0x3ffu) << 1) - (int32_t)((last & 0x400u) << 1));
    return arm32_constant(code, 1, block->guest_pc + delta) &&
           arm32_word(code, 0xe5801000u | (base + REG_PC * 4u)) &&
           arm32_word(code, 0xe12fff1eu) && rp2040_jit_code_seal(code);
}
