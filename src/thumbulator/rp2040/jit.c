// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "jit.h"
#include "jit_memory.h"
#include "rp2040_internal.h"
#include "cpu_timing.h"
#include "cpu_budget.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#ifndef THUMBULATOR_JIT_BLOCK_MAX
#define THUMBULATOR_JIT_BLOCK_MAX 32
#endif
#ifdef THUMBULATOR_JIT_PROFILE
#include <stdio.h>
#include <time.h>
static unsigned long long profile_hits, profile_compiles, profile_evictions;
static unsigned long long profile_translated, profile_fallbacks, profile_interpreted;
static unsigned long long profile_guard, profile_source, profile_short, profile_budget, profile_failure;
static unsigned long long profile_attempts, profile_jit_ns, profile_jit_samples;
static unsigned long long profile_fallback_ns, profile_fallback_samples;
static unsigned long long profile_compile_ns;
static unsigned long long profile_lookup_ns, profile_lookup_samples;
static unsigned long long profile_native_ns, profile_native_samples, profile_native_instructions;
static unsigned long long profile_terminators[65536];
static unsigned long long profile_cycle_exits[65536], profile_cycle_exit_unfetchable;
static unsigned long long profile_cycle_transfers[65536];
static unsigned long long profile_exit_nonbranch, profile_exit_limit, profile_exit_source;
static unsigned long long profile_exit_miss, profile_exit_transfer, profile_exit_budget;
static unsigned long long profile_exit_transfer_opcodes[65536];
static unsigned long long profile_interpreted_opcodes[65536];
static unsigned long long profile_block_lengths[THUMBULATOR_JIT_BLOCK_MAX + 1];
static unsigned long long profile_block_chain_lengths[257];
static unsigned long long profile_block_chain_calls, profile_block_chain_total;
static unsigned profile_block_chain_max;
static void profile_block_length(unsigned count)
{
    if (count <= THUMBULATOR_JIT_BLOCK_MAX) ++profile_block_lengths[count];
}
static void profile_block_chain(unsigned count)
{
    unsigned bucket = count > 256 ? 256 : count;
    ++profile_block_chain_calls;
    profile_block_chain_total += count;
    if (count > profile_block_chain_max) profile_block_chain_max = count;
    ++profile_block_chain_lengths[bucket];
}
static unsigned long long profile_exit_miss_opcodes[65536];
static unsigned long long profile_exit_miss_regions[5];
static struct { uint32_t address; uint16_t opcode; unsigned long long count; }
    profile_memory_misses[256];
static void profile_memory_miss(uint16_t opcode, uint32_t address)
{
    unsigned slot = ((address >> 2) ^ opcode) & 255u;
    for (unsigned probe = 0; probe < 256; ++probe) {
        unsigned index = (slot + probe) & 255u;
        if (profile_memory_misses[index].count == 0 ||
            (profile_memory_misses[index].address == address &&
             profile_memory_misses[index].opcode == opcode)) {
            profile_memory_misses[index].address = address;
            profile_memory_misses[index].opcode = opcode;
            ++profile_memory_misses[index].count;
            return;
        }
    }
}
static void profile_terminator(uint16_t opcode)
{
    unsigned key = (opcode & 0xfc00u) == 0x4000u ? (opcode & 0xffc0u) : (opcode & 0xf800u);
    ++profile_terminators[key];
}
static unsigned long long jit_profile_now(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    return (unsigned long long)now.tv_sec * 1000000000ull + (unsigned long long)now.tv_nsec;
}
bool rp2040_jit_profile_sample(void)
{
    return (++profile_attempts & 1023u) == 0;
}
void rp2040_jit_profile_time(bool fallback, unsigned long long ns)
{
    if (fallback) { profile_fallback_ns += ns; ++profile_fallback_samples; }
    else { profile_jit_ns += ns; ++profile_jit_samples; }
}
void rp2040_jit_profile_transfer(void)
{
    ++profile_translated;
}
void rp2040_jit_profile_fallback(size_t steps)
{
    ++profile_fallbacks;
    profile_interpreted += steps;
}
void rp2040_jit_profile_interpreted_opcode(uint16_t opcode)
{
    ++profile_interpreted_opcodes[opcode];
}
#define PROFILE(x) (++profile_##x)
#define TRANSLATED(n) (profile_translated += (n))
#else
#define PROFILE(x) ((void)0)
#define TRANSLATED(n) ((void)0)
#endif

/* A32 emits up to four condition-code stores per arithmetic instruction. */
enum { JIT_BLOCK_MAX = THUMBULATOR_JIT_BLOCK_MAX, JIT_CODE_CAPACITY = 4096 };

#ifdef THUMBULATOR_JIT_CACHE_SIZE
_Static_assert(THUMBULATOR_JIT_CACHE_SIZE >= 2 &&
               (THUMBULATOR_JIT_CACHE_SIZE & (THUMBULATOR_JIT_CACHE_SIZE - 1)) == 0,
               "JIT cache size must be a power of two");
#endif

static unsigned cache_slots(void)
{
#ifdef THUMBULATOR_JIT_CACHE_SIZE
    return THUMBULATOR_JIT_CACHE_SIZE;
#else
    /* Keep the code mappings within 64 MiB
     * and use at most 8,192 slots on hosts with small pages. */
    size_t page = rp2040_jit_page_size();
    if (page == 0 || page > SIZE_MAX - (JIT_CODE_CAPACITY - 1u)) return 0;
    size_t mapping = ((JIT_CODE_CAPACITY + page - 1u) / page) * page;
    unsigned slots = 8192;
    while (slots >= 2 && mapping > (64u * 1024u * 1024u) / slots) slots /= 2;
    return slots;
#endif
}

typedef void (*rp2040_jit_function)(rp2040_cpu *cpu);

typedef struct {
    bool valid;
    uint32_t guest_pc;
    uint16_t opcodes[JIT_BLOCK_MAX];
    unsigned count;
    rp2040_jit_code code;
} rp2040_jit_block;

struct rp2040_jit_cache {
    unsigned set_count;
    uint32_t *short_xip;
    uint8_t *recent;
    rp2040_jit_block blocks[];
};

bool rp2040_jit_fetch_opcode(const rp2040 *chip, uint32_t pc, uint16_t *opcode)
{
    const uint8_t *bytes;
    if ((pc & 1u) != 0) return false;
    if (pc < RP2040_BOOTROM_SIZE) {
        if (pc > RP2040_BOOTROM_SIZE - 2) return false;
        bytes = &chip->bootrom[pc];
    } else if (pc >= RP2040_SRAM_BASE &&
               pc - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 2) {
        bytes = &chip->sram[pc - RP2040_SRAM_BASE];
    } else if (pc >= RP2040_XIP_BASE &&
               pc - RP2040_XIP_BASE <= RP2040_FLASH_SIZE - 2 &&
               chip->flash.xip_read_ready && chip->flash.image != NULL) {
        bytes = &chip->flash.image[pc - RP2040_XIP_BASE];
    } else {
        return false;
    }
    *opcode = (uint16_t)(bytes[0] | (bytes[1] << 8));
    return true;
}

static void finish_conditional_branch(rp2040_cpu *cpu, uint16_t opcode)
{
    unsigned condition = (opcode >> 8) & 15u;
    bool taken;
    if ((opcode & 0xf000u) != 0xd000u || condition >= 14u) return;
    switch (condition >> 1) {
    case 0: taken = cpu->zero; break;
    case 1: taken = cpu->carry; break;
    case 2: taken = cpu->negative; break;
    case 3: taken = cpu->overflow; break;
    case 4: taken = cpu->carry && !cpu->zero; break;
    case 5: taken = cpu->negative == cpu->overflow; break;
    default: taken = !cpu->zero && cpu->negative == cpu->overflow; break;
    }
    if (condition & 1u) taken = !taken;
    if (taken) {
        int32_t offset = (int32_t)((opcode & 0x7fu) << 1) -
                         (int32_t)((opcode & 0x80u) << 1);
        cpu->registers[REG_PC] += (uint32_t)(offset + 2);
    }
}

static bool is_mov_immediate(uint16_t opcode)
{
    return (opcode & 0xf800u) == 0x2000u;
}

static bool decode_high_register(uint16_t opcode, unsigned *operation,
                                 unsigned *destination, unsigned *source)
{
    if ((opcode & 0xfc00u) != 0x4400u) return false;
    *operation = (opcode >> 8) & 3u;
    *source = (opcode >> 3) & 15u;
    *destination = (opcode & 7u) | ((opcode >> 4) & 8u);
    /* PC forms branch or load control state outside this safe subset. */
    return (*operation == 0 || *operation == 1 || *operation == 2) &&
           *destination != REG_PC && *source != REG_PC;
}

typedef enum {
    JIT_MOVS_IMMEDIATE,
    JIT_LSL_IMMEDIATE,
    JIT_LSR_IMMEDIATE,
    JIT_ASR_IMMEDIATE,
    JIT_HIGH_MOV_REGISTER,
    JIT_HIGH_ADD_REGISTER,
    JIT_COMPARE_IMMEDIATE,
    JIT_COMPARE_REGISTER,
    JIT_AND_REGISTER,
    JIT_EOR_REGISTER,
    JIT_TEST_REGISTER,
    JIT_CMN_REGISTER,
    JIT_OR_REGISTER,
    JIT_BIC_REGISTER,
    JIT_MUL_REGISTER,
    JIT_NEG_REGISTER,
    JIT_MVN_REGISTER,
    JIT_HIGH_COMPARE,
    JIT_ADC_REGISTER,
    JIT_SBC_REGISTER,
    JIT_LSL_REGISTER,
    JIT_LSR_REGISTER,
    JIT_ASR_REGISTER,
    JIT_ROR_REGISTER,
    JIT_BRANCH,
    JIT_CONDITIONAL_BRANCH,
    JIT_ADD_SUB_IMMEDIATE,
    JIT_ADD_SUB_THREE_OPERAND,
    JIT_ADDRESS_IMMEDIATE,
    JIT_SP_ADJUST,
    JIT_NOP,
    JIT_SIGN_EXTEND_BYTE,
    JIT_SIGN_EXTEND_HALF,
    JIT_ZERO_EXTEND_BYTE,
    JIT_ZERO_EXTEND_HALF,
    JIT_REVERSE_BYTES,
    JIT_REVERSE_HALFWORDS,
    JIT_REVERSE_SIGNED_HALF
} rp2040_jit_operation;

typedef struct {
    rp2040_jit_operation operation;
    unsigned destination;
    unsigned left;
    unsigned right;
    unsigned immediate;
    bool right_is_immediate;
    bool subtract;
    bool write_result;
} rp2040_jit_instruction;

