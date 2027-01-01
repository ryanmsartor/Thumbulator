// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"
#include "cpu_dispatch.h"
#ifdef THUMBULATOR_TIMED_CPU
#include "cpu_timing.h"
#endif
#ifdef THUMBULATOR_BUDGET_CPU
#include "cpu_budget.h"
#endif
#include "jit.h"

#include <string.h>
#if defined(THUMBULATOR_BUDGET_CPU) && defined(THUMBULATOR_BUDGET_PROFILE)
#include <stdio.h>
#include <stdlib.h>
static uint64_t budget_profile_opcodes[65536], budget_profile_cycles[32];
static void budget_profile_report(void)
{
    uint64_t families[32] = {0}, subfamilies[1024] = {0}, total = 0;
    for (unsigned i = 0; i < 65536; ++i) {
        families[i >> 11] += budget_profile_opcodes[i];
        subfamilies[i >> 6] += budget_profile_opcodes[i];
        total += budget_profile_opcodes[i];
    }
    fprintf(stderr, "budget_profile total=%llu\n", (unsigned long long)total);
    for (unsigned i = 0; i < 32; ++i)
        if (families[i]) fprintf(stderr, "budget_profile_family opcode=%04x count=%llu cycles=%llu\n",
            i << 11, (unsigned long long)families[i], (unsigned long long)budget_profile_cycles[i]);
    for (unsigned rank = 0; rank < 25; ++rank) {
        unsigned best = 0;
        for (unsigned i = 1; i < 1024; ++i)
            if (subfamilies[i] > subfamilies[best]) best = i;
        if (!subfamilies[best]) break;
        fprintf(stderr, "budget_profile_subfamily opcode=%04x count=%llu\n", best << 6,
                (unsigned long long)subfamilies[best]);
        subfamilies[best] = 0;
    }
    for (unsigned rank = 0; rank < 30; ++rank) {
        unsigned best = 0;
        for (unsigned i = 1; i < 65536; ++i)
            if (budget_profile_opcodes[i] > budget_profile_opcodes[best]) best = i;
        if (!budget_profile_opcodes[best]) break;
        fprintf(stderr, "budget_profile_opcode opcode=%04x count=%llu\n", best,
                (unsigned long long)budget_profile_opcodes[best]);
        budget_profile_opcodes[best] = 0;
    }
}
static void budget_profile_instruction(uint16_t opcode, unsigned cycles)
{
    static bool registered;
    if (!registered) { atexit(budget_profile_report); registered = true; }
    ++budget_profile_opcodes[opcode];
    budget_profile_cycles[opcode >> 11] += cycles;
}
#endif
#ifdef THUMBULATOR_JIT_PROFILE
#include <time.h>
static unsigned long long profile_now(void)
{
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return 0;
    return (unsigned long long)now.tv_sec * 1000000000ull + (unsigned long long)now.tv_nsec;
}
#endif

static void set_nz(rp2040_cpu *cpu, uint32_t value)
{
    cpu->negative = (value & UINT32_C(0x80000000)) != 0;
    cpu->zero = value == 0;
}

static uint32_t arithmetic_shift_right(rp2040_cpu *cpu, uint32_t value, unsigned shift)
{
    bool negative = (value >> 31) != 0;
    if (shift == 0) return value;
    if (shift >= 32) {
        cpu->carry = negative;
        return negative ? UINT32_MAX : 0;
    }
    cpu->carry = ((value >> (shift - 1u)) & 1u) != 0;
    return (value >> shift) | (negative ? UINT32_MAX << (32u - shift) : 0);
}

static uint32_t add_carry_flags(rp2040_cpu *cpu, uint32_t left, uint32_t right, unsigned carry)
{
    uint64_t sum = (uint64_t)left + right + carry;
    uint32_t result = (uint32_t)sum;
    set_nz(cpu, result);
    cpu->carry = (sum >> 32) != 0;
    cpu->overflow = ((~(left ^ right) & (left ^ result)) >> 31) != 0;
    return result;
}

static uint32_t add_flags(rp2040_cpu *cpu, uint32_t left, uint32_t right)
{
    return add_carry_flags(cpu, left, right, 0);
}

static uint32_t sub_borrow_flags(rp2040_cpu *cpu, uint32_t left, uint32_t right, unsigned borrow)
{
    uint32_t result = left - right - borrow;
    set_nz(cpu, result);
    cpu->carry = (uint64_t)left >= (uint64_t)right + borrow;
    cpu->overflow = (((left ^ right) & (left ^ result)) >> 31) != 0;
    return result;
}

static uint32_t sub_flags(rp2040_cpu *cpu, uint32_t left, uint32_t right)
{
    return sub_borrow_flags(cpu, left, right, 0);
}

static bool condition_passed(const rp2040_cpu *cpu, unsigned condition)
{
    switch (condition) {
    case 0: return cpu->zero;
    case 1: return !cpu->zero;
    case 2: return cpu->carry;
    case 3: return !cpu->carry;
    case 4: return cpu->negative;
    case 5: return !cpu->negative;
    case 6: return cpu->overflow;
    case 7: return !cpu->overflow;
    case 8: return cpu->carry && !cpu->zero;
    case 9: return !cpu->carry || cpu->zero;
    case 10: return cpu->negative == cpu->overflow;
    case 11: return cpu->negative != cpu->overflow;
    case 12: return !cpu->zero && cpu->negative == cpu->overflow;
    case 13: return cpu->zero || cpu->negative != cpu->overflow;
    default: return false;
    }
}

