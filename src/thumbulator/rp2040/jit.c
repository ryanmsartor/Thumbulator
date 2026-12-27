// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "jit.h"
#include "jit_memory.h"
#include "rp2040_internal.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

enum { JIT_BLOCK_MAX = 32, JIT_CACHE_SIZE = 16, JIT_CODE_CAPACITY = 1024 };

typedef void (*rp2040_jit_function)(rp2040_cpu *cpu);

typedef struct {
    bool valid;
    uint32_t guest_pc;
    uint16_t opcodes[JIT_BLOCK_MAX];
    unsigned count;
    rp2040_jit_code code;
} rp2040_jit_block;

struct rp2040_jit_cache {
    unsigned next;
    rp2040_jit_block blocks[JIT_CACHE_SIZE];
};

static bool fetch_opcode(const rp2040 *chip, uint32_t pc, uint16_t *opcode)
{
    const uint8_t *bytes;
    if ((pc & 1u) != 0) return false;
    if (pc < RP2040_BOOTROM_SIZE) {
        if (pc > RP2040_BOOTROM_SIZE - 2) return false;
        bytes = &chip->bootrom[pc];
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

static bool source_available(const rp2040 *chip, uint32_t pc)
{
    return pc < RP2040_BOOTROM_SIZE ||
           (pc >= RP2040_XIP_BASE &&
            pc - RP2040_XIP_BASE <= RP2040_FLASH_SIZE - 2 &&
            chip->flash.xip_read_ready && chip->flash.image != NULL);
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
    /* CMP writes flags and BX changes control flow. ADD/MOV to PC branch. */
    return (*operation == 0 || *operation == 2) &&
           *destination != REG_PC && *source != REG_PC;
}

static bool is_translatable(uint16_t opcode)
{
    unsigned operation, destination, source;
    return is_mov_immediate(opcode) ||
           decode_high_register(opcode, &operation, &destination, &source) ||
           (opcode & 0xf800u) == 0xe000u;
}

static bool is_unconditional_branch(uint16_t opcode)
{
    return (opcode & 0xf800u) == 0xe000u;
}

static uint32_t unconditional_branch_target(uint32_t pc, uint16_t opcode)
{
    int32_t offset = opcode & 0x7ffu;
    if ((offset & 0x400) != 0) offset -= 0x800;
    return pc + 4u + (uint32_t)(offset * 2);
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
    const uint32_t pc_offset = registers_offset + REG_PC * sizeof(uint32_t);
    for (i = 0; i < block->count; ++i) {
        uint16_t opcode = block->opcodes[i];
        if (is_unconditional_branch(opcode)) {
            uint32_t target = unconditional_branch_target(block->guest_pc + i * 2u, opcode);
            uint32_t mov_low = UINT32_C(0x52800001) | ((target & 0xffffu) << 5);
            uint32_t mov_high = UINT32_C(0x72a00001) | (((target >> 16) & 0xffffu) << 5);
            uint32_t store_pc = UINT32_C(0xb9000001) | ((pc_offset / 4) << 10);
            if (!emit_word(&block->code, mov_low) || !emit_word(&block->code, mov_high) ||
                !emit_word(&block->code, store_pc)) return false;
        } else if (is_mov_immediate(opcode)) {
            unsigned reg = (opcode >> 8) & 7u;
            unsigned immediate = opcode & 0xffu;
            uint32_t reg_offset = registers_offset + reg * sizeof(uint32_t);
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
        } else {
            unsigned operation, destination, source;
            uint32_t destination_offset, source_offset;
            if (!decode_high_register(opcode, &operation, &destination, &source)) return false;
            destination_offset = registers_offset + destination * sizeof(uint32_t);
            source_offset = registers_offset + source * sizeof(uint32_t);
            if (!emit_word(&block->code, UINT32_C(0xb9400001) | ((source_offset / 4) << 10)))
                return false;
            if (operation == 0 &&
                (!emit_word(&block->code, UINT32_C(0xb9400002) | ((destination_offset / 4) << 10)) ||
                 !emit_word(&block->code, UINT32_C(0x0b010042)))) return false;
            if (!emit_word(&block->code, UINT32_C(0xb9000000) |
                           (operation == 0 ? 2u : 1u) |
                           ((destination_offset / 4) << 10))) return false;
        }
    }
    if (!is_unconditional_branch(block->opcodes[block->count - 1])) {
        if (!emit_word(&block->code, UINT32_C(0x52800001) | ((block->count * 2u) << 5)) ||
            !emit_word(&block->code, UINT32_C(0xb9400002) | ((pc_offset / 4) << 10)) ||
            !emit_word(&block->code, UINT32_C(0x0b010042)) ||
            !emit_word(&block->code, UINT32_C(0xb9000002) | ((pc_offset / 4) << 10)))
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

static bool emit_x86_64(rp2040_jit_block *block)
{
    unsigned i;
    const uint32_t registers_offset = (uint32_t)offsetof(rp2040_cpu, registers);
    const uint32_t pc_offset = registers_offset + REG_PC * sizeof(uint32_t);
    for (i = 0; i < block->count; ++i) {
        uint16_t opcode = block->opcodes[i];
        if (is_mov_immediate(opcode)) {
            unsigned reg = (opcode >> 8) & 7u;
            unsigned immediate = opcode & 0xffu;
            if (!emit_store_reg(&block->code,
                                registers_offset + reg * sizeof(uint32_t), immediate) ||
                !emit_store_bool(&block->code, (uint32_t)offsetof(rp2040_cpu, zero), immediate == 0) ||
                !emit_store_bool(&block->code, (uint32_t)offsetof(rp2040_cpu, negative), false))
                return false;
        } else if (is_unconditional_branch(opcode)) {
            uint32_t target = unconditional_branch_target(block->guest_pc + i * 2u, opcode);
            if (!emit_store_reg(&block->code, pc_offset, target)) return false;
        } else {
            unsigned operation, destination, source;
            uint32_t destination_offset, source_offset;
            uint8_t load[] = { 0x8b, 0x87, 0, 0, 0, 0 };
            uint8_t add[] = { 0x03, 0x87, 0, 0, 0, 0 };
            uint8_t store[] = { 0x89, 0x87, 0, 0, 0, 0 };
            if (!decode_high_register(opcode, &operation, &destination, &source)) return false;
            destination_offset = registers_offset + destination * sizeof(uint32_t);
            source_offset = registers_offset + source * sizeof(uint32_t);
            load[2] = (uint8_t)source_offset;
            load[3] = (uint8_t)(source_offset >> 8);
            load[4] = (uint8_t)(source_offset >> 16);
            load[5] = (uint8_t)(source_offset >> 24);
            if (!emit_bytes(&block->code, load, sizeof(load))) return false;
            if (operation == 0) {
                add[2] = (uint8_t)destination_offset;
                add[3] = (uint8_t)(destination_offset >> 8);
                add[4] = (uint8_t)(destination_offset >> 16);
                add[5] = (uint8_t)(destination_offset >> 24);
                if (!emit_bytes(&block->code, add, sizeof(add))) return false;
            }
            store[2] = (uint8_t)destination_offset;
            store[3] = (uint8_t)(destination_offset >> 8);
            store[4] = (uint8_t)(destination_offset >> 16);
            store[5] = (uint8_t)(destination_offset >> 24);
            if (!emit_bytes(&block->code, store, sizeof(store))) return false;
        }
    }
    if (!is_unconditional_branch(block->opcodes[block->count - 1])) {
        uint8_t add[] = { 0x81, 0x87, (uint8_t)pc_offset, (uint8_t)(pc_offset >> 8),
                          (uint8_t)(pc_offset >> 16), (uint8_t)(pc_offset >> 24),
                          (uint8_t)(block->count * 2u), 0, 0, 0 };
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
#if defined(__aarch64__) || (defined(__x86_64__) && !defined(_WIN32))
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
    unsigned i;
    if (chip == NULL || chip->jit_cache == NULL) return;
    for (i = 0; i < JIT_CACHE_SIZE; ++i) clear_block(&chip->jit_cache->blocks[i]);
    chip->jit_cache->next = 0;
}

void rp2040_jit_cache_destroy(rp2040 *chip)
{
    unsigned i;
    if (chip == NULL || chip->jit_cache == NULL) return;
    for (i = 0; i < JIT_CACHE_SIZE; ++i) clear_block(&chip->jit_cache->blocks[i]);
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
    uint16_t opcodes[JIT_BLOCK_MAX];
    rp2040_jit_block *block = NULL;
    struct rp2040_jit_cache *cache;
    uint32_t pc;
    unsigned count = 0, i;
    if (chip == NULL || steps == NULL || handled == NULL) return RP2040_INVALID_ARGUMENT;
    *handled = false;
    if (!chip->jit_enabled || !rp2040_jit_host_supported() || limit < 3 ||
        chip->cpu.waiting_for_event || chip->cpu.waiting_for_interrupt ||
        (chip->cpu.interrupt_pending & chip->cpu.interrupt_enabled) != 0 ||
        rp2040_timer_active_irqs(chip) != 0 || chip->peripherals.gpio_irq_active[chip->active_core] ||
        rp2040_dma_active_irqs(chip, 0) != 0 || rp2040_dma_active_irqs(chip, 1) != 0 ||
        rp2040_core1_running(chip)) return RP2040_OK;
    pc = chip->cpu.registers[REG_PC];
    if (!source_available(chip, pc)) return RP2040_OK;
    if (chip->jit_cache == NULL) {
        chip->jit_cache = calloc(1, sizeof(*chip->jit_cache));
        if (chip->jit_cache == NULL) return RP2040_OK;
    }
    cache = chip->jit_cache;
    for (i = 0; i < JIT_CACHE_SIZE; ++i) {
        rp2040_jit_block *candidate = &cache->blocks[i];
        if (candidate->valid && candidate->guest_pc == pc && candidate->count <= limit) {
            ((rp2040_jit_function)candidate->code.address)(&chip->cpu);
            chip->fault_instruction = candidate->opcodes[candidate->count - 1];
            *steps = candidate->count;
            *handled = true;
            return RP2040_OK;
        }
        if (candidate->valid && candidate->guest_pc == pc) {
            /* Respect a shorter scheduler budget than the cached block. */
            return RP2040_OK;
        }
    }
    while (count < limit && count < JIT_BLOCK_MAX) {
        uint16_t opcode;
        if (!fetch_opcode(chip, pc + count * 2u, &opcode) || !is_translatable(opcode)) break;
        opcodes[count++] = opcode;
        if (is_unconditional_branch(opcode)) break;
    }
    if (count < 3) return RP2040_OK;
    if (block == NULL) {
        block = &cache->blocks[cache->next++ % JIT_CACHE_SIZE];
        clear_block(block);
        if (!compile_block(block, pc, opcodes, count)) return RP2040_OK;
    }
    ((rp2040_jit_function)block->code.address)(&chip->cpu);
    chip->fault_instruction = opcodes[count - 1];
    *steps = count;
    *handled = true;
    return RP2040_OK;
}