static bool decode_instruction(uint16_t opcode, rp2040_jit_instruction *instruction)
{
    unsigned high_operation, destination, source;
    *instruction = (rp2040_jit_instruction){ 0 };
    if ((opcode & 0xf000u) == 0xd000u && ((opcode >> 8) & 15u) < 14u) {
        instruction->operation = JIT_CONDITIONAL_BRANCH;
        return true;
    }
    if (opcode == 0xbf00u) {
        instruction->operation = JIT_NOP;
        return true;
    }
    if ((opcode & 0xffc0u) == 0xb200u || (opcode & 0xffc0u) == 0xb240u ||
        (opcode & 0xffc0u) == 0xb280u || (opcode & 0xffc0u) == 0xb2c0u ||
        (opcode & 0xffc0u) == 0xba00u || (opcode & 0xffc0u) == 0xba40u ||
        (opcode & 0xffc0u) == 0xbac0u) {
        unsigned kind = opcode & 0xffc0u;
        instruction->operation = kind == 0xb200u ? JIT_SIGN_EXTEND_HALF :
                                 kind == 0xb240u ? JIT_SIGN_EXTEND_BYTE :
                                 kind == 0xb280u ? JIT_ZERO_EXTEND_HALF :
                                 kind == 0xb2c0u ? JIT_ZERO_EXTEND_BYTE :
                                 kind == 0xba00u ? JIT_REVERSE_BYTES :
                                 kind == 0xba40u ? JIT_REVERSE_HALFWORDS : JIT_REVERSE_SIGNED_HALF;
        instruction->destination = opcode & 7u;
        instruction->right = (opcode >> 3) & 7u;
        return true;
    }
    if ((opcode & 0xf800u) == 0xe000u) {
        instruction->operation = JIT_BRANCH;
        return true;
    }
    if ((opcode & 0xfc00u) == 0x4000u) {
        unsigned operation = (opcode >> 6) & 15u;
        if (operation != 0 && operation != 1 && operation != 2 && operation != 3 &&
            operation != 4 && operation != 5 && operation != 6 && operation != 7 &&
            operation != 8 && operation != 9 &&
            operation != 10 && operation != 11 && operation != 12 &&
            operation != 13 && operation != 14 && operation != 15) return false;
        instruction->operation = operation == 0 ? JIT_AND_REGISTER :
                                 operation == 1 ? JIT_EOR_REGISTER :
                                 operation == 2 ? JIT_LSL_REGISTER :
                                 operation == 3 ? JIT_LSR_REGISTER :
                                 operation == 4 ? JIT_ASR_REGISTER :
                                 operation == 5 ? JIT_ADC_REGISTER :
                                 operation == 6 ? JIT_SBC_REGISTER :
                                 operation == 7 ? JIT_ROR_REGISTER :
                                 operation == 8 ? JIT_TEST_REGISTER :
                                 operation == 9 ? JIT_NEG_REGISTER :
                                 operation == 10 ? JIT_COMPARE_REGISTER :
                                 operation == 11 ? JIT_CMN_REGISTER :
                                 operation == 12 ? JIT_OR_REGISTER :
                                 operation == 13 ? JIT_MUL_REGISTER :
                                 operation == 14 ? JIT_BIC_REGISTER : JIT_MVN_REGISTER;
        instruction->destination = opcode & 7u;
        instruction->left = instruction->destination;
        instruction->right = (opcode >> 3) & 7u;
        instruction->right_is_immediate = false;
        instruction->subtract = operation == 10;
        instruction->write_result = operation != 8 && operation != 10 && operation != 11;
        return true;
    }
    if ((opcode & 0xf800u) == 0x1800u) {
        instruction->operation = JIT_ADD_SUB_THREE_OPERAND;
        instruction->destination = opcode & 7u;
        instruction->left = (opcode >> 3) & 7u;
        instruction->right_is_immediate = ((opcode >> 10) & 1u) != 0;
        instruction->right = (opcode >> 6) & 7u;
        instruction->immediate = instruction->right;
        instruction->subtract = ((opcode >> 9) & 1u) != 0;
        instruction->write_result = true;
        return true;
    }
    if ((opcode & 0xf000u) == 0xa000u) {
        instruction->operation = JIT_ADDRESS_IMMEDIATE;
        instruction->destination = (opcode >> 8) & 7u;
        instruction->left = (opcode & 0x0800u) ? REG_SP : REG_PC;
        instruction->immediate = (opcode & 0xffu) << 2;
        instruction->subtract = false;
        instruction->write_result = true;
        return true;
    }
    if ((opcode & 0xff00u) == 0xb000u) {
        instruction->operation = JIT_SP_ADJUST;
        instruction->immediate = (opcode & 0x7fu) << 2;
        instruction->subtract = (opcode & 0x80u) != 0;
        instruction->destination = REG_SP;
        instruction->left = REG_SP;
        instruction->write_result = true;
        return true;
    }
    if ((opcode & 0xe000u) == 0) {
        unsigned operation = (opcode >> 11) & 3u;
        if (operation == 3) return false;
        instruction->operation = operation == 0 ? JIT_LSL_IMMEDIATE :
                                 operation == 1 ? JIT_LSR_IMMEDIATE : JIT_ASR_IMMEDIATE;
        instruction->destination = opcode & 7u;
        instruction->right = (opcode >> 3) & 7u;
        instruction->immediate = (opcode >> 6) & 31u;
        return true;
    }
    if (is_mov_immediate(opcode)) {
        instruction->operation = JIT_MOVS_IMMEDIATE;
        instruction->destination = (opcode >> 8) & 7u;
        instruction->immediate = opcode & 0xffu;
        return true;
    }
    if ((opcode & 0xe000u) == 0x2000u) {
        unsigned operation = (opcode >> 11) & 3u;
        instruction->destination = (opcode >> 8) & 7u;
        instruction->left = instruction->destination;
        instruction->immediate = opcode & 0xffu;
        instruction->right_is_immediate = true;
        instruction->subtract = operation == 3;
        instruction->write_result = operation >= 2;
        instruction->operation = operation == 1 ? JIT_COMPARE_IMMEDIATE :
                                 JIT_ADD_SUB_IMMEDIATE;
        return true;
    }
    if (decode_high_register(opcode, &high_operation, &destination, &source)) {
        instruction->operation = high_operation == 0 ? JIT_HIGH_ADD_REGISTER :
                                 high_operation == 1 ? JIT_HIGH_COMPARE : JIT_HIGH_MOV_REGISTER;
        instruction->destination = destination;
        instruction->left = destination;
        instruction->right = source;
        instruction->subtract = false;
        instruction->write_result = true;
        return true;
    }
    return false;
}

#if defined(__arm__) && defined(__ARM_ARCH) && __ARM_ARCH >= 7 && defined(__ARM_ARCH_ISA_ARM) && __ARM_ARCH_ISA_ARM && \
    defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
static void jit_apply_register_shift(rp2040_cpu *cpu, uint16_t opcode);
#include "jit_arm32.inc"
#endif

static bool is_translatable(uint16_t opcode)
{
    rp2040_jit_instruction instruction;
    if (!decode_instruction(opcode, &instruction)) return false;
#if defined(__arm__) && defined(__ARM_ARCH) && __ARM_ARCH >= 7 && defined(__ARM_ARCH_ISA_ARM) && __ARM_ARCH_ISA_ARM && \
    defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    return arm32_supports(instruction.operation);
#else
    return true;
#endif
}

static bool is_branch(uint16_t opcode)
{
    return (opcode >= 0xd000 && opcode < 0xde00) ||
           (opcode >= 0xe000 && opcode < 0xe800);
}

static bool can_continue(uint16_t opcode)
{
    return opcode < 0x4400 || (opcode & 0xff00u) == 0x4600;
}

static bool cycle_block_opcode(uint16_t opcode)
{
    unsigned operation, destination, source;
    return opcode < 0x4400u ||
           decode_high_register(opcode, &operation, &destination, &source);
}

static void jit_apply_register_shift(rp2040_cpu *cpu, uint16_t opcode)
{
    unsigned operation = (opcode >> 6) & 15u;
    unsigned destination = opcode & 7u;
    unsigned source = (opcode >> 3) & 7u;
    unsigned amount = cpu->registers[source] & 0xffu;
    uint32_t value = cpu->registers[destination];
    if (operation == 2) {
        if (amount != 0) {
            cpu->carry = amount <= 32 && ((value >> (32u - amount)) & 1u) != 0;
            value = amount < 32 ? value << amount : 0;
        }
    } else if (operation == 3) {
        if (amount != 0) {
            cpu->carry = amount <= 32 && ((value >> (amount - 1u)) & 1u) != 0;
            value = amount < 32 ? value >> amount : 0;
        }
    } else if (operation == 4) {
        bool sign = (value >> 31) != 0;
        if (amount != 0) {
            if (amount >= 32) { cpu->carry = sign; value = sign ? UINT32_MAX : 0; }
            else {
                cpu->carry = ((value >> (amount - 1u)) & 1u) != 0;
                value = (value >> amount) | (sign ? UINT32_MAX << (32u - amount) : 0);
            }
        }
    } else if (operation == 7) {
        if (amount != 0) {
            unsigned rotation = amount & 31u;
            if (rotation != 0) value = (value >> rotation) | (value << (32u - rotation));
            cpu->carry = (value >> 31) != 0;
        }
    }
    cpu->registers[destination] = value;
    cpu->negative = (value >> 31) != 0;
    cpu->zero = value == 0;
}

static bool emit_register_shift_call(rp2040_jit_block *block, uint16_t opcode)
{
    uintptr_t target = (uintptr_t)jit_apply_register_shift;
#if defined(__aarch64__)
    unsigned part;
    const uint32_t save[] = { UINT32_C(0xa9bf7be0), UINT32_C(0x52800001) | ((uint32_t)opcode << 5) };
    const uint32_t restore = UINT32_C(0xa8c17be0);
    for (part = 0; part < 2; ++part) if (!rp2040_jit_code_emit(&block->code, &save[part], 4)) return false;
    for (part = 0; part < 4; ++part) {
        uint32_t mov = (part == 0 ? UINT32_C(0xd2800010) : UINT32_C(0xf2800010)) |
                       (part << 21) | ((uint32_t)((target >> (part * 16)) & 0xffffu) << 5);
        if (!rp2040_jit_code_emit(&block->code, &mov, 4)) return false;
    }
    {
        const uint32_t call = UINT32_C(0xd63f0200);
        if (!rp2040_jit_code_emit(&block->code, &call, 4) ||
            !rp2040_jit_code_emit(&block->code, &restore, 4)) return false;
    }
#elif defined(__x86_64__) && !defined(_WIN32)
    uint8_t bytes[] = { 0x57, 0xbe, (uint8_t)opcode, (uint8_t)(opcode >> 8), 0, 0,
        0x48, 0xb8, (uint8_t)target, (uint8_t)(target >> 8), (uint8_t)(target >> 16),
        (uint8_t)(target >> 24), (uint8_t)(target >> 32), (uint8_t)(target >> 40),
        (uint8_t)(target >> 48), (uint8_t)(target >> 56), 0xff, 0xd0, 0x5f };
    if (!rp2040_jit_code_emit(&block->code, bytes, sizeof(bytes))) return false;
#else
    (void)target; (void)opcode;
    return false;
#endif
    return true;
}

#if defined(__aarch64__)
static bool emit_word(rp2040_jit_code *code, uint32_t word)
{
    return rp2040_jit_code_emit(code, &word, sizeof(word)) != NULL;
}