/* Only register operations and branches with no exception or peripheral
 * side effects can continue without returning to the board scheduler. */
static inline bool can_continue(uint16_t opcode)
{
    return opcode < 0x4400 || (opcode & 0xff00u) == 0x4600 ||
           (opcode >= 0xd000 && opcode < 0xde00) ||
           (opcode >= 0xe000 && opcode < 0xe800);
}

#ifdef THUMBULATOR_JIT_PROFILE
typedef struct {
    bool translated;
    bool sampled;
    unsigned long long started;
} batch_profile;

#endif

#ifdef THUMBULATOR_TIMED_CPU
static rp2040_status execute_batch(rp2040 *chip, size_t limit, size_t *steps,
                                    unsigned *timed_cycles
#ifdef THUMBULATOR_BUDGET_CPU
                                    , uint64_t *budget_cycles, unsigned *budget_stall
#endif
#ifdef THUMBULATOR_JIT_PROFILE
                                    , batch_profile *profile
#endif
                                    )
#elif defined(THUMBULATOR_JIT_PROFILE)
static rp2040_status execute_batch(rp2040 *chip, size_t limit, size_t *steps, batch_profile *profile)
#else
rp2040_status rp2040_step_batch(rp2040 *chip, size_t limit, size_t *steps)
#endif
{
    rp2040_cpu *cpu;
    rp2040_status status;
    uint32_t pc;
    uint32_t next_pc;
    uint32_t value;
    uint16_t opcode;
    unsigned reg;
    bool exception_taken;
    bool try_jit;
#ifdef THUMBULATOR_TIMED_CPU
    bool direct_fetch = true;
    *timed_cycles = 1;
#endif
    if (chip == NULL || steps == NULL || limit == 0) return RP2040_INVALID_ARGUMENT;
    *steps = 1;
    cpu = &chip->cpu;
    pc = cpu->registers[REG_PC];
    try_jit = chip->jit_enabled && !cpu->waiting_for_event && !cpu->waiting_for_interrupt;
#ifdef THUMBULATOR_BUDGET_CPU
    /* Existing JIT blocks do not yet report their cycle costs. */
    try_jit = false;
#endif
    if (rp2040_timer_active_irqs(chip) != 0) {
        rp2040_timer_update_irq(chip);
        try_jit = false;
    }
    if (chip->peripherals.gpio_irq_active[chip->active_core]) {
        rp2040_gpio_irq_repend(chip, chip->active_core);
        try_jit = false;
    }
    if ((rp2040_dma_active_irqs(chip, 0) | rp2040_dma_active_irqs(chip, 1)) != 0) {
        rp2040_dma_update_irq(chip);
        try_jit = false;
    }
    if (rp2040_core1_running(chip)) {
        rp2040_intercore_update_irq(chip);
        try_jit = false;
    }
    if (cpu->interrupt_pending & cpu->interrupt_enabled) try_jit = false;
    if (!cpu->primask &&
        (cpu->interrupt_pending & cpu->interrupt_enabled) != 0) {
        status = rp2040_service_interrupt(chip, &exception_taken);
        if (status != RP2040_OK || exception_taken) return status;
    }
    if (cpu->waiting_for_interrupt) {
        if ((cpu->interrupt_pending & cpu->interrupt_enabled) == 0) return RP2040_WAITING_EVENT;
        cpu->waiting_for_interrupt = false;
    }
    if (cpu->waiting_for_event) {
        if (!cpu->event_pending && (cpu->interrupt_pending & cpu->interrupt_enabled) == 0) {
            return RP2040_WAITING_EVENT;
        }
        cpu->event_pending = false;
        cpu->waiting_for_event = false;
    }
    if ((pc & 1u) != 0) {
        return rp2040_fault(chip, RP2040_UNALIGNED_ACCESS, pc);
    }
    if (pc < RP2040_BOOTROM_SIZE) {
        opcode = (uint16_t)((uint16_t)chip->bootrom[pc] |
                            ((uint16_t)chip->bootrom[pc + 1] << 8));
    } else if (pc >= RP2040_SRAM_BASE &&
               pc - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 2) {
        uint32_t offset = pc - RP2040_SRAM_BASE;
        opcode = (uint16_t)((uint16_t)chip->sram[offset] |
                            ((uint16_t)chip->sram[offset + 1] << 8));
    } else if (pc >= RP2040_XIP_BASE &&
               pc - RP2040_XIP_BASE <= RP2040_FLASH_SIZE - 2) {
        const uint8_t *bytes;
        if (chip->flash.xip_read_ready && chip->flash.image != NULL) {
            bytes = chip->flash.image + (pc - RP2040_XIP_BASE);
        } else {
            try_jit = false;
#ifdef THUMBULATOR_TIMED_CPU
            direct_fetch = false;
#endif
            status = rp2040_xip_read(chip, pc, 2, &bytes);
            if (status != RP2040_OK) return status;
        }
        opcode = (uint16_t)((uint16_t)bytes[0] |
                            ((uint16_t)bytes[1] << 8));
    } else {
        try_jit = false;
#ifdef THUMBULATOR_TIMED_CPU
        direct_fetch = false;
#endif
        status = rp2040_read16(chip, pc, &opcode);
        if (status != RP2040_OK) return status;
    }
#ifdef THUMBULATOR_TIMED_CPU
#ifdef THUMBULATOR_BUDGET_CPU
    {
        unsigned cost;
        if (!direct_fetch) return RP2040_OK;
        cost = rp2040_budget_instruction_cycles(chip, opcode);
        if (!cost) return RP2040_OK;
        *timed_cycles = cost;
        if (cost > limit - *budget_cycles) {
            *budget_stall = cost - (unsigned)(limit - *budget_cycles);
            *budget_cycles = limit;
        } else {
            *budget_cycles += cost;
        }
    }
#else
    if (direct_fetch) *timed_cycles = rp2040_instruction_cycles(opcode, cpu);
#endif
#endif
    if (try_jit && rp2040_jit_candidate(opcode, limit)) {
        bool handled = rp2040_jit_try_fetched(chip, opcode, limit, steps);
#ifdef THUMBULATOR_JIT_PROFILE
        profile->translated = handled;
        if (profile->sampled) {
            unsigned long long now = profile_now();
            rp2040_jit_profile_time(false, now - profile->started);
            profile->started = now;
        }
#endif
        if (handled) return RP2040_OK;
    }
dispatch_opcode:
    chip->fault_instruction = opcode;
#if defined(THUMBULATOR_BUDGET_CPU) && defined(THUMBULATOR_BUDGET_PROFILE)
    budget_profile_instruction(opcode, *timed_cycles);
#endif
#ifdef THUMBULATOR_JIT_PROFILE
    if (chip->jit_enabled) rp2040_jit_profile_interpreted_opcode(opcode);
#endif
    next_pc = pc + 2;
    reg = (opcode >> 8) & 7u;

#if defined(THUMBULATOR_DIRECT_THREADED) && (defined(__GNUC__) || defined(__clang__))
#define ENTRY(index, name) [index] = &&opcode_##name,
    static const void *const dispatch[32] = {
        THUMB_OPCODE_CLASSES(ENTRY)
    };
#undef ENTRY
    goto *dispatch[opcode >> 11];
#else
#define ENTRY(index, name) case index: goto opcode_##name;
    switch (opcode >> 11) {
        THUMB_OPCODE_CLASSES(ENTRY)
    }
#undef ENTRY
    goto opcode_unsupported;
#endif

opcode_mov_imm:
    {
        cpu->registers[reg] = opcode & 0xffu;
        set_nz(cpu, cpu->registers[reg]);
        goto advance;
    }

opcode_shift_left_imm:
    {
        unsigned shift = (opcode >> 6) & 31u;
        unsigned source = (opcode >> 3) & 7u;
        value = cpu->registers[source];
        if (shift != 0) {
            cpu->carry = ((value >> (32u - shift)) & 1u) != 0;
            value <<= shift;
        }
        cpu->registers[opcode & 7u] = value;
        set_nz(cpu, value);
        goto advance;
    }

opcode_shift_right_imm:
    {
        unsigned shift = (opcode >> 6) & 31u;
        unsigned source = (opcode >> 3) & 7u;
        value = cpu->registers[source];
        if (shift == 0) {
            cpu->carry = (value >> 31) != 0;
            value = 0;
        } else {
            cpu->carry = ((value >> (shift - 1u)) & 1u) != 0;
            value >>= shift;
        }
        cpu->registers[opcode & 7u] = value;
        set_nz(cpu, value);
        goto advance;
    }

opcode_arithmetic_shift_right_imm:
    {
        unsigned shift = (opcode >> 6) & 31u;
        unsigned source = (opcode >> 3) & 7u;
        value = arithmetic_shift_right(cpu, cpu->registers[source],
                                       shift == 0 ? 32 : shift);
        cpu->registers[opcode & 7u] = value;
        set_nz(cpu, value);
        goto advance;
    }

opcode_register_arithmetic:
    {
        unsigned left = (opcode >> 3) & 7u;
        unsigned right = (opcode >> 6) & 7u;
        switch ((opcode >> 9) & 3u) {
        case 0:
            cpu->registers[opcode & 7u] =
                add_flags(cpu, cpu->registers[left], cpu->registers[right]);
            break;
        case 1:
            cpu->registers[opcode & 7u] =
                sub_flags(cpu, cpu->registers[left], cpu->registers[right]);
            break;
        case 2:
            cpu->registers[opcode & 7u] =
                add_flags(cpu, cpu->registers[left], right);
            break;
        default:
            cpu->registers[opcode & 7u] =
                sub_flags(cpu, cpu->registers[left], right);
            break;
        }
        goto advance;
    }

opcode_cmp_imm:
    {
        unsigned left = reg;
        (void)sub_flags(cpu, cpu->registers[left], opcode & 0xffu);
        goto advance;
    }

opcode_add_imm:
    {
        unsigned left = reg;
        cpu->registers[left] = add_flags(cpu, cpu->registers[left], opcode & 0xffu);
        goto advance;
    }

opcode_sub_imm:
    {
        unsigned left = reg;
        cpu->registers[left] = sub_flags(cpu, cpu->registers[left], opcode & 0xffu);
        goto advance;
    }

opcode_ldr_literal:
    {
        uint32_t address = ((pc + 4) & ~UINT32_C(3)) + ((opcode & 0xffu) << 2);
        status = rp2040_load32(chip, address, &value);
        if (status != RP2040_OK) return status;
        cpu->registers[reg] = value;
        goto advance;
    }

/* Immediate word transfers historically allow unaligned SRAM accesses.
 * Preserve that behavior while other addressing modes check alignment. */
opcode_str_imm:
    {
        unsigned base = (opcode >> 3) & 7u;
        uint32_t address = cpu->registers[base] + (((opcode >> 6) & 31u) << 2);
        value = cpu->registers[opcode & 7u];
        if (address - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 4) {
            uint32_t offset = address - RP2040_SRAM_BASE;
            rp2040_write_le32(&chip->sram[offset], value);
        } else {
            status = rp2040_write32_mapped(chip, address, value);
            if (status != RP2040_OK) return status;
        }
        goto advance;
    }

opcode_ldr_imm:
    {
        unsigned base = (opcode >> 3) & 7u;
        uint32_t address = cpu->registers[base] + (((opcode >> 6) & 31u) << 2);
        if (address - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 4) {
            uint32_t offset = address - RP2040_SRAM_BASE;
            cpu->registers[opcode & 7u] = rp2040_read_le32(&chip->sram[offset]);
        } else {
            status = rp2040_load32(chip, address, &value);
            if (status != RP2040_OK) return status;
            cpu->registers[opcode & 7u] = value;
        }
        goto advance;
    }

opcode_unconditional_branch:
    {
        int32_t offset = (int32_t)((opcode & 0x3ffu) << 1) -
                         (int32_t)((opcode & 0x400u) << 1);
        next_pc = pc + 4 + (uint32_t)offset;
        goto advance;
    }

opcode_data_processing:
    if (opcode & 0x0400u) goto opcode_high_register;
    {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        value = cpu->registers[dest];
        switch ((opcode >> 6) & 15u) {
        case 0:
            cpu->registers[dest] = value & cpu->registers[source];
            set_nz(cpu, cpu->registers[dest]);
            break;
        case 1:
            cpu->registers[dest] = value ^ cpu->registers[source];
            set_nz(cpu, cpu->registers[dest]);
            break;
        case 2: {
            unsigned shift = cpu->registers[source] & 0xffu;
            if (shift != 0) {
                cpu->carry = shift <= 32 && ((value >> (32u - shift)) & 1u) != 0;
                value = shift < 32 ? value << shift : 0;
            }
            cpu->registers[dest] = value;
            set_nz(cpu, value);
            break;
        }
        case 3: {
            unsigned shift = cpu->registers[source] & 0xffu;
            if (shift != 0) {
                cpu->carry = shift <= 32 && ((value >> (shift - 1u)) & 1u) != 0;
                value = shift < 32 ? value >> shift : 0;
            }
            cpu->registers[dest] = value;
            set_nz(cpu, value);
            break;
        }
        case 4:
            value = arithmetic_shift_right(cpu, value, cpu->registers[source] & 0xffu);
            cpu->registers[dest] = value;
            set_nz(cpu, value);
            break;
        case 5:
            cpu->registers[dest] = add_carry_flags(
                cpu, value, cpu->registers[source], cpu->carry ? 1u : 0u);
            break;
        case 6:
            cpu->registers[dest] = sub_borrow_flags(
                cpu, value, cpu->registers[source], cpu->carry ? 0u : 1u);
            break;
        case 7: {
            unsigned amount = cpu->registers[source] & 0xffu;
            unsigned rotation = amount & 31u;
            if (amount != 0) {
                if (rotation != 0)
                    value = (value >> rotation) | (value << (32u - rotation));
                cpu->carry = (value >> 31) != 0;
            }
            cpu->registers[dest] = value;
            set_nz(cpu, value);
            break;
        }
        case 8:
            set_nz(cpu, value & cpu->registers[source]);
            break;
        case 9:
            cpu->registers[dest] = sub_flags(cpu, 0, cpu->registers[source]);
            break;
        case 10:
            (void)sub_flags(cpu, value, cpu->registers[source]);
            break;
        case 11:
            (void)add_flags(cpu, value, cpu->registers[source]);
            break;
        case 12:
            cpu->registers[dest] |= cpu->registers[source];
            set_nz(cpu, cpu->registers[dest]);
            break;
        case 13:
            cpu->registers[dest] =
                (uint32_t)((uint64_t)value * cpu->registers[source]);
            set_nz(cpu, cpu->registers[dest]);
            break;
        case 14:
            cpu->registers[dest] &= ~cpu->registers[source];
            set_nz(cpu, cpu->registers[dest]);
            break;
        default:
            cpu->registers[dest] = ~cpu->registers[source];
            set_nz(cpu, cpu->registers[dest]);
            break;
        }
        goto advance;
    }

opcode_register_memory:
    {
        unsigned operation = (opcode >> 9) & 7u;
        unsigned base = (opcode >> 3) & 7u;
        unsigned offset = (opcode >> 6) & 7u;
        uint32_t address = cpu->registers[base] + cpu->registers[offset];
        switch (operation) {
        case 0:
            status = rp2040_store32(chip, address, cpu->registers[opcode & 7u]);
            break;
        case 1:
            status = rp2040_write16(chip, address, (uint16_t)cpu->registers[opcode & 7u]);
            break;
        case 2:
            status = rp2040_write8(chip, address, (uint8_t)cpu->registers[opcode & 7u]);
            break;
        case 3: {
            uint8_t byte;
            status = rp2040_read8(chip, address, &byte);
            if (status == RP2040_OK) {
                value = byte | ((byte & 0x80u) ? UINT32_C(0xffffff00) : 0);
                cpu->registers[opcode & 7u] = value;
            }
            break;
        }
        case 4:
            status = rp2040_load32(chip, address, &value);
            if (status == RP2040_OK) cpu->registers[opcode & 7u] = value;
            break;
        case 5: {
            uint16_t halfword;
            status = rp2040_read16(chip, address, &halfword);
            if (status == RP2040_OK) cpu->registers[opcode & 7u] = halfword;
            break;
        }
        case 6: {
            uint8_t byte;
            status = rp2040_read8(chip, address, &byte);
            if (status == RP2040_OK) cpu->registers[opcode & 7u] = byte;
            break;
        }
        default: {
            uint16_t halfword;
            status = rp2040_read16(chip, address, &halfword);
            if (status == RP2040_OK)
                cpu->registers[opcode & 7u] =
                    halfword | ((halfword & 0x8000u) ? UINT32_C(0xffff0000) : 0);
            break;
        }
        }
        if (status != RP2040_OK) return status;
        goto advance;
    }

opcode_halfword_store:
    {
        unsigned base = (opcode >> 3) & 7u;
        uint32_t address = cpu->registers[base] + (((opcode >> 6) & 31u) << 1);
        status = rp2040_write16(chip, address, (uint16_t)cpu->registers[opcode & 7u]);
        if (status != RP2040_OK) return status;
        goto advance;
    }

opcode_halfword_load:
    {
        unsigned base = (opcode >> 3) & 7u;
        uint32_t address = cpu->registers[base] + (((opcode >> 6) & 31u) << 1);
        uint16_t halfword;
        status = rp2040_read16(chip, address, &halfword);
        if (status != RP2040_OK) return status;
        cpu->registers[opcode & 7u] = halfword;
        goto advance;
    }

opcode_sp_store:
    {
        uint32_t address = cpu->registers[REG_SP] + ((opcode & 0xffu) << 2);
        status = rp2040_store32(chip, address, cpu->registers[reg]);
        if (status != RP2040_OK) return status;
        goto advance;
    }

opcode_sp_load:
    {
        uint32_t address = cpu->registers[REG_SP] + ((opcode & 0xffu) << 2);
        status = rp2040_load32(chip, address, &value);
        if (status != RP2040_OK) return status;
        cpu->registers[reg] = value;
        goto advance;
    }

opcode_byte_store:
    {
        unsigned base = (opcode >> 3) & 7u;
        uint32_t address = cpu->registers[base] + ((opcode >> 6) & 31u);
        status = rp2040_write8(chip, address, (uint8_t)cpu->registers[opcode & 7u]);
        if (status != RP2040_OK) return status;
    }
    goto advance;

opcode_byte_load:
    {
        unsigned base = (opcode >> 3) & 7u;
        uint32_t address = cpu->registers[base] + ((opcode >> 6) & 31u);
        uint8_t byte;
        status = rp2040_read8(chip, address, &byte);
        if (status != RP2040_OK) return status;
        cpu->registers[opcode & 7u] = byte;
    }
    goto advance;

opcode_pc_address:
    {
        cpu->registers[reg] = ((pc + 4) & ~UINT32_C(3)) + ((opcode & 0xffu) << 2);
    }
    goto advance;

opcode_sp_address:
    {
        cpu->registers[reg] = cpu->registers[REG_SP] + ((opcode & 0xffu) << 2);
    }
    goto advance;

opcode_store_multiple:
    {
        unsigned registers = opcode & 0xffu;
        uint32_t address = cpu->registers[reg];
        unsigned i;
        if (registers == 0 || (registers & (1u << reg)) != 0) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
        }
        for (i = 0; registers >> i != 0; ++i) {
            if ((registers & (1u << i)) != 0) {
                status = rp2040_store32(chip, address, cpu->registers[i]);
                if (status != RP2040_OK) return status;
                address += 4;
            }
        }
        cpu->registers[reg] = address;
    }
    goto advance;