static bool emit_aarch64(rp2040_jit_block *block)
{
    unsigned i;
    const uint32_t registers_offset = (uint32_t)offsetof(rp2040_cpu, registers);
    const uint32_t zero_offset = (uint32_t)offsetof(rp2040_cpu, zero);
    const uint32_t negative_offset = (uint32_t)offsetof(rp2040_cpu, negative);
    const uint32_t carry_offset = (uint32_t)offsetof(rp2040_cpu, carry);
    const uint32_t overflow_offset = (uint32_t)offsetof(rp2040_cpu, overflow);
    const uint32_t pc_offset = registers_offset + REG_PC * sizeof(uint32_t);
    for (i = 0; i < block->count; ++i) {
        uint16_t opcode = block->opcodes[i];
        rp2040_jit_instruction instruction;
        if (!decode_instruction(opcode, &instruction)) return false;
        if (instruction.operation == JIT_BRANCH || instruction.operation == JIT_CONDITIONAL_BRANCH) continue;
        if (instruction.operation == JIT_LSL_REGISTER || instruction.operation == JIT_LSR_REGISTER ||
            instruction.operation == JIT_ASR_REGISTER || instruction.operation == JIT_ROR_REGISTER) {
            if (!emit_register_shift_call(block, opcode)) return false;
            continue;
        }
        if (instruction.operation == JIT_ADDRESS_IMMEDIATE || instruction.operation == JIT_SP_ADJUST) {
            uint32_t destination_offset = registers_offset + instruction.destination * sizeof(uint32_t);
            if (instruction.operation == JIT_ADDRESS_IMMEDIATE && instruction.left == REG_PC) {
                uint32_t address = ((block->guest_pc + i * 2u + 4u) & ~UINT32_C(3)) + instruction.immediate;
                if (!emit_word(&block->code, UINT32_C(0x52800001) | ((address & 0xffffu) << 5)) ||
                    !emit_word(&block->code, UINT32_C(0x72a00001) | ((address >> 16) << 5)) ||
                    !emit_word(&block->code, UINT32_C(0xb9000001) | ((destination_offset / 4) << 10))) return false;
            } else {
                uint32_t source_offset = registers_offset + instruction.left * sizeof(uint32_t);
                if (!emit_word(&block->code, UINT32_C(0xb9400001) | ((source_offset / 4) << 10)) ||
                    !emit_word(&block->code, (instruction.subtract ? UINT32_C(0x51000021) : UINT32_C(0x11000021)) |
                               (instruction.immediate << 10)) ||
                    !emit_word(&block->code, UINT32_C(0xb9000001) | ((destination_offset / 4) << 10))) return false;
            }
            continue;
        }
        if (instruction.operation == JIT_NOP) continue;
        if (instruction.operation == JIT_SIGN_EXTEND_BYTE || instruction.operation == JIT_SIGN_EXTEND_HALF ||
            instruction.operation == JIT_ZERO_EXTEND_BYTE || instruction.operation == JIT_ZERO_EXTEND_HALF ||
            instruction.operation == JIT_REVERSE_BYTES || instruction.operation == JIT_REVERSE_HALFWORDS ||
            instruction.operation == JIT_REVERSE_SIGNED_HALF) {
            uint32_t source_offset = registers_offset + instruction.right * sizeof(uint32_t);
            uint32_t destination_offset = registers_offset + instruction.destination * sizeof(uint32_t);
            uint32_t operation = instruction.operation == JIT_SIGN_EXTEND_BYTE ? UINT32_C(0x13001c41) :
                                 instruction.operation == JIT_SIGN_EXTEND_HALF ? UINT32_C(0x13003c41) :
                                 instruction.operation == JIT_ZERO_EXTEND_BYTE ? UINT32_C(0x53001c41) :
                                 instruction.operation == JIT_ZERO_EXTEND_HALF ? UINT32_C(0x53003c41) :
                                 instruction.operation == JIT_REVERSE_BYTES ? UINT32_C(0x5ac00841) :
                                 UINT32_C(0x5ac00441);
            if (!emit_word(&block->code, UINT32_C(0xb9400002) | ((source_offset / 4) << 10)) ||
                !emit_word(&block->code, operation) ||
                (instruction.operation == JIT_REVERSE_SIGNED_HALF &&
                 !emit_word(&block->code, UINT32_C(0x13003c21))) ||
                !emit_word(&block->code, UINT32_C(0xb9000001) | ((destination_offset / 4) << 10))) return false;
            continue;
        }
        if (instruction.operation == JIT_MOVS_IMMEDIATE) {
            uint32_t reg_offset = registers_offset + instruction.destination * sizeof(uint32_t);
            unsigned immediate = instruction.immediate;
            uint32_t mov_value = UINT32_C(0x52800001) | (immediate << 5);
            uint32_t store_reg = UINT32_C(0xb9000001) | ((reg_offset / 4) << 10);
            uint32_t mov_zero = UINT32_C(0x52800001) | ((immediate == 0 ? 1u : 0u) << 5);
            uint32_t store_zero = UINT32_C(0x39000001) | (zero_offset << 10);
            uint32_t mov_negative = UINT32_C(0x52800001);
            uint32_t store_negative = UINT32_C(0x39000001) | (negative_offset << 10);
            if (!emit_word(&block->code, mov_value) || !emit_word(&block->code, store_reg) ||
                !emit_word(&block->code, mov_zero) || !emit_word(&block->code, store_zero) ||
                !emit_word(&block->code, mov_negative) || !emit_word(&block->code, store_negative))
                return false;
        } else if (instruction.operation == JIT_LSL_IMMEDIATE ||
                   instruction.operation == JIT_LSR_IMMEDIATE ||
                   instruction.operation == JIT_ASR_IMMEDIATE) {
            uint32_t source_offset = registers_offset + instruction.right * sizeof(uint32_t);
            uint32_t destination_offset = registers_offset + instruction.destination * sizeof(uint32_t);
            unsigned shift = instruction.immediate;
            bool lsl = instruction.operation == JIT_LSL_IMMEDIATE;
            bool lsr = instruction.operation == JIT_LSR_IMMEDIATE;
            if (!emit_word(&block->code, UINT32_C(0xb9400001) | ((source_offset / 4) << 10)))
                return false;
            if (!lsl || shift != 0) {
                unsigned bit = lsl ? 32u - shift : shift == 0 ? 31u : shift - 1u;
                uint32_t carry_extract = UINT32_C(0x53000002) |
                                         (bit << 16) | (bit << 10) | (1u << 5);
                uint32_t carry_store = UINT32_C(0x39000002) | (carry_offset << 10);
                if (!emit_word(&block->code, carry_extract) ||
                    !emit_word(&block->code, carry_store)) return false;
            }
            if (lsl && shift != 0) {
                uint32_t immr = (32u - shift) & 31u;
                uint32_t imms = 31u - shift;
                uint32_t shifted = UINT32_C(0x53000021) | (immr << 16) | (imms << 10);
                if (!emit_word(&block->code, shifted)) return false;
            } else if (lsr && shift == 0) {
                if (!emit_word(&block->code, UINT32_C(0x2a1f03e1))) return false;
            } else if (lsr) {
                uint32_t shifted = UINT32_C(0x53000021) | (shift << 16) | (31u << 10);
                if (!emit_word(&block->code, shifted)) return false;
            } else if (!lsl) {
                unsigned effective_shift = shift == 0 ? 31u : shift;
                uint32_t shifted = UINT32_C(0x13000021) |
                                   (effective_shift << 16) | (31u << 10);
                if (!emit_word(&block->code, shifted)) return false;
            }
            if (!emit_word(&block->code, UINT32_C(0xb9000001) | ((destination_offset / 4) << 10)) ||
                !emit_word(&block->code, UINT32_C(0x7100003f)) ||
                !emit_word(&block->code, UINT32_C(0xd53b4203))) return false;
            {
                const uint32_t shifts[] = { 31, 30 };
                const uint32_t offsets[] = { negative_offset, zero_offset };
                unsigned flag;
                for (flag = 0; flag < 2; ++flag) {
                    uint32_t bit = shifts[flag];
                    uint32_t extract = UINT32_C(0x53000002) |
                                       (bit << 16) | (bit << 10) | (3u << 5);
                    uint32_t store = UINT32_C(0x39000002) | (offsets[flag] << 10);
                    if (!emit_word(&block->code, extract) || !emit_word(&block->code, store))
                        return false;
                }
            }
        } else if (instruction.operation == JIT_NEG_REGISTER ||
                   instruction.operation == JIT_MVN_REGISTER) {
            uint32_t source_offset = registers_offset + instruction.right * sizeof(uint32_t);
            uint32_t destination_offset = registers_offset + instruction.destination * sizeof(uint32_t);
            if (!emit_word(&block->code, UINT32_C(0xb9400002) | ((source_offset / 4) << 10)) ||
                !emit_word(&block->code, instruction.operation == JIT_NEG_REGISTER ?
                           UINT32_C(0x6b0203e1) : UINT32_C(0x2a2203e1)) ||
                !emit_word(&block->code, UINT32_C(0xb9000001) | ((destination_offset / 4) << 10)))
                return false;
            if (instruction.operation == JIT_MVN_REGISTER &&
                !emit_word(&block->code, UINT32_C(0x7100003f))) return false;
            if (!emit_word(&block->code, UINT32_C(0xd53b4203))) return false;
            {
                const uint32_t shifts[] = { 31, 30, 29, 28 };
                const uint32_t offsets[] = { negative_offset, zero_offset, carry_offset, overflow_offset };
                unsigned n = instruction.operation == JIT_NEG_REGISTER ? 4u : 2u, flag;
                for (flag = 0; flag < n; ++flag) {
                    uint32_t extract = UINT32_C(0x53000002) | (shifts[flag] << 16) |
                                       (shifts[flag] << 10) | (3u << 5);
                    uint32_t store = UINT32_C(0x39000002) | (offsets[flag] << 10);
                    if (!emit_word(&block->code, extract) || !emit_word(&block->code, store)) return false;
                }
            }
        } else if (instruction.operation == JIT_HIGH_MOV_REGISTER ||
                   instruction.operation == JIT_HIGH_ADD_REGISTER ||
                   instruction.operation == JIT_HIGH_COMPARE) {
            uint32_t destination_offset = registers_offset + instruction.destination * sizeof(uint32_t);
            uint32_t source_offset = registers_offset + instruction.right * sizeof(uint32_t);
            if (!emit_word(&block->code, UINT32_C(0xb9400001) | ((source_offset / 4) << 10)))
                return false;
            if (instruction.operation == JIT_HIGH_COMPARE &&
                (!emit_word(&block->code, UINT32_C(0xb9400002) | ((destination_offset / 4) << 10)) ||
                 !emit_word(&block->code, UINT32_C(0x6b010042)) ||
                 !emit_word(&block->code, UINT32_C(0xd53b4203)))) return false;
            if (instruction.operation == JIT_HIGH_COMPARE) {
                const uint32_t shifts[] = { 31, 30, 29, 28 };
                const uint32_t offsets[] = { negative_offset, zero_offset, carry_offset, overflow_offset };
                unsigned flag;
                for (flag = 0; flag < 4; ++flag) {
                    uint32_t extract = UINT32_C(0x53000002) | (shifts[flag] << 16) |
                                       (shifts[flag] << 10) | (3u << 5);
                    uint32_t store = UINT32_C(0x39000002) | (offsets[flag] << 10);
                    if (!emit_word(&block->code, extract) || !emit_word(&block->code, store)) return false;
                }
            }
            if (instruction.operation == JIT_HIGH_ADD_REGISTER &&
                (!emit_word(&block->code, UINT32_C(0xb9400002) | ((destination_offset / 4) << 10)) ||
                 !emit_word(&block->code, UINT32_C(0x0b010042)))) return false;
            if (instruction.operation != JIT_HIGH_COMPARE && instruction.destination == REG_SP &&
                !emit_word(&block->code, instruction.operation == JIT_HIGH_ADD_REGISTER ?
                           UINT32_C(0x121e7442) : UINT32_C(0x121e7421))) return false;
            if (instruction.operation != JIT_HIGH_COMPARE &&
                !emit_word(&block->code, UINT32_C(0xb9000000) |
                           (instruction.operation == JIT_HIGH_ADD_REGISTER ? 2u : 1u) |
                           ((destination_offset / 4) << 10))) return false;
        } else if (instruction.operation == JIT_ADC_REGISTER ||
                   instruction.operation == JIT_SBC_REGISTER) {
            uint32_t left_offset = registers_offset + instruction.destination * sizeof(uint32_t);
            uint32_t right_offset = registers_offset + instruction.right * sizeof(uint32_t);
            uint32_t carry_offset = (uint32_t)offsetof(rp2040_cpu, carry);
            if (!emit_word(&block->code, UINT32_C(0xb9400001) | ((left_offset / 4) << 10)) ||
                !emit_word(&block->code, UINT32_C(0xb9400002) | ((right_offset / 4) << 10)) ||
                !emit_word(&block->code, UINT32_C(0x39400003) | (carry_offset << 10)) ||
                !emit_word(&block->code, UINT32_C(0x53030863)) ||
                !emit_word(&block->code, UINT32_C(0xd51b4203)) ||
                !emit_word(&block->code, instruction.operation == JIT_ADC_REGISTER ?
                           UINT32_C(0x3a020021) : UINT32_C(0x7a020021)) ||
                !emit_word(&block->code, UINT32_C(0xb9000001) | ((left_offset / 4) << 10)) ||
                !emit_word(&block->code, UINT32_C(0xd53b4203))) return false;
            {
                const uint32_t shifts[] = { 31, 30, 29, 28 };
                const uint32_t offsets[] = { negative_offset, zero_offset, carry_offset, overflow_offset };
                unsigned flag;
                for (flag = 0; flag < 4; ++flag) {
                    uint32_t extract = UINT32_C(0x53000002) | (shifts[flag] << 16) |
                                       (shifts[flag] << 10) | (3u << 5);
                    uint32_t store = UINT32_C(0x39000002) | (offsets[flag] << 10);
                    if (!emit_word(&block->code, extract) || !emit_word(&block->code, store)) return false;
                }
            }
        } else if (instruction.operation == JIT_MUL_REGISTER) {
            uint32_t source_offset = registers_offset + instruction.right * sizeof(uint32_t);
            uint32_t destination_offset = registers_offset + instruction.destination * sizeof(uint32_t);
            if (!emit_word(&block->code, UINT32_C(0xb9400001) | ((destination_offset / 4) << 10)) ||
                !emit_word(&block->code, UINT32_C(0xb9400002) | ((source_offset / 4) << 10)) ||
                !emit_word(&block->code, UINT32_C(0x1b027c21)) ||
                !emit_word(&block->code, UINT32_C(0xb9000001) | ((destination_offset / 4) << 10)) ||
                !emit_word(&block->code, UINT32_C(0x7100003f)) ||
                !emit_word(&block->code, UINT32_C(0xd53b4203))) return false;
            {
                const uint32_t shifts[] = { 31, 30 };
                const uint32_t offsets[] = { negative_offset, zero_offset };
                unsigned flag;
                for (flag = 0; flag < 2; ++flag) {
                    uint32_t extract = UINT32_C(0x53000002) |
                        (shifts[flag] << 16) | (shifts[flag] << 10) | (3u << 5);
                    uint32_t store = UINT32_C(0x39000002) | (offsets[flag] << 10);
                    if (!emit_word(&block->code, extract) || !emit_word(&block->code, store))
                        return false;
                }
            }
        } else {
            uint32_t left_offset = registers_offset + instruction.left * sizeof(uint32_t);
            bool compare = instruction.operation == JIT_COMPARE_IMMEDIATE ||
                           instruction.operation == JIT_COMPARE_REGISTER;
            bool no_result = compare || instruction.operation == JIT_TEST_REGISTER ||
                             instruction.operation == JIT_CMN_REGISTER;
            bool logic = instruction.operation == JIT_AND_REGISTER ||
                         instruction.operation == JIT_EOR_REGISTER ||
                         instruction.operation == JIT_TEST_REGISTER ||
                         instruction.operation == JIT_OR_REGISTER ||
                         instruction.operation == JIT_BIC_REGISTER;
            bool subtract = compare || instruction.subtract;
            if (!emit_word(&block->code, UINT32_C(0xb9400001) | ((left_offset / 4) << 10)))
                return false;
            if (!instruction.right_is_immediate) {
                uint32_t right_offset = registers_offset + instruction.right * sizeof(uint32_t);
                if (!emit_word(&block->code, UINT32_C(0xb9400002) | ((right_offset / 4) << 10)))
                    return false;
            }
            if (instruction.right_is_immediate) {
                uint32_t base = subtract ? UINT32_C(0x71000021) : UINT32_C(0x31000021);
                if (!emit_word(&block->code, base | (instruction.immediate << 10))) return false;
            } else {
                uint32_t arithmetic = logic ?
                    (instruction.operation == JIT_EOR_REGISTER ? UINT32_C(0x4a020021) :
                     instruction.operation == JIT_OR_REGISTER ? UINT32_C(0x2a020021) :
                     instruction.operation == JIT_BIC_REGISTER ? UINT32_C(0x0a220021) :
                     UINT32_C(0x0a020021)) :
                    (subtract ? UINT32_C(0x6b020021) : UINT32_C(0x2b020021));
                if (!emit_word(&block->code, arithmetic)) return false;
            }
            if (instruction.write_result && !no_result) {
                uint32_t destination_offset = registers_offset + instruction.destination * sizeof(uint32_t);
                if (!emit_word(&block->code, UINT32_C(0xb9000001) | ((destination_offset / 4) << 10)))
                    return false;
            }
            if (logic && !emit_word(&block->code, UINT32_C(0x7100003f))) return false;
            {
                const uint32_t conditions[] = { 0x1a9f57e2, 0x1a9f17e2, 0x1a9f37e2, 0x1a9f77e2 };
                const uint32_t offsets[] = { negative_offset, zero_offset, carry_offset, overflow_offset };
                for (unsigned flag = 0; flag < (logic ? 2u : 4u); ++flag) {
                    if (!emit_word(&block->code, conditions[flag]) ||
                        !emit_word(&block->code, UINT32_C(0x39000002) | (offsets[flag] << 10))) return false;
                }
            }
        }
    }
    {
        uint16_t last = block->opcodes[block->count - 1];
        uint32_t delta = block->count * 2u;
        if ((last & 0xf800u) == 0xe000u)
            delta = (uint32_t)((int32_t)delta + 2 +
                    (int32_t)((last & 0x3ffu) << 1) - (int32_t)((last & 0x400u) << 1));
        uint32_t next_pc = block->guest_pc + delta;
        if (!emit_word(&block->code, UINT32_C(0x52800001) | ((next_pc & 0xffffu) << 5)) ||
            !emit_word(&block->code, UINT32_C(0x72a00001) | ((next_pc >> 16) << 5)) ||
            !emit_word(&block->code, UINT32_C(0xb9000001) | ((pc_offset / 4) << 10)))
            return false;
    }
    if (!emit_word(&block->code, UINT32_C(0xd65f03c0))) return false;
    return rp2040_jit_code_seal(&block->code);
}
#elif defined(__x86_64__) && !defined(_WIN32)
static bool emit_bytes(rp2040_jit_code *code, const uint8_t *bytes, size_t size)
{
    return rp2040_jit_code_emit(code, bytes, size) != NULL;
}

static bool emit_store_reg(rp2040_jit_code *code, uint32_t offset, uint32_t value)
{
    uint8_t mov[] = { 0xb8, (uint8_t)value, (uint8_t)(value >> 8),
                      (uint8_t)(value >> 16), (uint8_t)(value >> 24) };
    uint8_t store[] = { 0x89, 0x87, (uint8_t)offset, (uint8_t)(offset >> 8),
                        (uint8_t)(offset >> 16), (uint8_t)(offset >> 24) };
    return emit_bytes(code, mov, sizeof(mov)) && emit_bytes(code, store, sizeof(store));
}

static bool emit_store_bool(rp2040_jit_code *code, uint32_t offset, bool value)
{
    uint8_t bytes[] = { 0xc6, 0x87, (uint8_t)offset, (uint8_t)(offset >> 8),
                        (uint8_t)(offset >> 16), (uint8_t)(offset >> 24),
                        (uint8_t)(value ? 1 : 0) };
    return emit_bytes(code, bytes, sizeof(bytes));
}

static bool emit_x86_store_eax(rp2040_jit_code *code, uint32_t offset)
{
    uint8_t store[] = { 0x89, 0x87, (uint8_t)offset, (uint8_t)(offset >> 8),
                        (uint8_t)(offset >> 16), (uint8_t)(offset >> 24) };
    return emit_bytes(code, store, sizeof(store));
}

static bool emit_x86_setcc(rp2040_jit_code *code, uint8_t condition, uint32_t offset)
{
    uint8_t set[] = { 0x0f, condition, 0x87, (uint8_t)offset, (uint8_t)(offset >> 8),
                      (uint8_t)(offset >> 16), (uint8_t)(offset >> 24) };
    return emit_bytes(code, set, sizeof(set));
}

static bool emit_x86_64(rp2040_jit_block *block)
{
    unsigned i;
    const uint32_t registers_offset = (uint32_t)offsetof(rp2040_cpu, registers);
    const uint32_t pc_offset = registers_offset + REG_PC * sizeof(uint32_t);
    for (i = 0; i < block->count; ++i) {
        uint16_t opcode = block->opcodes[i];
        rp2040_jit_instruction instruction;
        if (!decode_instruction(opcode, &instruction)) return false;
        if (instruction.operation == JIT_BRANCH || instruction.operation == JIT_CONDITIONAL_BRANCH) continue;
        if (instruction.operation == JIT_LSL_REGISTER || instruction.operation == JIT_LSR_REGISTER ||
            instruction.operation == JIT_ASR_REGISTER || instruction.operation == JIT_ROR_REGISTER) {
            if (!emit_register_shift_call(block, opcode)) return false;
            continue;
        }
        if (instruction.operation == JIT_ADDRESS_IMMEDIATE || instruction.operation == JIT_SP_ADJUST) {
            uint32_t destination_offset = registers_offset + instruction.destination * sizeof(uint32_t);
            if (instruction.operation == JIT_ADDRESS_IMMEDIATE && instruction.left == REG_PC) {
                uint32_t address = ((block->guest_pc + i * 2u + 4u) & ~UINT32_C(3)) + instruction.immediate;
                if (!emit_store_reg(&block->code, destination_offset, address)) return false;
            } else {
                uint32_t source_offset = registers_offset + instruction.left * sizeof(uint32_t);
                uint8_t load[] = { 0x8b, 0x87, (uint8_t)source_offset, (uint8_t)(source_offset >> 8),
                                   (uint8_t)(source_offset >> 16), (uint8_t)(source_offset >> 24) };
                uint8_t arithmetic[] = { 0x81, instruction.subtract ? 0xe8 : 0xc0,
                    (uint8_t)instruction.immediate, (uint8_t)(instruction.immediate >> 8),
                    (uint8_t)(instruction.immediate >> 16), (uint8_t)(instruction.immediate >> 24) };
                if (!emit_bytes(&block->code, load, sizeof(load)) ||
                    !emit_bytes(&block->code, arithmetic, sizeof(arithmetic)) ||
                    !emit_x86_store_eax(&block->code, destination_offset)) return false;
            }
            continue;
        }
        if (instruction.operation == JIT_NOP) continue;
        if (instruction.operation == JIT_SIGN_EXTEND_BYTE || instruction.operation == JIT_SIGN_EXTEND_HALF ||
            instruction.operation == JIT_ZERO_EXTEND_BYTE || instruction.operation == JIT_ZERO_EXTEND_HALF ||
            instruction.operation == JIT_REVERSE_BYTES || instruction.operation == JIT_REVERSE_HALFWORDS ||
            instruction.operation == JIT_REVERSE_SIGNED_HALF) {
            uint32_t source_offset = registers_offset + instruction.right * sizeof(uint32_t);
            uint32_t destination_offset = registers_offset + instruction.destination * sizeof(uint32_t);
            if (instruction.operation == JIT_REVERSE_BYTES ||
                instruction.operation == JIT_REVERSE_HALFWORDS ||
                instruction.operation == JIT_REVERSE_SIGNED_HALF) {
                uint8_t load[] = { 0x8b, 0x87, (uint8_t)source_offset, (uint8_t)(source_offset >> 8),
                                   (uint8_t)(source_offset >> 16), (uint8_t)(source_offset >> 24) };
                const uint8_t reverse_bytes[] = { 0x0f, 0xc8 };
                const uint8_t reverse_halfwords[] = { 0xc1, 0xc8, 0x10 };
                const uint8_t reverse_signed_half[] = { 0x66, 0xc1, 0xc0, 0x08, 0x0f, 0xbf, 0xc0 };
                if (!emit_bytes(&block->code, load, sizeof(load)) ||
                    ((instruction.operation == JIT_REVERSE_BYTES ||
                      instruction.operation == JIT_REVERSE_HALFWORDS) &&
                     !emit_bytes(&block->code, reverse_bytes, sizeof(reverse_bytes))) ||
                    (instruction.operation == JIT_REVERSE_HALFWORDS &&
                     !emit_bytes(&block->code, reverse_halfwords, sizeof(reverse_halfwords))) ||
                    (instruction.operation == JIT_REVERSE_SIGNED_HALF &&
                     !emit_bytes(&block->code, reverse_signed_half, sizeof(reverse_signed_half))) ||
                    !emit_x86_store_eax(&block->code, destination_offset)) return false;
            } else {
                uint8_t extend[] = { 0x0f,
                    instruction.operation == JIT_SIGN_EXTEND_BYTE ? 0xbe :
                    instruction.operation == JIT_SIGN_EXTEND_HALF ? 0xbf :
                    instruction.operation == JIT_ZERO_EXTEND_BYTE ? 0xb6 : 0xb7,
                    0x87, (uint8_t)source_offset, (uint8_t)(source_offset >> 8),
                    (uint8_t)(source_offset >> 16), (uint8_t)(source_offset >> 24) };
                if (!emit_bytes(&block->code, extend, sizeof(extend)) ||
                    !emit_x86_store_eax(&block->code, destination_offset)) return false;
            }
            continue;
        }
        if (instruction.operation == JIT_MOVS_IMMEDIATE) {
            if (!emit_store_reg(&block->code,
                                registers_offset + instruction.destination * sizeof(uint32_t),
                                instruction.immediate) ||
                !emit_store_bool(&block->code, (uint32_t)offsetof(rp2040_cpu, zero), instruction.immediate == 0) ||
                !emit_store_bool(&block->code, (uint32_t)offsetof(rp2040_cpu, negative), false))
                return false;
        } else if (instruction.operation == JIT_LSL_IMMEDIATE ||
                   instruction.operation == JIT_LSR_IMMEDIATE ||
                   instruction.operation == JIT_ASR_IMMEDIATE) {
            uint32_t source_offset = registers_offset + instruction.right * sizeof(uint32_t);
            uint32_t destination_offset = registers_offset + instruction.destination * sizeof(uint32_t);
            unsigned shift = instruction.immediate;
            bool lsl = instruction.operation == JIT_LSL_IMMEDIATE;
            bool lsr = instruction.operation == JIT_LSR_IMMEDIATE;
            uint8_t load[] = { 0x8b, 0x87, (uint8_t)source_offset,
                               (uint8_t)(source_offset >> 8),
                               (uint8_t)(source_offset >> 16),
                               (uint8_t)(source_offset >> 24) };
            if (!emit_bytes(&block->code, load, sizeof(load))) return false;
            if (lsl && shift == 0) {
                /* LSL #0 preserves carry. */
            } else if (shift == 0) {
                const uint8_t test_sign[] = { 0x0f, 0xba, 0xe0, 0x1f };
                if (!emit_bytes(&block->code, test_sign, sizeof(test_sign)) ||
                    !emit_x86_setcc(&block->code, 0x92, (uint32_t)offsetof(rp2040_cpu, carry)))
                    return false;
                if (lsr) {
                    const uint8_t zero[] = { 0x31, 0xc0 };
                    if (!emit_bytes(&block->code, zero, sizeof(zero))) return false;
                } else {
                    const uint8_t arithmetic_shift[] = { 0xc1, 0xf8, 0x1f };
                    if (!emit_bytes(&block->code, arithmetic_shift, sizeof(arithmetic_shift)))
                        return false;
                }
            } else {
                uint8_t shift_bytes[] = {
                    0xc1, lsl ? 0xe0 : (lsr ? 0xe8 : 0xf8), (uint8_t)shift
                };
                if (!emit_bytes(&block->code, shift_bytes, sizeof(shift_bytes)) ||
                    !emit_x86_setcc(&block->code, 0x92, (uint32_t)offsetof(rp2040_cpu, carry)))
                    return false;
            }
            if (!emit_x86_store_eax(&block->code, destination_offset)) return false;
            {
                const uint8_t test_result[] = { 0x85, 0xc0 };
                if (!emit_bytes(&block->code, test_result, sizeof(test_result)) ||
                    !emit_x86_setcc(&block->code, 0x98, (uint32_t)offsetof(rp2040_cpu, negative)) ||
                    !emit_x86_setcc(&block->code, 0x94, (uint32_t)offsetof(rp2040_cpu, zero)))
                    return false;
            }
        } else if (instruction.operation == JIT_NEG_REGISTER ||
                   instruction.operation == JIT_MVN_REGISTER) {
            uint32_t source_offset = registers_offset + instruction.right * sizeof(uint32_t);
            uint32_t destination_offset = registers_offset + instruction.destination * sizeof(uint32_t);
            uint8_t load[] = { 0x8b, 0x87, (uint8_t)source_offset, (uint8_t)(source_offset >> 8),
                               (uint8_t)(source_offset >> 16), (uint8_t)(source_offset >> 24) };
            const uint8_t arithmetic[] = { 0xf7, 0xd8 };
            const uint8_t invert[] = { 0xf7, 0xd0 };
            if (!emit_bytes(&block->code, load, sizeof(load)) ||
                !emit_bytes(&block->code, instruction.operation == JIT_NEG_REGISTER ? arithmetic : invert, 2) ||
                !emit_x86_store_eax(&block->code, destination_offset)) return false;
            if (instruction.operation == JIT_MVN_REGISTER) {
                const uint8_t test[] = { 0x85, 0xc0 };
                if (!emit_bytes(&block->code, test, sizeof(test)) ||
                    !emit_x86_setcc(&block->code, 0x98, (uint32_t)offsetof(rp2040_cpu, negative)) ||
                    !emit_x86_setcc(&block->code, 0x94, (uint32_t)offsetof(rp2040_cpu, zero))) return false;
            } else if (!emit_x86_setcc(&block->code, 0x98, (uint32_t)offsetof(rp2040_cpu, negative)) ||
                       !emit_x86_setcc(&block->code, 0x94, (uint32_t)offsetof(rp2040_cpu, zero)) ||
                       !emit_x86_setcc(&block->code, 0x93, (uint32_t)offsetof(rp2040_cpu, carry)) ||
                       !emit_x86_setcc(&block->code, 0x90, (uint32_t)offsetof(rp2040_cpu, overflow))) return false;
        } else if (instruction.operation == JIT_HIGH_MOV_REGISTER ||
                   instruction.operation == JIT_HIGH_ADD_REGISTER ||
                   instruction.operation == JIT_HIGH_COMPARE) {
            uint32_t destination_offset = registers_offset + instruction.destination * sizeof(uint32_t);
            uint32_t source_offset = registers_offset + instruction.right * sizeof(uint32_t);
            uint32_t load_offset = instruction.operation == JIT_HIGH_COMPARE ? destination_offset : source_offset;
            uint8_t load[] = { 0x8b, 0x87, (uint8_t)load_offset, (uint8_t)(load_offset >> 8),
                               (uint8_t)(load_offset >> 16), (uint8_t)(load_offset >> 24) };
            if (!emit_bytes(&block->code, load, sizeof(load))) return false;
            if (instruction.operation == JIT_HIGH_ADD_REGISTER ||
                instruction.operation == JIT_HIGH_COMPARE) {
                uint8_t add[] = { 0x03, 0x87, (uint8_t)destination_offset,
                                  (uint8_t)(destination_offset >> 8),
                                  (uint8_t)(destination_offset >> 16),
                                  (uint8_t)(destination_offset >> 24) };
                if (instruction.operation == JIT_HIGH_COMPARE) {
                    uint8_t compare[] = { 0x3b, 0x87, (uint8_t)source_offset,
                        (uint8_t)(source_offset >> 8), (uint8_t)(source_offset >> 16),
                        (uint8_t)(source_offset >> 24) };
                    if (!emit_bytes(&block->code, compare, sizeof(compare))) return false;
                } else if (!emit_bytes(&block->code, add, sizeof(add))) return false;
            }
            if (instruction.operation != JIT_HIGH_COMPARE && instruction.destination == REG_SP) {
                const uint8_t align_sp[] = { 0x25, 0xfc, 0xff, 0xff, 0xff };
                if (!emit_bytes(&block->code, align_sp, sizeof(align_sp))) return false;
            }
            if (instruction.operation == JIT_HIGH_COMPARE) {
                if (!emit_x86_setcc(&block->code, 0x98, (uint32_t)offsetof(rp2040_cpu, negative)) ||
                    !emit_x86_setcc(&block->code, 0x94, (uint32_t)offsetof(rp2040_cpu, zero)) ||
                    !emit_x86_setcc(&block->code, 0x93, (uint32_t)offsetof(rp2040_cpu, carry)) ||
                    !emit_x86_setcc(&block->code, 0x90, (uint32_t)offsetof(rp2040_cpu, overflow))) return false;
            } else if (!emit_x86_store_eax(&block->code, destination_offset)) return false;
        } else if (instruction.operation == JIT_ADC_REGISTER ||
                   instruction.operation == JIT_SBC_REGISTER) {
            uint32_t left_offset = registers_offset + instruction.destination * sizeof(uint32_t);
            uint32_t right_offset = registers_offset + instruction.right * sizeof(uint32_t);
            uint32_t carry_offset = (uint32_t)offsetof(rp2040_cpu, carry);
            uint8_t load[] = { 0x8b, 0x87, (uint8_t)left_offset, (uint8_t)(left_offset >> 8),
                               (uint8_t)(left_offset >> 16), (uint8_t)(left_offset >> 24) };
            uint8_t carry_in[] = { 0x0f, 0xba, 0xa7, (uint8_t)carry_offset,
                                   (uint8_t)(carry_offset >> 8), (uint8_t)(carry_offset >> 16),
                                   (uint8_t)(carry_offset >> 24), 0 };
            const uint8_t invert_carry[] = { 0xf5 };
            uint8_t arithmetic[] = { instruction.operation == JIT_ADC_REGISTER ? 0x13 : 0x1b,
                0x87, (uint8_t)right_offset, (uint8_t)(right_offset >> 8),
                (uint8_t)(right_offset >> 16), (uint8_t)(right_offset >> 24) };
            if (!emit_bytes(&block->code, load, sizeof(load)) ||
                !emit_bytes(&block->code, carry_in, sizeof(carry_in)) ||
                (instruction.operation == JIT_SBC_REGISTER &&
                 !emit_bytes(&block->code, invert_carry, sizeof(invert_carry))) ||
                !emit_bytes(&block->code, arithmetic, sizeof(arithmetic)) ||
                !emit_x86_store_eax(&block->code, left_offset) ||
                !emit_x86_setcc(&block->code, 0x98, (uint32_t)offsetof(rp2040_cpu, negative)) ||
                !emit_x86_setcc(&block->code, 0x94, (uint32_t)offsetof(rp2040_cpu, zero)) ||
                !emit_x86_setcc(&block->code, instruction.operation == JIT_ADC_REGISTER ? 0x92 : 0x93,
                                carry_offset) ||
                !emit_x86_setcc(&block->code, 0x90, (uint32_t)offsetof(rp2040_cpu, overflow))) return false;
        } else if (instruction.operation == JIT_MUL_REGISTER) {
            uint32_t source_offset = registers_offset + instruction.right * sizeof(uint32_t);
            uint32_t destination_offset = registers_offset + instruction.destination * sizeof(uint32_t);
            uint8_t load[] = { 0x8b, 0x87, (uint8_t)destination_offset,
                               (uint8_t)(destination_offset >> 8),
                               (uint8_t)(destination_offset >> 16),
                               (uint8_t)(destination_offset >> 24) };
            uint32_t right_offset = registers_offset + instruction.right * sizeof(uint32_t);
            uint8_t multiply[] = { 0x0f, 0xaf, 0x87, (uint8_t)right_offset,
                                   (uint8_t)(right_offset >> 8), (uint8_t)(right_offset >> 16),
                                   (uint8_t)(right_offset >> 24) };
            if (!emit_bytes(&block->code, load, sizeof(load)) ||
                !emit_bytes(&block->code, multiply, sizeof(multiply)) ||
                !emit_x86_store_eax(&block->code, destination_offset) ||
                !emit_x86_setcc(&block->code, 0x98, (uint32_t)offsetof(rp2040_cpu, negative)) ||
                !emit_x86_setcc(&block->code, 0x94, (uint32_t)offsetof(rp2040_cpu, zero))) return false;
        } else {
            uint32_t left_offset = registers_offset + instruction.left * sizeof(uint32_t);
            bool compare = instruction.operation == JIT_COMPARE_IMMEDIATE ||
                           instruction.operation == JIT_COMPARE_REGISTER;
            bool no_result = compare || instruction.operation == JIT_TEST_REGISTER ||
                             instruction.operation == JIT_CMN_REGISTER;
            bool logic = instruction.operation == JIT_AND_REGISTER ||
                         instruction.operation == JIT_EOR_REGISTER ||
                         instruction.operation == JIT_TEST_REGISTER ||
                         instruction.operation == JIT_OR_REGISTER ||
                         instruction.operation == JIT_BIC_REGISTER;
            bool subtract = compare || instruction.subtract;
            uint8_t load[] = { 0x8b, 0x87, (uint8_t)left_offset, (uint8_t)(left_offset >> 8),
                               (uint8_t)(left_offset >> 16), (uint8_t)(left_offset >> 24) };
            if (!emit_bytes(&block->code, load, sizeof(load))) return false;
            if (instruction.right_is_immediate) {
                uint32_t immediate = instruction.immediate;
                uint8_t arithmetic[] = {
                    compare ? 0x3d : (subtract ? 0x2d : 0x05),
                    (uint8_t)immediate, (uint8_t)(immediate >> 8),
                    (uint8_t)(immediate >> 16), (uint8_t)(immediate >> 24)
                };
                if (!emit_bytes(&block->code, arithmetic, sizeof(arithmetic))) return false;
            } else {
                uint32_t right_offset = registers_offset + instruction.right * sizeof(uint32_t);
                if (instruction.operation == JIT_BIC_REGISTER) {
                    uint8_t load_right[] = { 0x8b, 0x8f, (uint8_t)right_offset,
                        (uint8_t)(right_offset >> 8), (uint8_t)(right_offset >> 16),
                        (uint8_t)(right_offset >> 24) };
                    const uint8_t invert_right[] = { 0xf7, 0xd1 };
                    const uint8_t and_result[] = { 0x21, 0xc8 };
                    if (!emit_bytes(&block->code, load_right, sizeof(load_right)) ||
                        !emit_bytes(&block->code, invert_right, sizeof(invert_right)) ||
                        !emit_bytes(&block->code, and_result, sizeof(and_result))) return false;
                } else {
                    uint8_t arithmetic[] = {
                        logic ? ((instruction.operation == JIT_AND_REGISTER ||
                                  instruction.operation == JIT_TEST_REGISTER) ? 0x23 :
                                 instruction.operation == JIT_EOR_REGISTER ? 0x33 : 0x0b) :
                        (subtract ? 0x2b : 0x03), 0x87, (uint8_t)right_offset,
                        (uint8_t)(right_offset >> 8), (uint8_t)(right_offset >> 16),
                        (uint8_t)(right_offset >> 24)
                    };
                    if (!emit_bytes(&block->code, arithmetic, sizeof(arithmetic))) return false;
                }
            }
            if (instruction.write_result && !no_result &&
                !emit_x86_store_eax(&block->code,
                                    registers_offset + instruction.destination * sizeof(uint32_t)))
                return false;
            if (!emit_x86_setcc(&block->code, 0x98, (uint32_t)offsetof(rp2040_cpu, negative)) ||
                !emit_x86_setcc(&block->code, 0x94, (uint32_t)offsetof(rp2040_cpu, zero)) ||
                (!logic && (!emit_x86_setcc(&block->code, subtract ? 0x93 : 0x92,
                                (uint32_t)offsetof(rp2040_cpu, carry)) ||
                !emit_x86_setcc(&block->code, 0x90, (uint32_t)offsetof(rp2040_cpu, overflow)))))
                return false;
        }
    }
    {
        uint16_t last = block->opcodes[block->count - 1];
        uint32_t delta = block->count * 2u;
        if ((last & 0xf800u) == 0xe000u)
            delta = (uint32_t)((int32_t)delta + 2 +
                    (int32_t)((last & 0x3ffu) << 1) - (int32_t)((last & 0x400u) << 1));
        uint8_t add[] = { 0x81, 0x87, (uint8_t)pc_offset, (uint8_t)(pc_offset >> 8),
                          (uint8_t)(pc_offset >> 16), (uint8_t)(pc_offset >> 24),
                          (uint8_t)delta, (uint8_t)(delta >> 8),
                          (uint8_t)(delta >> 16), (uint8_t)(delta >> 24) };
        if (!emit_bytes(&block->code, add, sizeof(add))) return false;
    }
    {
        const uint8_t ret = 0xc3;
        if (!emit_bytes(&block->code, &ret, sizeof(ret))) return false;
    }
    return rp2040_jit_code_seal(&block->code);
}
#endif