opcode_load_multiple:
    {
        unsigned registers = opcode & 0xffu;
        uint32_t address = cpu->registers[reg];
        unsigned i;
        if (registers == 0) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
        }
        for (i = 0; registers >> i != 0; ++i) {
            if ((registers & (1u << i)) != 0) {
                status = rp2040_load32(chip, address, &value);
                if (status != RP2040_OK) return status;
                cpu->registers[i] = value;
                address += 4;
            }
        }
        if ((registers & (1u << reg)) == 0) {
            cpu->registers[reg] = address;
        }
    }
    goto advance;

opcode_high_register:
    if ((opcode & 0xff00u) == 0x4400u) {
        unsigned dest = (opcode & 7u) | ((opcode >> 4) & 8u);
        unsigned source = (opcode >> 3) & 15u;
        uint32_t left = dest == REG_PC ? pc + 4 : cpu->registers[dest];
        uint32_t right = source == REG_PC ? pc + 4 : cpu->registers[source];
        value = left + right;
        if (dest == REG_PC) {
            next_pc = value & ~UINT32_C(1);
        } else {
            cpu->registers[dest] = dest == REG_SP ? value & ~UINT32_C(3) : value;
        }
    } else if ((opcode & 0xff00u) == 0x4500u) {
        unsigned left = (opcode & 7u) | ((opcode >> 4) & 8u);
        unsigned right = (opcode >> 3) & 15u;
        if ((left < 8 && right < 8) || left == REG_PC || right == REG_PC) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
        }
        (void)sub_flags(cpu, cpu->registers[left], cpu->registers[right]);
    } else if ((opcode & 0xff00u) == 0x4600u) {
        unsigned dest = (opcode & 7u) | ((opcode >> 4) & 8u);
        unsigned source = (opcode >> 3) & 15u;
        value = source == REG_PC ? pc + 4 : cpu->registers[source];
        if (dest == REG_PC) {
            next_pc = value & ~UINT32_C(1);
        } else {
            cpu->registers[dest] = dest == REG_SP ? value & ~UINT32_C(3) : value;
        }
    } else if ((opcode & 0xff07u) == 0x4700u) {
        unsigned source = (opcode >> 3) & 15u;
        if (source == REG_PC) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
        }
        value = cpu->registers[source];
        if ((value == UINT32_C(0xfffffff9) || value == UINT32_C(0xfffffff1)) &&
            cpu->active_exception != 0 &&
            (opcode & 0x80u) == 0) {
            return rp2040_exception_return(chip, cpu->registers[REG_SP]);
        }
        if (value >= UINT32_C(0xfffffff0) && cpu->active_exception != 0) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_EXCEPTION, pc);
        }
        if ((value & 1u) == 0) {
            return rp2040_fault(chip, RP2040_INVALID_BRANCH_TARGET, value);
        }
        if ((opcode & 0x80u) != 0) {
            cpu->registers[REG_LR] = (pc + 2) | 1u;
        }
        next_pc = value & ~UINT32_C(1);
    } else {
        goto opcode_unsupported;
    }
    goto advance;