bool rp2040_jit_host_supported(void)
{
#if defined(__aarch64__) || (defined(__x86_64__) && !defined(_WIN32)) || \
    (defined(__arm__) && defined(__ARM_ARCH) && __ARM_ARCH >= 7 && defined(__ARM_ARCH_ISA_ARM) && __ARM_ARCH_ISA_ARM && \
    defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__)
    return true;
#else
    return false;
#endif
}

rp2040_status rp2040_set_jit_enabled(rp2040 *chip, bool enabled)
{
    if (chip == NULL) return RP2040_INVALID_ARGUMENT;
    if (enabled && !rp2040_jit_host_supported()) return RP2040_UNSUPPORTED_BACKEND;
    chip->jit_enabled = enabled;
    return RP2040_OK;
}

void rp2040_jit_destroy(rp2040 *chip)
{
    if (chip == NULL) return;
#ifdef THUMBULATOR_JIT_PROFILE
    if (chip->jit_enabled) fprintf(stderr, "jit_profile hits=%llu compiles=%llu evictions=%llu translated=%llu fallbacks=%llu interpreted=%llu guard=%llu source=%llu short=%llu budget=%llu failure=%llu\n", profile_hits, profile_compiles, profile_evictions, profile_translated, profile_fallbacks, profile_interpreted, profile_guard, profile_source, profile_short, profile_budget, profile_failure);
    if (chip->jit_enabled) fprintf(stderr, "jit_profile_timing attempts=%llu jit_samples=%llu jit_ns=%llu fallback_samples=%llu fallback_ns=%llu compile_ns=%llu\n", profile_attempts, profile_jit_samples, profile_jit_ns, profile_fallback_samples, profile_fallback_ns, profile_compile_ns);
    if (chip->jit_enabled) fprintf(stderr, "jit_profile_lookup samples=%llu elapsed_ns=%llu\n", profile_lookup_samples, profile_lookup_ns);
    if (chip->jit_enabled) fprintf(stderr, "jit_profile_native samples=%llu instructions=%llu elapsed_ns=%llu\n", profile_native_samples, profile_native_instructions, profile_native_ns);
    if (chip->jit_enabled) fprintf(stderr, "jit_profile_exit nonbranch=%llu limit=%llu source=%llu miss=%llu transfer=%llu budget=%llu\n", profile_exit_nonbranch, profile_exit_limit, profile_exit_source, profile_exit_miss, profile_exit_transfer, profile_exit_budget);
    if (chip->jit_enabled) {
        for (unsigned rank = 0; rank < 12; ++rank) {
            unsigned best = 0;
            for (unsigned i = 1; i < 65536; ++i)
                if (profile_exit_transfer_opcodes[i] > profile_exit_transfer_opcodes[best]) best = i;
            if (!profile_exit_transfer_opcodes[best]) break;
            fprintf(stderr, "jit_profile_exit_opcode opcode=%04x count=%llu\n", best, profile_exit_transfer_opcodes[best]);
            profile_exit_transfer_opcodes[best] = 0;
        }
    }
    if (chip->jit_enabled) fprintf(stderr, "jit_profile_miss_regions sram=%llu xip=%llu bootrom=%llu peripheral=%llu other=%llu\n", profile_exit_miss_regions[0], profile_exit_miss_regions[1], profile_exit_miss_regions[2], profile_exit_miss_regions[3], profile_exit_miss_regions[4]);
    if (chip->jit_enabled) for (unsigned rank = 0; rank < 20; ++rank) { unsigned best = 0; for (unsigned i = 1; i < 65536; ++i) if (profile_exit_miss_opcodes[i] > profile_exit_miss_opcodes[best]) best = i; if (!profile_exit_miss_opcodes[best]) break; fprintf(stderr, "jit_profile_miss_opcode opcode=%04x count=%llu\n", best, profile_exit_miss_opcodes[best]); profile_exit_miss_opcodes[best] = 0; }
    if (chip->jit_enabled) for (unsigned rank = 0; rank < 12; ++rank) { unsigned best = 0; for (unsigned i = 1; i < 256; ++i) if (profile_memory_misses[i].count > profile_memory_misses[best].count) best = i; if (!profile_memory_misses[best].count) break; fprintf(stderr, "jit_profile_memory_miss opcode=%04x address=%08x count=%llu\n", profile_memory_misses[best].opcode, profile_memory_misses[best].address, profile_memory_misses[best].count); profile_memory_misses[best].count = 0; }
    if (chip->jit_enabled) {
        unsigned rank;
        for (rank = 0; rank < 20; ++rank) {
            unsigned i, best = 0;
            for (i = 1; i < 65536; ++i)
                if (profile_terminators[i] > profile_terminators[best]) best = i;
            if (profile_terminators[best] == 0) break;
            fprintf(stderr, "jit_profile_terminator opcode=%04x scans=%llu\n", best, profile_terminators[best]);
            profile_terminators[best] = 0;
        }
    }
    if (chip->jit_enabled) {
        fprintf(stderr, "jit_profile_cycle_exit_unfetchable count=%llu\n", profile_cycle_exit_unfetchable);
        for (unsigned rank = 0; rank < 20; ++rank) {
            unsigned best = 0;
            for (unsigned i = 1; i < 65536; ++i)
                if (profile_cycle_exits[i] > profile_cycle_exits[best]) best = i;
            if (!profile_cycle_exits[best]) break;
            fprintf(stderr, "jit_profile_cycle_exit opcode=%04x count=%llu\n", best, profile_cycle_exits[best]);
            profile_cycle_exits[best] = 0;
        }
    }
    if (chip->jit_enabled) {
        for (unsigned rank = 0; rank < 20; ++rank) {
            unsigned best = 0;
            for (unsigned i = 1; i < 65536; ++i)
                if (profile_cycle_transfers[i] > profile_cycle_transfers[best]) best = i;
            if (!profile_cycle_transfers[best]) break;
            fprintf(stderr, "jit_profile_cycle_transfer opcode=%04x count=%llu\n", best, profile_cycle_transfers[best]);
            profile_cycle_transfers[best] = 0;
        }
    }
    if (chip->jit_enabled) {
        for (unsigned rank = 0; rank < 20; ++rank) {
            unsigned best = 0;
            for (unsigned i = 1; i < 65536; ++i)
                if (profile_interpreted_opcodes[i] > profile_interpreted_opcodes[best]) best = i;
            if (!profile_interpreted_opcodes[best]) break;
            fprintf(stderr, "jit_profile_interpreted_opcode opcode=%04x count=%llu\n",
                    best, profile_interpreted_opcodes[best]);
            profile_interpreted_opcodes[best] = 0;
        }
    }
    if (chip->jit_enabled) {
        unsigned long long seen = 0;
        unsigned long long p50_target = (profile_block_chain_calls + 1) / 2;
        unsigned long long p90_target = (profile_block_chain_calls * 9 + 9) / 10;
        unsigned p50 = 0, p90 = 0;
        fprintf(stderr, "jit_profile_block_lengths");
        for (unsigned i = 1; i <= JIT_BLOCK_MAX; ++i)
            if (profile_block_lengths[i]) fprintf(stderr, " %u:%llu", i, profile_block_lengths[i]);
        fputc('\n', stderr);
        for (unsigned i = 0; i <= 256; ++i) {
            seen += profile_block_chain_lengths[i];
            if (!p50 && seen >= p50_target) p50 = i;
            if (!p90 && seen >= p90_target) p90 = i;
        }
        fprintf(stderr, "jit_profile_block_chains calls=%llu total_blocks=%llu p50=%u p90=%u max=%u histogram=",
                profile_block_chain_calls, profile_block_chain_total, p50, p90,
                profile_block_chain_max);
        bool first_chain_bucket = true;
        for (unsigned i = 0; i <= 256; ++i)
            if (profile_block_chain_lengths[i]) {
                fprintf(stderr, "%s%u:%llu", first_chain_bucket ? "" : ",", i,
                        profile_block_chain_lengths[i]);
                first_chain_bucket = false;
            }
        fputc('\n', stderr);
    }
    profile_exit_nonbranch = profile_exit_limit = profile_exit_source = 0;
    profile_exit_miss = profile_exit_transfer = profile_exit_budget = 0;
    memset(profile_exit_transfer_opcodes, 0, sizeof(profile_exit_transfer_opcodes));
    memset(profile_interpreted_opcodes, 0, sizeof(profile_interpreted_opcodes));
    memset(profile_block_lengths, 0, sizeof(profile_block_lengths));
    memset(profile_block_chain_lengths, 0, sizeof(profile_block_chain_lengths));
    memset(profile_exit_miss_opcodes, 0, sizeof(profile_exit_miss_opcodes));
    memset(profile_exit_miss_regions, 0, sizeof(profile_exit_miss_regions));
    memset(profile_memory_misses, 0, sizeof(profile_memory_misses));
    memset(profile_terminators, 0, sizeof(profile_terminators));
    memset(profile_cycle_exits, 0, sizeof(profile_cycle_exits));
    memset(profile_cycle_transfers, 0, sizeof(profile_cycle_transfers));
    profile_cycle_exit_unfetchable = 0;
    profile_hits = profile_compiles = profile_evictions = profile_translated = profile_fallbacks = profile_interpreted = 0;
    profile_guard = profile_source = profile_short = profile_budget = profile_failure = 0;
    profile_attempts = profile_jit_ns = profile_jit_samples = profile_fallback_ns = profile_fallback_samples = 0;
    profile_compile_ns = 0;
    profile_lookup_ns = profile_lookup_samples = 0;
    profile_native_ns = profile_native_samples = profile_native_instructions = 0;
    profile_block_chain_calls = profile_block_chain_total = 0;
    profile_block_chain_max = 0;
#endif
    rp2040_jit_cache_destroy(chip);
    chip->jit_enabled = false;
}