opcode_conditional_branch:
#ifdef THUMBULATOR_BUDGET_CPU
    if ((opcode & 0xfe00u) == 0xd000u) {
        bool taken = (opcode & 0x0100u) != 0 ? !cpu->zero : cpu->zero;
        if (taken) {
            int32_t offset = (int32_t)((opcode & 0x7fu) << 1) -
                             (int32_t)((opcode & 0x80u) << 1);
            next_pc = pc + 4 + (uint32_t)offset;
        }
        goto advance;
    }
#endif
    {
        unsigned condition = (opcode >> 8) & 15u;
        if (condition == 15) return rp2040_enter_exception(chip, 11u, next_pc);
        if (condition == 14) goto opcode_unsupported;
        if (condition_passed(cpu, condition)) {
            int32_t offset = (int32_t)((opcode & 0x7fu) << 1) -
                             (int32_t)((opcode & 0x80u) << 1);
            next_pc = pc + 4 + (uint32_t)offset;
        }
        goto advance;
    }

opcode_misc:
    if ((opcode & 0xff00u) == 0xb000u) {
        uint32_t offset = (opcode & 0x7fu) << 2;
        if ((opcode & 0x80u) != 0) {
            cpu->registers[REG_SP] -= offset;
        } else {
            cpu->registers[REG_SP] += offset;
        }
        goto advance;
    } else if ((opcode & 0xfe00u) == 0xb400u) {
        unsigned registers = opcode & 0xffu;
        unsigned include_lr = (opcode >> 8) & 1u;
        unsigned count = include_lr;
        unsigned i;
        uint32_t address;
        if (registers == 0 && !include_lr) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
        }
        for (unsigned remaining = registers; remaining != 0; remaining &= remaining - 1u) {
            ++count;
        }
        address = cpu->registers[REG_SP] - 4u * count;
        for (i = 0; registers >> i != 0; ++i) {
            if ((registers & (1u << i)) != 0) {
                status = rp2040_store32(chip, address, cpu->registers[i]);
                if (status != RP2040_OK) return status;
                address += 4;
            }
        }
        if (include_lr) {
            status = rp2040_store32(chip, address, cpu->registers[REG_LR]);
            if (status != RP2040_OK) return status;
        }
        cpu->registers[REG_SP] -= 4u * count;
    } else if ((opcode & 0xfe00u) == 0xbc00u) {
        unsigned registers = opcode & 0xffu;
        unsigned include_pc = (opcode >> 8) & 1u;
        unsigned i;
        uint32_t address = cpu->registers[REG_SP];
        if (registers == 0 && !include_pc) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
        }
        for (i = 0; registers >> i != 0; ++i) {
            if ((registers & (1u << i)) != 0) {
                status = rp2040_load32(chip, address, &value);
                if (status != RP2040_OK) return status;
                cpu->registers[i] = value;
                address += 4;
            }
        }
        if (include_pc) {
            status = rp2040_load32(chip, address, &value);
            if (status != RP2040_OK) return status;
            if ((value == UINT32_C(0xfffffff9) || value == UINT32_C(0xfffffff1)) &&
                cpu->active_exception != 0) {
                return rp2040_exception_return(chip, address + 4);
            }
            if (value >= UINT32_C(0xfffffff0) && cpu->active_exception != 0) {
                return rp2040_fault(chip, RP2040_UNSUPPORTED_EXCEPTION, pc);
            }
            if ((value & 1u) == 0) {
                return rp2040_fault(chip, RP2040_INVALID_BRANCH_TARGET, value);
            }
            next_pc = value & ~UINT32_C(1);
            address += 4;
        }
        cpu->registers[REG_SP] = address;
    } else if ((opcode & 0xffc0u) == 0xb200u) {
        unsigned source = (opcode >> 3) & 7u;
        value = cpu->registers[source] & 0xffffu;
        cpu->registers[opcode & 7u] = value | ((value & 0x8000u) ? UINT32_C(0xffff0000) : 0);
    } else if ((opcode & 0xffc0u) == 0xb240u) {
        unsigned source = (opcode >> 3) & 7u;
        value = cpu->registers[source] & 0xffu;
        cpu->registers[opcode & 7u] = value | ((value & 0x80u) ? UINT32_C(0xffffff00) : 0);
    } else if ((opcode & 0xffc0u) == 0xb280u) {
        unsigned source = (opcode >> 3) & 7u;
        cpu->registers[opcode & 7u] = cpu->registers[source] & 0xffffu;
    } else if ((opcode & 0xffc0u) == 0xb2c0u) {
        unsigned source = (opcode >> 3) & 7u;
        cpu->registers[opcode & 7u] = cpu->registers[source] & 0xffu;
    } else if ((opcode & 0xffc0u) == 0xba00u) {
        unsigned source = (opcode >> 3) & 7u;
        value = cpu->registers[source];
        cpu->registers[opcode & 7u] = ((value & UINT32_C(0x000000ff)) << 24) |
                                     ((value & UINT32_C(0x0000ff00)) << 8) |
                                     ((value & UINT32_C(0x00ff0000)) >> 8) |
                                     ((value & UINT32_C(0xff000000)) >> 24);
    } else if ((opcode & 0xffc0u) == 0xba40u) {
        unsigned source = (opcode >> 3) & 7u;
        uint32_t input = cpu->registers[source];
        cpu->registers[opcode & 7u] = ((input & 0x00ff00ffu) << 8) |
                                      ((input & 0xff00ff00u) >> 8);
    } else if ((opcode & 0xffc0u) == 0xbac0u) {
        unsigned source = (opcode >> 3) & 7u;
        uint32_t input = cpu->registers[source];
        uint32_t halfword = ((input & 0xffu) << 8) | ((input >> 8) & 0xffu);
        cpu->registers[opcode & 7u] = halfword | ((halfword & 0x8000u) ? 0xffff0000u : 0);
    } else if (opcode == 0xbf40u || opcode == 0xbf10u) {
        rp2040_send_event(chip);
    } else if (opcode == 0xbf20u) {
        if (!cpu->event_state_known) {
            return rp2040_fault(chip, RP2040_INPUT_UNAVAILABLE, pc);
        }
        if (cpu->event_pending) {
            cpu->event_pending = false;
        } else {
            cpu->waiting_for_event = true;
        }
    } else if (opcode == 0xbf30u && chip->multicore_enabled) {
        cpu->waiting_for_interrupt = true;
    } else if (opcode == 0xb662u || opcode == 0xb672u) {
        cpu->primask = opcode == 0xb672u;
    } else if (opcode == 0xbe1bu && pc == UINT32_C(0x23ac) &&
               chip->flash.writable_image != NULL &&
               memcmp(chip->bootrom + 0xb6, "RP\xad\x23", 4) == 0 &&
               memcmp(chip->bootrom + 0x23ac, "\x1b\xbe\x70\x47", 4) == 0) {
        status = rp2040_editor_flash_program(chip);
        if (status != RP2040_OK) return status;
    } else if (opcode != 0xbf00u) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
    }
    goto advance;

opcode_thumb32:
    if (opcode == 0xf3efu) {
        uint16_t second;
        unsigned dest;
        status = rp2040_read16(chip, pc + 2, &second);
        if (status != RP2040_OK) return status;
        dest = (second >> 8) & 15u;
        if (((second & 0xf0ffu) != 0x8010u && (second & 0xf0ffu) != 0x8005u) ||
            dest == REG_SP || dest == REG_PC) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
        }
        cpu->registers[dest] = (second & 0xffu) == 5u ? cpu->active_exception : (cpu->primask ? 1u : 0u);
        next_pc = pc + 4;
    } else if (opcode == 0xf3bfu) {
        uint16_t second;
        status = rp2040_read16(chip, pc + 2, &second);
        if (status != RP2040_OK) return status;
        if (second != 0x8f4fu && second != 0x8f5fu && second != 0x8f6fu) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
        }
        next_pc = pc + 4;
    } else if ((opcode & 0xfff0u) == 0xf380u) {
        uint16_t second;
        unsigned source = opcode & 15u;
        status = rp2040_read16(chip, pc + 2, &second);
        if (status != RP2040_OK) return status;
        if ((second != 0x8808u && second != 0x8810u) || source == REG_SP || source == REG_PC) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
        }
        if (second == 0x8808u) {
            cpu->registers[REG_SP] = cpu->registers[source] & ~UINT32_C(3);
        } else {
            cpu->primask = (cpu->registers[source] & 1u) != 0;
        }
        next_pc = pc + 4;
    } else {
        uint16_t second;
        status = rp2040_read16(chip, pc + 2, &second);
        if (status != RP2040_OK) return status;
        if ((second & 0xd000u) != 0xd000u) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
        }
        cpu->registers[REG_LR] = (pc + 4) | 1u;
        next_pc = rp2040_bl_target(pc, opcode, second);
    }
    goto advance;