static void clear_block(rp2040_jit_block *block)
{
    rp2040_jit_code_destroy(&block->code);
    memset(block, 0, sizeof(*block));
}

void rp2040_jit_cache_invalidate(rp2040 *chip)
{
    if (chip == NULL || chip->jit_cache == NULL) return;
    struct rp2040_jit_cache *cache = chip->jit_cache;
    memset(cache->short_xip, 0, cache->set_count * 2 * sizeof(*cache->short_xip));
    memset(cache->recent, 0, cache->set_count);
    for (unsigned i = 0; i < cache->set_count * 2; ++i) clear_block(&cache->blocks[i]);
}

void rp2040_jit_cache_destroy(rp2040 *chip)
{
    if (chip == NULL || chip->jit_cache == NULL) return;
    rp2040_jit_cache_invalidate(chip);
    free(chip->jit_cache->short_xip);
    free(chip->jit_cache->recent);
    free(chip->jit_cache);
    chip->jit_cache = NULL;
}

static bool compile_block(rp2040_jit_block *block, uint32_t pc,
                          const uint16_t *opcodes, unsigned count)
{
    unsigned i;
    memset(block, 0, sizeof(*block));
    if (!rp2040_jit_code_create(&block->code, JIT_CODE_CAPACITY)) return false;
    block->guest_pc = pc;
    block->count = count;
    for (i = 0; i < count; ++i) block->opcodes[i] = opcodes[i];
#if defined(__aarch64__)
    if (!emit_aarch64(block)) goto failed;
#elif defined(__x86_64__) && !defined(_WIN32)
    if (!emit_x86_64(block)) goto failed;
#elif defined(__arm__) && defined(__ARM_ARCH) && __ARM_ARCH >= 7 && defined(__ARM_ARCH_ISA_ARM) && __ARM_ARCH_ISA_ARM && \
    defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    if (!emit_arm32(block)) goto failed;
#else
    goto failed;
#endif
    block->valid = true;
    return true;
failed:
    clear_block(block);
    return false;
}

rp2040_status rp2040_jit_step_batch(rp2040 *chip, size_t limit, size_t *steps,
                                    bool *handled)
{
    uint16_t first_opcode;
    if (chip == NULL || steps == NULL || handled == NULL) return RP2040_INVALID_ARGUMENT;
    *handled = false;
    if (!chip->jit_enabled || !rp2040_jit_host_supported() || limit == 0 ||
        chip->cpu.waiting_for_event || chip->cpu.waiting_for_interrupt ||
        (chip->cpu.interrupt_pending & chip->cpu.interrupt_enabled) != 0 ||
        rp2040_timer_active_irqs(chip) != 0 || chip->peripherals.gpio_irq_active[chip->active_core] ||
        rp2040_dma_active_irqs(chip, 0) != 0 || rp2040_dma_active_irqs(chip, 1) != 0 ||
        rp2040_core1_running(chip)) { PROFILE(guard); return RP2040_OK; }
    if (!rp2040_jit_fetch_opcode(chip, chip->cpu.registers[REG_PC], &first_opcode)) {
        PROFILE(source);
        return RP2040_OK;
    }
    if (rp2040_jit_candidate(first_opcode, limit))
        *handled = rp2040_jit_try_fetched(chip, first_opcode, limit, steps);
    return RP2040_OK;
}

/* Keep the last two blocks mapping to a set. A hit protects its way
 * from the next replacement without moving executable mappings. */
static rp2040_jit_block *lookup_block(struct rp2040_jit_cache *cache, uint32_t pc)
{
    unsigned set = (pc >> 1) & (cache->set_count - 1);
    rp2040_jit_block *ways = &cache->blocks[set * 2];
    unsigned way = cache->recent[set];
    if (!ways[way].valid || ways[way].guest_pc != pc) {
        way ^= 1u;
        if (!ways[way].valid || ways[way].guest_pc != pc) return NULL;
        cache->recent[set] = way;
    }
    return &ways[way];
}

/* SRAM can change through CPU stores or DMA. Validate every cached SRAM block
 * at lookup, including blocks reached while chaining a translated branch. */
static rp2040_jit_block *lookup_valid_block(rp2040 *chip, uint32_t pc)
{
    rp2040_jit_block *block = lookup_block(chip->jit_cache, pc);
    if (block != NULL && pc >= RP2040_SRAM_BASE &&
        pc - RP2040_SRAM_BASE < RP2040_SRAM_SIZE) {
        for (unsigned i = 0; i < block->count; ++i) {
            uint16_t current;
            if (!rp2040_jit_fetch_opcode(chip, pc + i * 2u, &current) ||
                current != block->opcodes[i]) {
                clear_block(block);
                return NULL;
            }
        }
    }
    return block;
}

static bool cycle_block_fits(const rp2040_jit_block *block, size_t limit)
{
    if (block->count + (is_branch(block->opcodes[block->count - 1]) ? 1u : 0u) > limit)
        return false;
    for (unsigned i = 0; i < block->count; ++i)
        if (!cycle_block_opcode(block->opcodes[i]) &&
            !(i + 1 == block->count && is_branch(block->opcodes[i]))) return false;
    return true;
}

static bool finish_target(rp2040 *chip, uint32_t target, uint16_t *last);

static bool cycle_transfer_opcode(uint16_t opcode)
{
    return (opcode & 0xf800u) == 0x4800u || (opcode & 0xf000u) == 0x5000u ||
           (opcode & 0xe000u) == 0x6000u || (opcode & 0xf000u) == 0x8000u ||
           (opcode & 0xf000u) == 0x9000u || rp2040_jit_multiple(opcode) ||
           rp2040_jit_control_transfer(opcode);
}