opcode_unsupported:
    return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);

advance:
    cpu->registers[REG_PC] = next_pc;
#ifdef THUMBULATOR_BUDGET_CPU
    {
        const uint8_t *bytes;
        if (*budget_cycles >= limit || (next_pc & 1u)) return RP2040_OK;
        pc = next_pc;
        if (pc < RP2040_BOOTROM_SIZE - 1) bytes = &chip->bootrom[pc];
        else if (pc >= RP2040_SRAM_BASE && pc - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 2)
            bytes = &chip->sram[pc - RP2040_SRAM_BASE];
        else if (pc >= RP2040_XIP_BASE && pc - RP2040_XIP_BASE <= RP2040_FLASH_SIZE - 2 &&
                 chip->flash.xip_read_ready && chip->flash.image != NULL)
            bytes = &chip->flash.image[pc - RP2040_XIP_BASE];
        else return RP2040_OK;
        opcode = (uint16_t)(bytes[0] | (uint16_t)bytes[1] << 8);
        *timed_cycles = rp2040_budget_instruction_cycles(chip, opcode);
        if (!*timed_cycles) return RP2040_OK;
        if (*timed_cycles > limit - *budget_cycles) {
            *budget_stall = *timed_cycles - (unsigned)(limit - *budget_cycles);
            *budget_cycles = limit;
        } else *budget_cycles += *timed_cycles;
        ++*steps;
        goto dispatch_opcode;
    }
#endif
    if (*steps < limit && can_continue(opcode)) {
        const uint8_t *bytes;
        pc = next_pc;
        if (pc < RP2040_BOOTROM_SIZE)
            bytes = &chip->bootrom[pc];
        else if (pc - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 2)
            bytes = &chip->sram[pc - RP2040_SRAM_BASE];
        else if (chip->flash.xip_read_ready && pc - RP2040_XIP_BASE <= RP2040_FLASH_SIZE - 2)
            bytes = &chip->flash.image[pc - RP2040_XIP_BASE];
        else
            return RP2040_OK;
        opcode = (uint16_t)(bytes[0] | (bytes[1] << 8));
        if (can_continue(opcode)) {
            ++*steps;
            goto dispatch_opcode;
        }
    }
    return RP2040_OK;
}

#ifdef THUMBULATOR_TIMED_CPU
#ifndef THUMBULATOR_BUDGET_CPU
rp2040_status rp2040_step_timed(rp2040 *chip, unsigned *cycles)
{
    size_t steps;
    if (cycles == NULL) return RP2040_INVALID_ARGUMENT;
#ifdef THUMBULATOR_JIT_PROFILE
    bool enabled = chip != NULL && chip->jit_enabled;
    batch_profile profile = { 0 };
    profile.sampled = enabled && rp2040_jit_profile_sample();
    if (profile.sampled) profile.started = profile_now();
    rp2040_status status = execute_batch(chip, 1, &steps, cycles, &profile);
    if (enabled && !profile.translated) {
        if (profile.sampled) rp2040_jit_profile_time(true, profile_now() - profile.started);
        if (status == RP2040_OK) rp2040_jit_profile_fallback(steps);
    }
    return status;
#else
    return execute_batch(chip, 1, &steps, cycles);
#endif
}
#else
rp2040_status rp2040_step_budgeted(rp2040 *chip, size_t limit, uint64_t *cycles, unsigned *stall)
{
    size_t steps;
    unsigned cost;
    if (!cycles || !stall || !limit) return RP2040_INVALID_ARGUMENT;
    *cycles = 0;
    *stall = 0;
#ifdef THUMBULATOR_JIT_PROFILE
    batch_profile profile = { 0 };
    return execute_batch(chip, limit, &steps, &cost, cycles, stall, &profile);
#else
    return execute_batch(chip, limit, &steps, &cost, cycles, stall);
#endif
}
#endif
#else
#ifdef THUMBULATOR_JIT_PROFILE
rp2040_status rp2040_step_batch(rp2040 *chip, size_t limit, size_t *steps)
{
    bool enabled = chip != NULL && chip->jit_enabled;
    batch_profile profile = { 0 };
    profile.sampled = enabled && rp2040_jit_profile_sample();
    if (profile.sampled) profile.started = profile_now();
    rp2040_status status = execute_batch(chip, limit, steps, &profile);
    if (enabled && !profile.translated) {
        if (profile.sampled) rp2040_jit_profile_time(true, profile_now() - profile.started);
        if (status == RP2040_OK) rp2040_jit_profile_fallback(*steps);
    }
    return status;
}
#endif

rp2040_status rp2040_step(rp2040 *chip)
{
    size_t steps;
    return rp2040_step_batch(chip, 1, &steps);
}
#endif