bool rp2040_jit_try_cycle_block(rp2040 *chip, size_t limit, size_t *cycles)
{
    struct rp2040_jit_cache *cache;
    rp2040_jit_block *block;
    uint16_t opcodes[JIT_BLOCK_MAX];
    uint32_t pc;
    unsigned count = 0, set;
    if (!chip || !cycles || limit < 3 || !chip->jit_enabled ||
        !rp2040_jit_host_supported() || chip->cpu.waiting_for_event ||
        chip->cpu.waiting_for_interrupt ||
        (chip->cpu.interrupt_pending & chip->cpu.interrupt_enabled) ||
        rp2040_timer_active_irqs(chip) || chip->peripherals.gpio_irq_active[chip->active_core] ||
        rp2040_dma_active_irqs(chip, 0) || rp2040_dma_active_irqs(chip, 1) ||
        rp2040_core1_running(chip)) return false;
    pc = chip->cpu.registers[REG_PC];
    if (pc & 1u) return false;
    cache = chip->jit_cache;
    if (!cache) {
        unsigned sets = cache_slots() / 2;
        if (!sets) return false;
        cache = calloc(1, sizeof(*cache) + sets * 2 * sizeof(cache->blocks[0]));
        if (!cache) return false;
        cache->short_xip = calloc(sets * 2, sizeof(*cache->short_xip));
        cache->recent = calloc(sets, sizeof(*cache->recent));
        if (!cache->short_xip || !cache->recent) {
            free(cache->short_xip); free(cache->recent); free(cache);
            return false;
        }
        cache->set_count = sets;
        chip->jit_cache = cache;
    }
    block = lookup_valid_block(chip, pc);
    if (block) {
        if (!cycle_block_fits(block, limit)) return false;
        PROFILE(hits);
    } else {
        while (count < limit && count < JIT_BLOCK_MAX) {
            uint16_t opcode;
            if (!rp2040_jit_fetch_opcode(chip, pc + count * 2u, &opcode) ||
                !is_translatable(opcode)) break;
            if (is_branch(opcode)) {
                if (count && count + 2 <= limit) opcodes[count++] = opcode;
                break;
            }
            if (!cycle_block_opcode(opcode)) break;
            opcodes[count++] = opcode;
        }
        if (count < 3) return false;
        set = (pc >> 1) & (cache->set_count - 1);
        cache->recent[set] ^= 1u;
        block = &cache->blocks[set * 2 + cache->recent[set]];
        if (block->valid) PROFILE(evictions);
        clear_block(block);
        if (!compile_block(block, pc, opcodes, count)) {
            PROFILE(failure);
            return false;
        }
        PROFILE(compiles);
#ifdef THUMBULATOR_JIT_PROFILE
        profile_block_length(block->count);
#endif
    }
    size_t consumed = 0;
    uint16_t last;
#ifdef THUMBULATOR_JIT_PROFILE
    unsigned chain_blocks = 0;
#endif
    for (;;) {
        ((rp2040_jit_function)block->code.address)(&chip->cpu);
        last = block->opcodes[block->count - 1];
        consumed += block->count;
        TRANSLATED(block->count);
#ifdef THUMBULATOR_JIT_PROFILE
        ++chain_blocks;
#endif
        if (is_branch(last)) {
            consumed += rp2040_instruction_cycles(last, &chip->cpu) - 1;
            finish_conditional_branch(&chip->cpu, last);
        } else if (consumed < limit) {
            uint16_t opcode;
            uint32_t target = chip->cpu.registers[REG_PC];
            if (!rp2040_jit_fetch_opcode(chip, target, &opcode) ||
                !cycle_transfer_opcode(opcode) || !rp2040_budget_opcode(chip, opcode)) break;
            unsigned cost = rp2040_instruction_cycles(opcode, &chip->cpu);
            if (cost > limit - consumed || !finish_target(chip, target, &last)) break;
            consumed += cost;
            TRANSLATED(1);
#ifdef THUMBULATOR_JIT_PROFILE
            ++profile_cycle_transfers[opcode];
#endif
        } else break;
        if (consumed == limit) break;
        block = lookup_valid_block(chip, chip->cpu.registers[REG_PC]);
        if (!block || !cycle_block_fits(block, limit - consumed)) break;
        PROFILE(hits);
    }
#ifdef THUMBULATOR_JIT_PROFILE
    profile_block_chain(chain_blocks);
    {
        uint16_t next;
        if (rp2040_jit_fetch_opcode(chip, chip->cpu.registers[REG_PC], &next))
            ++profile_cycle_exits[next];
        else ++profile_cycle_exit_unfetchable;
    }
#endif
    chip->fault_instruction = last;
    *cycles = consumed;
    return true;
}

/* Finish a transfer at the scheduler boundary only when its address
 * can be resolved without touching the bus or changing peripheral state. */
static bool finish_target(rp2040 *chip, uint32_t target, uint16_t *last)
{
    uint16_t opcode;
    if (!rp2040_jit_fetch_opcode(chip, target, &opcode)) return false;
    if (opcode == 0xf3efu) {
        uint16_t second;
        unsigned dest;
        uint32_t *regs = chip->cpu.registers;
        if (!rp2040_jit_fetch_opcode(chip, target + 2, &second)) return false;
        dest = (second >> 8) & 15u;
        if (((second & 0xf0ffu) != 0x8010u && (second & 0xf0ffu) != 0x8005u) ||
            dest == REG_SP || dest == REG_PC)
            return false;
        regs[dest] = (second & 0xffu) == 5u ? chip->cpu.active_exception :
                                                  (chip->cpu.primask ? 1u : 0u);
        regs[REG_PC] = target + 4;
        *last = opcode;
        return true;
    }
    if (opcode == 0xf3bfu) {
        uint16_t second;
        if (!rp2040_jit_fetch_opcode(chip, target + 2, &second) ||
            (second != 0x8f4fu && second != 0x8f5fu && second != 0x8f6fu))
            return false;
        chip->cpu.registers[REG_PC] = target + 4;
        *last = opcode;
        return true;
    }
    if (rp2040_jit_multiple(opcode)) {
        if (!rp2040_jit_transfer_multiple(chip, target, opcode)) return false;
        *last = opcode;
        return true;
    }
    if (rp2040_jit_control_transfer(opcode)) {
        if (!finish_control_transfer(chip, target, opcode)) return false;
        *last = opcode;
        return true;
    }
    if (is_branch(opcode)) {
        chip->cpu.registers[REG_PC] = target + 2;
        if ((opcode & 0xf800u) == 0xe000u) {
            int32_t offset = (int32_t)((opcode & 0x3ffu) << 1) -
                             (int32_t)((opcode & 0x400u) << 1);
            chip->cpu.registers[REG_PC] = target + 4 + (uint32_t)offset;
        } else {
            finish_conditional_branch(&chip->cpu, opcode);
        }
        *last = opcode;
        return true;
    }
    uint32_t *regs = chip->cpu.registers;
    if ((opcode & 0xfc00u) == 0x4000u) { /* Low-register data processing */
        unsigned operation = (opcode >> 6) & 15u;
        unsigned destination = opcode & 7u;
        unsigned source = (opcode >> 3) & 7u;
        uint32_t left = regs[destination];
        uint32_t right = regs[source];
        uint32_t value = left;
        bool write_result = true;
        if (operation == 2 || operation == 3 || operation == 4 || operation == 7) {
            jit_apply_register_shift(&chip->cpu, opcode);
            value = regs[destination];
        } else {
            switch (operation) {
            case 0: value = left & right; break;
            case 1: value = left ^ right; break;
            case 5: {
                uint32_t carry = chip->cpu.carry ? 1u : 0u;
                uint64_t sum = (uint64_t)left + right + carry;
                value = (uint32_t)sum;
                chip->cpu.carry = (sum >> 32) != 0;
                chip->cpu.overflow = ((~(left ^ right) & (left ^ value)) >> 31) != 0;
                break;
            }
            case 6: {
                uint32_t borrow = chip->cpu.carry ? 0u : 1u;
                uint64_t subtrahend = (uint64_t)right + borrow;
                value = left - right - borrow;
                chip->cpu.carry = (uint64_t)left >= subtrahend;
                chip->cpu.overflow = (((left ^ right) & (left ^ value)) >> 31) != 0;
                break;
            }
            case 8:
                value = left & right;
                write_result = false;
                break;
            case 9:
                value = 0u - right;
                chip->cpu.carry = right == 0;
                chip->cpu.overflow = right == UINT32_C(0x80000000);
                break;
            case 10:
                value = left - right;
                write_result = false;
                chip->cpu.carry = left >= right;
                chip->cpu.overflow = (((left ^ right) & (left ^ value)) >> 31) != 0;
                break;
            case 11: {
                uint64_t sum = (uint64_t)left + right;
                value = (uint32_t)sum;
                write_result = false;
                chip->cpu.carry = (sum >> 32) != 0;
                chip->cpu.overflow = ((~(left ^ right) & (left ^ value)) >> 31) != 0;
                break;
            }
            case 12: value = left | right; break;
            case 13: value = (uint32_t)((uint64_t)left * right); break;
            case 14: value = left & ~right; break;
            default: value = ~right; break;
            }
            if (write_result) regs[destination] = value;
            chip->cpu.negative = (value >> 31) != 0;
            chip->cpu.zero = value == 0;
        }
        chip->cpu.registers[REG_PC] = target + 2;
        *last = opcode;
        return true;
    }
    if ((opcode & 0xf800u) == 0x2000u) { /* MOVS immediate */
        uint32_t value = opcode & 0xffu;
        regs[(opcode >> 8) & 7u] = value;
        chip->cpu.negative = false;
        chip->cpu.zero = value == 0;
        chip->cpu.registers[REG_PC] = target + 2;
        *last = opcode;
        return true;
    }
    if ((opcode & 0xf800u) == 0x3000u) { /* ADDS immediate */
        unsigned dest = (opcode >> 8) & 7u;
        uint32_t left = regs[dest];
        uint32_t right = opcode & 0xffu;
        uint32_t value = left + right;
        regs[dest] = value;
        chip->cpu.negative = (value >> 31) != 0;
        chip->cpu.zero = value == 0;
        chip->cpu.carry = (uint64_t)left + right > UINT32_MAX;
        chip->cpu.overflow = ((~(left ^ right) & (left ^ value)) >> 31) != 0;
        chip->cpu.registers[REG_PC] = target + 2;
        *last = opcode;
        return true;
    }
    if ((opcode & 0xf800u) == 0x0000u) { /* LSLS immediate */
        unsigned shift = (opcode >> 6) & 31u;
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        uint32_t value = regs[source];
        if (shift != 0) {
            chip->cpu.carry = ((value >> (32u - shift)) & 1u) != 0;
            value <<= shift;
        }
        regs[dest] = value;
        chip->cpu.negative = (value >> 31) != 0;
        chip->cpu.zero = value == 0;
        chip->cpu.registers[REG_PC] = target + 2;
        *last = opcode;
        return true;
    }
    if ((opcode & 0xf800u) == 0x0800u ||
        (opcode & 0xf800u) == 0x1000u) { /* LSRS/ASRS immediate */
        unsigned shift = (opcode >> 6) & 31u;
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        uint32_t value = regs[source];
        bool arithmetic = (opcode & 0xf800u) == 0x1000u;
        if (shift == 0) shift = 32;
        chip->cpu.carry = ((value >> (shift - 1)) & 1u) != 0;
        if (arithmetic) {
            uint32_t fill = (value & UINT32_C(0x80000000)) ? UINT32_MAX : 0;
            value = shift == 32 ? fill : (value >> shift) | (fill << (32u - shift));
        } else {
            value = shift == 32 ? 0 : value >> shift;
        }
        regs[dest] = value;
        chip->cpu.negative = (value >> 31) != 0;
        chip->cpu.zero = value == 0;
        chip->cpu.registers[REG_PC] = target + 2;
        *last = opcode;
        return true;
    }
    if ((opcode & 0xf800u) == 0x2800u ||
        (opcode & 0xf800u) == 0x3800u) { /* CMP/SUBS immediate */
        unsigned dest = (opcode >> 8) & 7u;
        uint32_t left = regs[dest];
        uint32_t right = opcode & 0xffu;
        uint32_t value = left - right;
        bool compare = (opcode & 0xf800u) == 0x2800u;
        if (!compare) regs[dest] = value;
        chip->cpu.negative = (value >> 31) != 0;
        chip->cpu.zero = value == 0;
        chip->cpu.carry = left >= right;
        chip->cpu.overflow = (((left ^ right) & (left ^ value)) >> 31) != 0;
        chip->cpu.registers[REG_PC] = target + 2;
        *last = opcode;
        return true;
    }
    if ((opcode & 0xf800u) == 0x1800u) { /* ADD/SUB register and imm3 */
        unsigned left = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        uint32_t right = (opcode & 0x0400u) ? ((opcode >> 6) & 7u) : regs[(opcode >> 6) & 7u];
        uint32_t value = (opcode & 0x0200u) ? regs[left] - right : regs[left] + right;
        regs[dest] = value;
        chip->cpu.negative = (value >> 31) != 0;
        chip->cpu.zero = value == 0;
        if (opcode & 0x0200u) {
            chip->cpu.carry = regs[left] >= right;
            chip->cpu.overflow = (((regs[left] ^ right) & (regs[left] ^ value)) >> 31) != 0;
        } else {
            chip->cpu.carry = (uint64_t)regs[left] + right > UINT32_MAX;
            chip->cpu.overflow = ((~(regs[left] ^ right) & (regs[left] ^ value)) >> 31) != 0;
        }
        chip->cpu.registers[REG_PC] = target + 2;
        *last = opcode;
        return true;
    }
    if ((opcode & 0xff00u) == 0x4600u) { /* high-register MOV */
        unsigned dest = (opcode & 7u) | ((opcode >> 4) & 8u);
        unsigned source = (opcode >> 3) & 15u;
        uint32_t value = source == REG_PC ? target + 4 : regs[source];
        if (dest == REG_PC) {
            regs[REG_PC] = value & ~UINT32_C(1);
        } else {
            regs[dest] = dest == REG_SP ? value & ~UINT32_C(3) : value;
            regs[REG_PC] = target + 2;
        }
        *last = opcode;
        return true;
    }
    unsigned reg = opcode & 7u;
    uint32_t address;
    unsigned width = 4;
    bool store = false;
    bool immediate = false;
    bool sign_extend = false;
    if ((opcode & 0xf800u) == 0x4800u) {
        address = ((target + 4) & ~UINT32_C(3)) + ((opcode & 255u) << 2);
        reg = (opcode >> 8) & 7u;
        if (address <= RP2040_BOOTROM_SIZE - 4) {
            regs[reg] = rp2040_read_le32(&chip->bootrom[address]);
            chip->cpu.registers[REG_PC] = target + 2;
            *last = opcode;
            return true;
        }
    } else if ((opcode & 0xf000u) == 0x9000u) {
        address = regs[REG_SP] + ((opcode & 255u) << 2);
        reg = (opcode >> 8) & 7u;
        store = (opcode & 0x0800u) == 0;
    } else if ((opcode & 0xf800u) == 0x6800u) {
        address = regs[(opcode >> 3) & 7u] + (((opcode >> 6) & 31u) << 2);
        immediate = true;
    } else if ((opcode & 0xf800u) == 0x6000u) {
        address = regs[(opcode >> 3) & 7u] + (((opcode >> 6) & 31u) << 2);
        immediate = true;
        store = true;
    } else if ((opcode & 0xfe00u) == 0x5800u) {
        address = regs[(opcode >> 3) & 7u] + regs[(opcode >> 6) & 7u];
    } else if ((opcode & 0xf000u) == 0x5000u) {
        unsigned operation = (opcode >> 9) & 7u;
        if (operation < 3) {
            store = true;
            width = operation == 0 ? 4 : operation == 1 ? 2 : 1;
        } else {
            width = operation == 3 || operation == 6 ? 1 : 2;
            sign_extend = operation == 3 || operation == 7;
        }
        address = regs[(opcode >> 3) & 7u] + regs[(opcode >> 6) & 7u];
    } else if ((opcode & 0xf800u) == 0x7000u) {
        address = regs[(opcode >> 3) & 7u] + ((opcode >> 6) & 31u);
        width = 1;
        store = true;
        immediate = true;
    } else if ((opcode & 0xf800u) == 0x7800u) {
        address = regs[(opcode >> 3) & 7u] + ((opcode >> 6) & 31u);
        width = 1;
        immediate = true;
    } else if ((opcode & 0xf800u) == 0x8800u) {
        address = regs[(opcode >> 3) & 7u] + (((opcode >> 6) & 31u) << 1);
        width = 2;
    } else if ((opcode & 0xf800u) == 0x8000u) {
        address = regs[(opcode >> 3) & 7u] + (((opcode >> 6) & 31u) << 1);
        width = 2;
        store = true;
    } else {
        return false;
    }
    if (!store && width == 4 && address == RP2040_SIO_BASE) {
        regs[reg] = chip->active_core;
        chip->cpu.registers[REG_PC] = target + 2;
        *last = opcode;
        return true;
    }
    if (!store && width == 4 && address == RP2040_SIO_BASE + 0x78) {
        const rp2040_divider_state *divider = &chip->peripherals.divider;
        regs[reg] = (divider->cycles_remaining == 0 ? 1u : 0u) |
                    (divider->dirty ? 2u : 0u);
        chip->cpu.registers[REG_PC] = target + 2;
        *last = opcode;
        return true;
    }
    uint32_t offset = address - RP2040_SRAM_BASE;
    if (offset <= RP2040_SRAM_SIZE - width) {
        if (!immediate && (offset & (width - 1u)) != 0) {
#ifdef THUMBULATOR_JIT_PROFILE
            profile_memory_miss(opcode, address);
#endif
            return false;
        }
        if (store) {
            if (width == 4) rp2040_write_le32(&chip->sram[offset], regs[reg]);
            else if (width == 2) {
                chip->sram[offset] = (uint8_t)regs[reg];
                chip->sram[offset + 1] = (uint8_t)(regs[reg] >> 8);
            } else chip->sram[offset] = (uint8_t)regs[reg];
        } else {
            uint32_t value = chip->sram[offset];
            if (width >= 2) value |= (uint32_t)chip->sram[offset + 1] << 8;
            if (width == 4)
                value |= ((uint32_t)chip->sram[offset + 2] << 16) |
                         ((uint32_t)chip->sram[offset + 3] << 24);
            if (sign_extend && width == 1 && (value & 0x80u)) value |= UINT32_C(0xffffff00);
            if (sign_extend && width == 2 && (value & 0x8000u)) value |= UINT32_C(0xffff0000);
            regs[reg] = value;
        }
    } else {
        offset = address - RP2040_XIP_BASE;
        if (store || offset > RP2040_FLASH_SIZE - width || !chip->flash.xip_read_ready ||
            chip->flash.image == NULL || (width > 1 && (address & (width - 1u)) != 0)) {
#ifdef THUMBULATOR_JIT_PROFILE
            profile_memory_miss(opcode, address);
#endif
            return false;
        }
        uint32_t value = chip->flash.image[offset];
        if (width >= 2) value |= (uint32_t)chip->flash.image[offset + 1] << 8;
        if (width == 4)
            value |= ((uint32_t)chip->flash.image[offset + 2] << 16) |
                     ((uint32_t)chip->flash.image[offset + 3] << 24);
        if (sign_extend && width == 1 && (value & 0x80u)) value |= UINT32_C(0xffffff00);
        if (sign_extend && width == 2 && (value & 0x8000u)) value |= UINT32_C(0xffff0000);
        regs[reg] = value;
    }
    chip->cpu.registers[REG_PC] = target + 2;
    *last = opcode;
    return true;
}

/* Calls and returns can continue through cached code while the board
 * guarantees an idle interval. SRAM still needs normal opcode validation. */
static void execute_blocks(rp2040 *chip, const rp2040_jit_block *block,
                           size_t limit, size_t *steps)
{
    size_t completed = block ? 0 : 1;
    uint16_t last = chip->fault_instruction;
#ifdef THUMBULATOR_JIT_PROFILE
    unsigned chain_blocks = 0;
#endif
    for (;;) {
        if (block) {
#ifdef THUMBULATOR_JIT_PROFILE
            ++chain_blocks;
#endif
            last = block->opcodes[block->count - 1];
#ifdef THUMBULATOR_JIT_PROFILE
            static unsigned long long native_calls;
            bool sample_native = (++native_calls & 1023u) == 0;
            unsigned long long native_start = sample_native ? jit_profile_now() : 0;
#endif
            ((rp2040_jit_function)block->code.address)(&chip->cpu);
#ifdef THUMBULATOR_JIT_PROFILE
            if (sample_native) {
                profile_native_ns += jit_profile_now() - native_start;
                profile_native_instructions += block->count;
                ++profile_native_samples;
            }
#endif
            completed += block->count;
            if (!is_branch(last)) { PROFILE(exit_nonbranch); break; }
            finish_conditional_branch(&chip->cpu, last);
        }
        if (completed == limit) { PROFILE(exit_limit); break; }
        uint32_t target = chip->cpu.registers[REG_PC];
        bool target_in_sram = target >= RP2040_SRAM_BASE &&
                              target - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 2;
        bool target_in_xip = target >= RP2040_XIP_BASE &&
                             target - RP2040_XIP_BASE <= RP2040_FLASH_SIZE - 2 &&
                             chip->flash.xip_read_ready && chip->flash.image != NULL;
        if (target >= RP2040_BOOTROM_SIZE && !target_in_sram && !target_in_xip) {
            PROFILE(exit_source);
            break;
        }
        block = lookup_valid_block(chip, target);
        if (block == NULL) {
            if (!finish_target(chip, target, &last)) {
                PROFILE(exit_miss);
#ifdef THUMBULATOR_JIT_PROFILE
                uint16_t opcode;
                if (rp2040_jit_fetch_opcode(chip, target, &opcode)) ++profile_exit_miss_opcodes[opcode];
                if (target >= RP2040_SRAM_BASE && target - RP2040_SRAM_BASE < RP2040_SRAM_SIZE) ++profile_exit_miss_regions[0];
                else if (target >= RP2040_XIP_BASE && target - RP2040_XIP_BASE < RP2040_FLASH_SIZE) ++profile_exit_miss_regions[1];
                else if (target < RP2040_BOOTROM_SIZE) ++profile_exit_miss_regions[2];
                else if (target >= UINT32_C(0x40000000) && target < UINT32_C(0x50000000)) ++profile_exit_miss_regions[3];
                else ++profile_exit_miss_regions[4];
#endif
                break;
            }
            ++completed;
            /* Validated PUSH, POP and word loads have no peripheral effects.
             * Continue after loads and validated SRAM stores within the budget. */
            if (!is_branch(last) && !rp2040_jit_control_transfer(last) &&
                last != 0xf3bfu && last != 0xf3efu &&
                (last & 0xf600u) != 0xb400u &&
                (last & 0xf800u) != 0x4800u && (last & 0xf800u) != 0x9800u &&
                (last & 0xf800u) != 0x6800u && (last & 0xfe00u) != 0x5800u &&
                (last & 0xf800u) != 0x6000u &&
                !((last & 0xf800u) == 0x9000u && (last & 0x0800u) == 0) &&
                !((last & 0xf000u) == 0xc000u) && (last & 0xf000u) != 0x5000u &&
                (last & 0xf800u) != 0x7800u && (last & 0xf800u) != 0x8800u &&
                (last & 0xf800u) != 0x7000u && (last & 0xf800u) != 0x8000u &&
                !((last & 0xf200u) == 0x5000u && ((last >> 9) & 7u) == 2u) &&
                (last & 0xf800u) != 0x0000u && (last & 0xf800u) != 0x1800u &&
                (last & 0xf800u) != 0x0800u && (last & 0xf800u) != 0x1000u &&
                (last & 0xfc00u) != 0x4000u &&
                (last & 0xff00u) != 0x4600u && (last & 0xf800u) != 0x2000u &&
                (last & 0xf800u) != 0x2800u && (last & 0xf800u) != 0x3000u &&
                (last & 0xf800u) != 0x3800u)
                {
                    PROFILE(exit_transfer);
#ifdef THUMBULATOR_JIT_PROFILE
                    ++profile_exit_transfer_opcodes[last];
#endif
                    break;
            }
            continue;
        }
        if (block->count > limit - completed) { PROFILE(exit_budget); break; }
        PROFILE(hits);
    }
#ifdef THUMBULATOR_JIT_PROFILE
    profile_block_chain(chain_blocks);
#endif
    chip->fault_instruction = last;
    TRANSLATED(completed);
    *steps = completed;
}

void rp2040_jit_continue_control(rp2040 *chip, size_t limit, size_t *steps)
{
    execute_blocks(chip, NULL, limit, steps);
}

bool rp2040_jit_try_block(rp2040 *chip, uint16_t first_opcode, size_t limit, size_t *steps)
{
    uint16_t opcodes[JIT_BLOCK_MAX];
    uint32_t pc = chip->cpu.registers[REG_PC];
    unsigned slot;
    unsigned count = 0;
    struct rp2040_jit_cache *cache = chip->jit_cache;
    rp2040_jit_block *block;

    if (cache == NULL) {
        unsigned sets = cache_slots() / 2;
        if (sets == 0) return false;
        cache = calloc(1, sizeof(*cache) + sets * 2 * sizeof(cache->blocks[0]));
        if (cache == NULL) return false;
        cache->short_xip = calloc(sets * 2, sizeof(*cache->short_xip));
        cache->recent = calloc(sets, sizeof(*cache->recent));
        if (cache->short_xip == NULL || cache->recent == NULL) {
            free(cache->short_xip);
            free(cache->recent);
            free(cache);
            return false;
        }
        cache->set_count = sets;
        chip->jit_cache = cache;
    }
    slot = (pc >> 1) & (cache->set_count * 2 - 1);
    if (cache->short_xip[slot] == pc && pc != 0) {
        PROFILE(short);
        return false;
    }
    {
#ifdef THUMBULATOR_JIT_PROFILE
        bool sample_lookup = profile_attempts != 0 && (profile_attempts & 1023u) == 0;
        unsigned long long lookup_start = sample_lookup ? jit_profile_now() : 0;
#endif
        rp2040_jit_block *candidate = lookup_valid_block(chip, pc);
        bool matches = candidate != NULL;
        bool fits = matches && candidate->count <= limit;
#ifdef THUMBULATOR_JIT_PROFILE
        if (sample_lookup) {
            profile_lookup_ns += jit_profile_now() - lookup_start;
            ++profile_lookup_samples;
        }
#endif
        if (fits) {
            PROFILE(hits);
            execute_blocks(chip, candidate, limit, steps);
            return true;
        }
        if (matches) {
            PROFILE(budget);
            /* Respect a shorter scheduler budget than the cached block. */
            return false;
        }
    }
    while (count < limit && count < JIT_BLOCK_MAX) {
        uint16_t opcode = first_opcode;
        if (count != 0 && !rp2040_jit_fetch_opcode(chip, pc + count * 2u, &opcode)) break;
        if ((count != 0 && !can_continue(opcode) && !is_branch(opcode)) || !is_translatable(opcode)) {
#ifdef THUMBULATOR_JIT_PROFILE
            if (count != 0) profile_terminator(opcode);
#endif
            break;
        }
        opcodes[count++] = opcode;
        if (!can_continue(opcode)) break;
    }
    if (count < 3 && (count == 0 || can_continue(opcodes[count - 1]))) {
        /* Flash writes invalidate these tags. A short budget alone is transient. */
        if (count < limit && pc >= RP2040_XIP_BASE && pc - RP2040_XIP_BASE < RP2040_FLASH_SIZE)
            cache->short_xip[slot] = pc;
        PROFILE(short);
        return false;
    }
    {
        unsigned set = slot & (cache->set_count - 1);
        cache->recent[set] ^= 1u;
        block = &cache->blocks[set * 2 + cache->recent[set]];
        if (block->valid) PROFILE(evictions);
        clear_block(block);
        {
            bool compiled;
#ifdef THUMBULATOR_JIT_PROFILE
            unsigned long long started = jit_profile_now();
#endif
            compiled = compile_block(block, pc, opcodes, count);
#ifdef THUMBULATOR_JIT_PROFILE
            profile_compile_ns += jit_profile_now() - started;
#endif
            if (!compiled) { PROFILE(failure); return false; }
        }
        PROFILE(compiles);
#ifdef THUMBULATOR_JIT_PROFILE
        profile_block_length(block->count);
#endif
    }
    execute_blocks(chip, block, limit, steps);
    return true;
}
