// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

#include <string.h>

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

rp2040_status rp2040_step(rp2040 *chip)
{
    rp2040_cpu *cpu;
    rp2040_status status;
    uint32_t pc;
    uint32_t next_pc;
    uint32_t value;
    uint16_t opcode;
    unsigned reg;
    bool exception_taken;

    if (chip == NULL) {
        return RP2040_INVALID_ARGUMENT;
    }
    cpu = &chip->cpu;
    pc = cpu->registers[REG_PC];
    if ((chip->peripherals.timer_interrupt_raw |
         chip->peripherals.timer_interrupt_enable |
         chip->peripherals.timer_interrupt_force) != 0)
        rp2040_timer_update_irq(chip);
    if (chip->peripherals.gpio_irq_active[chip->active_core])
        rp2040_gpio_irq_repend(chip, chip->active_core);
    if ((chip->peripherals.dma_interrupt_raw |
         chip->peripherals.dma_interrupt_enable[0] |
         chip->peripherals.dma_interrupt_enable[1] |
         chip->peripherals.dma_interrupt_force[0] |
         chip->peripherals.dma_interrupt_force[1]) != 0)
        rp2040_dma_update_irq(chip);
    if (rp2040_core1_running(chip))
        rp2040_intercore_update_irq(chip);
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
        status = rp2040_xip_read(chip, pc, 2, &bytes);
        if (status != RP2040_OK) return status;
        opcode = (uint16_t)((uint16_t)bytes[0] |
                            ((uint16_t)bytes[1] << 8));
    } else {
        status = rp2040_read16(chip, pc, &opcode);
        if (status != RP2040_OK) return status;
    }
    chip->fault_instruction = opcode;
    next_pc = pc + 2;
    reg = (opcode >> 8) & 7u;

#if defined(THUMBULATOR_DIRECT_THREADED) && (defined(__GNUC__) || defined(__clang__))
    {
        /* GCC/Clang labels let hot opcode classes bypass the reference decoder. */
        static const void *const fast_dispatch[32] = {
            &&opcode_fallback, &&opcode_fallback, &&opcode_fallback, &&opcode_fallback,
            &&opcode_mov_imm, &&opcode_cmp_imm, &&opcode_add_imm, &&opcode_sub_imm,
            &&opcode_fallback, &&opcode_ldr_literal, &&opcode_fallback, &&opcode_fallback,
            &&opcode_str_imm, &&opcode_ldr_imm, &&opcode_fallback, &&opcode_fallback,
            &&opcode_fallback, &&opcode_fallback, &&opcode_fallback, &&opcode_fallback,
            &&opcode_fallback, &&opcode_fallback, &&opcode_fallback, &&opcode_fallback,
            &&opcode_fallback, &&opcode_fallback, &&opcode_fallback, &&opcode_fallback,
            &&opcode_unconditional_branch, &&opcode_fallback, &&opcode_fallback, &&opcode_fallback
        };
        goto *fast_dispatch[opcode >> 11];
    }
#else
    goto opcode_fallback;
#endif

opcode_mov_imm:
    {
        cpu->registers[reg] = opcode & 0xffu;
        set_nz(cpu, cpu->registers[reg]);
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }
opcode_cmp_imm:
    {
        unsigned left = reg;
        (void)sub_flags(cpu, cpu->registers[left], opcode & 0xffu);
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }
opcode_add_imm:
    {
        unsigned left = reg;
        cpu->registers[left] = add_flags(cpu, cpu->registers[left], opcode & 0xffu);
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }
opcode_sub_imm:
    {
        unsigned left = reg;
        cpu->registers[left] = sub_flags(cpu, cpu->registers[left], opcode & 0xffu);
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }
opcode_ldr_literal:
    {
        uint32_t address = ((pc + 4) & ~UINT32_C(3)) + ((opcode & 0xffu) << 2);
        if (address < RP2040_BOOTROM_SIZE &&
            address <= RP2040_BOOTROM_SIZE - 4) {
            value = (uint32_t)chip->bootrom[address] |
                    ((uint32_t)chip->bootrom[address + 1] << 8) |
                    ((uint32_t)chip->bootrom[address + 2] << 16) |
                    ((uint32_t)chip->bootrom[address + 3] << 24);
        } else if (address >= RP2040_SRAM_BASE &&
                   address - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 4) {
            uint32_t offset = address - RP2040_SRAM_BASE;
            value = (uint32_t)chip->sram[offset] |
                    ((uint32_t)chip->sram[offset + 1] << 8) |
                    ((uint32_t)chip->sram[offset + 2] << 16) |
                    ((uint32_t)chip->sram[offset + 3] << 24);
        } else {
            status = rp2040_read32(chip, address, &value);
            if (status != RP2040_OK) return status;
        }
        cpu->registers[reg] = value;
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }
opcode_str_imm:
    {
        unsigned base = (opcode >> 3) & 7u;
        uint32_t address = cpu->registers[base] + (((opcode >> 6) & 31u) << 2);
        value = cpu->registers[opcode & 7u];
        if (address >= RP2040_SRAM_BASE &&
            address - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 4) {
            uint32_t offset = address - RP2040_SRAM_BASE;
            chip->sram[offset] = (uint8_t)value;
            chip->sram[offset + 1] = (uint8_t)(value >> 8);
            chip->sram[offset + 2] = (uint8_t)(value >> 16);
            chip->sram[offset + 3] = (uint8_t)(value >> 24);
        } else {
            status = rp2040_write32(chip, address, value);
            if (status != RP2040_OK) return status;
        }
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }
opcode_ldr_imm:
    {
        unsigned base = (opcode >> 3) & 7u;
        uint32_t address = cpu->registers[base] + (((opcode >> 6) & 31u) << 2);
        if (address >= RP2040_SRAM_BASE &&
            address - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 4) {
            uint32_t offset = address - RP2040_SRAM_BASE;
            cpu->registers[opcode & 7u] =
                (uint32_t)chip->sram[offset] |
                ((uint32_t)chip->sram[offset + 1] << 8) |
                ((uint32_t)chip->sram[offset + 2] << 16) |
                ((uint32_t)chip->sram[offset + 3] << 24);
        } else {
            status = rp2040_read32(chip, address, &value);
            if (status != RP2040_OK) return status;
            cpu->registers[opcode & 7u] = value;
        }
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }
opcode_unconditional_branch:
    {
        int32_t offset = (int32_t)((opcode & 0x3ffu) << 1) -
                         (int32_t)((opcode & 0x400u) << 1);
        cpu->registers[REG_PC] = pc + 4 + (uint32_t)offset;
        return RP2040_OK;
    }

opcode_fallback:
    if ((opcode & 0xfe00u) == 0x1800u) {
        unsigned left = (opcode >> 3) & 7u;
        unsigned right = (opcode >> 6) & 7u;
        cpu->registers[opcode & 7u] = add_flags(cpu, cpu->registers[left], cpu->registers[right]);
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }
    if ((opcode & 0xfe00u) == 0x1a00u) {
        unsigned left = (opcode >> 3) & 7u;
        unsigned right = (opcode >> 6) & 7u;
        cpu->registers[opcode & 7u] = sub_flags(cpu, cpu->registers[left], cpu->registers[right]);
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }

    if ((opcode & 0xffc0u) == 0x4300u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        cpu->registers[dest] |= cpu->registers[source];
        set_nz(cpu, cpu->registers[dest]);
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }
    if ((opcode & 0xffc0u) == 0x4380u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        cpu->registers[dest] &= ~cpu->registers[source];
        set_nz(cpu, cpu->registers[dest]);
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }
    if ((opcode & 0xffc0u) == 0x4000u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        cpu->registers[dest] &= cpu->registers[source];
        set_nz(cpu, cpu->registers[dest]);
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }
    if ((opcode & 0xffc0u) == 0x4040u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        cpu->registers[dest] ^= cpu->registers[source];
        set_nz(cpu, cpu->registers[dest]);
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }
    if ((opcode & 0xffc0u) == 0x4280u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        (void)sub_flags(cpu, cpu->registers[dest], cpu->registers[source]);
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }
    if ((opcode & 0xffc0u) == 0x4240u) {
        unsigned source = (opcode >> 3) & 7u;
        cpu->registers[opcode & 7u] = sub_flags(cpu, 0, cpu->registers[source]);
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }
    if ((opcode & 0xffc0u) == 0x4600u) {
        unsigned dest = (opcode & 7u) | ((opcode >> 4) & 8u);
        unsigned source = (opcode >> 3) & 15u;
        value = source == REG_PC ? pc + 4 : cpu->registers[source];
        if (dest == REG_PC) {
            cpu->registers[REG_PC] = value & ~UINT32_C(1);
        } else {
            cpu->registers[dest] = dest == REG_SP ? value & ~UINT32_C(3) : value;
            cpu->registers[REG_PC] = next_pc;
        }
        return RP2040_OK;
    }
    if ((opcode & 0xffc0u) == 0x43c0u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        cpu->registers[dest] = ~cpu->registers[source];
        set_nz(cpu, cpu->registers[dest]);
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }
    if ((opcode & 0xffc0u) == 0x42c0u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        (void)add_flags(cpu, cpu->registers[dest], cpu->registers[source]);
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }

    if ((opcode & 0xf800u) == 0x6800u) {
        unsigned base = (opcode >> 3) & 7u;
        uint32_t address = cpu->registers[base] + (((opcode >> 6) & 31u) << 2);
        if (address >= RP2040_SRAM_BASE &&
            address - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 4) {
            uint32_t offset = address - RP2040_SRAM_BASE;
            cpu->registers[opcode & 7u] =
                (uint32_t)chip->sram[offset] |
                ((uint32_t)chip->sram[offset + 1] << 8) |
                ((uint32_t)chip->sram[offset + 2] << 16) |
                ((uint32_t)chip->sram[offset + 3] << 24);
        } else {
            status = rp2040_read32(chip, address, &value);
            if (status != RP2040_OK) return status;
            cpu->registers[opcode & 7u] = value;
        }
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }
    if ((opcode & 0xf800u) == 0x6000u) {
        unsigned base = (opcode >> 3) & 7u;
        uint32_t address = cpu->registers[base] + (((opcode >> 6) & 31u) << 2);
        value = cpu->registers[opcode & 7u];
        if (address >= RP2040_SRAM_BASE &&
            address - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 4) {
            uint32_t offset = address - RP2040_SRAM_BASE;
            chip->sram[offset] = (uint8_t)value;
            chip->sram[offset + 1] = (uint8_t)(value >> 8);
            chip->sram[offset + 2] = (uint8_t)(value >> 16);
            chip->sram[offset + 3] = (uint8_t)(value >> 24);
        } else {
            status = rp2040_write32(chip, address, value);
            if (status != RP2040_OK) return status;
        }
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }
    if ((opcode & 0xf800u) == 0x4800u) {
        uint32_t address = ((pc + 4) & ~UINT32_C(3)) + ((opcode & 0xffu) << 2);
        if (address < RP2040_BOOTROM_SIZE &&
            address <= RP2040_BOOTROM_SIZE - 4) {
            value = (uint32_t)chip->bootrom[address] |
                    ((uint32_t)chip->bootrom[address + 1] << 8) |
                    ((uint32_t)chip->bootrom[address + 2] << 16) |
                    ((uint32_t)chip->bootrom[address + 3] << 24);
        } else if (address >= RP2040_SRAM_BASE &&
                   address - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 4) {
            uint32_t offset = address - RP2040_SRAM_BASE;
            value = (uint32_t)chip->sram[offset] |
                    ((uint32_t)chip->sram[offset + 1] << 8) |
                    ((uint32_t)chip->sram[offset + 2] << 16) |
                    ((uint32_t)chip->sram[offset + 3] << 24);
        } else {
            status = rp2040_read32(chip, address, &value);
            if (status != RP2040_OK) return status;
        }
        cpu->registers[reg] = value;
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    }

    if ((opcode & 0xf800u) == 0xe000u) {
        int32_t offset = (int32_t)((opcode & 0x3ffu) << 1) -
                         (int32_t)((opcode & 0x400u) << 1);
        cpu->registers[REG_PC] = pc + 4 + (uint32_t)offset;
        return RP2040_OK;
    }

    if ((opcode & 0xf800u) == 0x0000u) {
        unsigned shift = (opcode >> 6) & 31u;
        unsigned source = (opcode >> 3) & 7u;
        value = cpu->registers[source];
        if (shift != 0) {
            cpu->carry = ((value >> (32u - shift)) & 1u) != 0;
            value <<= shift;
        }
        cpu->registers[opcode & 7u] = value;
        set_nz(cpu, value);
    } else if ((opcode & 0xf800u) == 0x0800u) {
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
    } else if ((opcode & 0xf800u) == 0x1000u) {
        unsigned shift = (opcode >> 6) & 31u;
        unsigned source = (opcode >> 3) & 7u;
        value = arithmetic_shift_right(cpu, cpu->registers[source], shift == 0 ? 32 : shift);
        cpu->registers[opcode & 7u] = value;
        set_nz(cpu, value);
    } else if ((opcode & 0xfe00u) == 0x1800u) {
        unsigned left = (opcode >> 3) & 7u;
        unsigned right = (opcode >> 6) & 7u;
        cpu->registers[opcode & 7u] = add_flags(cpu, cpu->registers[left], cpu->registers[right]);
    } else if ((opcode & 0xfe00u) == 0x1a00u) {
        unsigned left = (opcode >> 3) & 7u;
        unsigned right = (opcode >> 6) & 7u;
        cpu->registers[opcode & 7u] = sub_flags(cpu, cpu->registers[left], cpu->registers[right]);
    } else if ((opcode & 0xfe00u) == 0x1c00u) {
        unsigned source = (opcode >> 3) & 7u;
        cpu->registers[opcode & 7u] = add_flags(cpu, cpu->registers[source], (opcode >> 6) & 7u);
    } else if ((opcode & 0xfe00u) == 0x1e00u) {
        unsigned source = (opcode >> 3) & 7u;
        cpu->registers[opcode & 7u] = sub_flags(cpu, cpu->registers[source], (opcode >> 6) & 7u);
    } else if ((opcode & 0xf800u) == 0x4800u) {
        uint32_t address = ((pc + 4) & ~UINT32_C(3)) + ((opcode & 0xffu) << 2);
        if (address < RP2040_BOOTROM_SIZE &&
            address <= RP2040_BOOTROM_SIZE - 4) {
            value = (uint32_t)chip->bootrom[address] |
                    ((uint32_t)chip->bootrom[address + 1] << 8) |
                    ((uint32_t)chip->bootrom[address + 2] << 16) |
                    ((uint32_t)chip->bootrom[address + 3] << 24);
        } else if (address >= RP2040_SRAM_BASE &&
                   address - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 4) {
            uint32_t offset = address - RP2040_SRAM_BASE;
            value = (uint32_t)chip->sram[offset] |
                    ((uint32_t)chip->sram[offset + 1] << 8) |
                    ((uint32_t)chip->sram[offset + 2] << 16) |
                    ((uint32_t)chip->sram[offset + 3] << 24);
        } else {
            status = rp2040_read32(chip, address, &value);
            if (status != RP2040_OK) return status;
        }
        cpu->registers[reg] = value;
    } else if ((opcode & 0xf800u) == 0x6800u) {
        unsigned base = (opcode >> 3) & 7u;
        uint32_t address = cpu->registers[base] + (((opcode >> 6) & 31u) << 2);
        status = rp2040_read32(chip, address, &value);
        if (status != RP2040_OK) return status;
        cpu->registers[opcode & 7u] = value;
    } else if ((opcode & 0xf800u) == 0x6000u) {
        unsigned base = (opcode >> 3) & 7u;
        uint32_t address = cpu->registers[base] + (((opcode >> 6) & 31u) << 2);
        status = rp2040_write32(chip, address, cpu->registers[opcode & 7u]);
        if (status != RP2040_OK) return status;
    } else if ((opcode & 0xfe00u) == 0x5000u) {
        unsigned base = (opcode >> 3) & 7u;
        unsigned offset = (opcode >> 6) & 7u;
        uint32_t address = cpu->registers[base] + cpu->registers[offset];
        status = rp2040_write32(chip, address, cpu->registers[opcode & 7u]);
        if (status != RP2040_OK) return status;
    } else if ((opcode & 0xfe00u) == 0x5800u) {
        unsigned base = (opcode >> 3) & 7u;
        unsigned offset = (opcode >> 6) & 7u;
        uint32_t address = cpu->registers[base] + cpu->registers[offset];
        status = rp2040_read32(chip, address, &value);
        if (status != RP2040_OK) return status;
        cpu->registers[opcode & 7u] = value;
    } else if ((opcode & 0xfe00u) == 0x5200u) {
        unsigned base = (opcode >> 3) & 7u;
        unsigned offset = (opcode >> 6) & 7u;
        uint32_t address = cpu->registers[base] + cpu->registers[offset];
        status = rp2040_write16(chip, address, (uint16_t)cpu->registers[opcode & 7u]);
        if (status != RP2040_OK) return status;
    } else if ((opcode & 0xfe00u) == 0x5a00u || (opcode & 0xfe00u) == 0x5e00u) {
        unsigned base = (opcode >> 3) & 7u;
        unsigned offset = (opcode >> 6) & 7u;
        uint32_t address = cpu->registers[base] + cpu->registers[offset];
        uint16_t halfword;
        status = rp2040_read16(chip, address, &halfword);
        if (status != RP2040_OK) return status;
        value = halfword;
        if ((opcode & 0xfe00u) == 0x5e00u && (halfword & 0x8000u) != 0) {
            value |= UINT32_C(0xffff0000);
        }
        cpu->registers[opcode & 7u] = value;
    } else if ((opcode & 0xfe00u) == 0x5400u) {
        unsigned base = (opcode >> 3) & 7u;
        unsigned offset = (opcode >> 6) & 7u;
        uint32_t address = cpu->registers[base] + cpu->registers[offset];
        status = rp2040_write8(chip, address, (uint8_t)cpu->registers[opcode & 7u]);
        if (status != RP2040_OK) return status;
    } else if ((opcode & 0xfe00u) == 0x5c00u || (opcode & 0xfe00u) == 0x5600u) {
        unsigned base = (opcode >> 3) & 7u;
        unsigned offset = (opcode >> 6) & 7u;
        uint32_t address = cpu->registers[base] + cpu->registers[offset];
        uint8_t byte;
        status = rp2040_read8(chip, address, &byte);
        if (status != RP2040_OK) return status;
        value = byte;
        if ((opcode & 0xfe00u) == 0x5600u && (byte & 0x80u) != 0) {
            value |= UINT32_C(0xffffff00);
        }
        cpu->registers[opcode & 7u] = value;
    } else if ((opcode & 0xf800u) == 0x7800u) {
        unsigned base = (opcode >> 3) & 7u;
        uint32_t address = cpu->registers[base] + ((opcode >> 6) & 31u);
        uint8_t byte;
        status = rp2040_read8(chip, address, &byte);
        if (status != RP2040_OK) return status;
        cpu->registers[opcode & 7u] = byte;
    } else if ((opcode & 0xf800u) == 0x7000u) {
        unsigned base = (opcode >> 3) & 7u;
        uint32_t address = cpu->registers[base] + ((opcode >> 6) & 31u);
        status = rp2040_write8(chip, address, (uint8_t)cpu->registers[opcode & 7u]);
        if (status != RP2040_OK) return status;
    } else if ((opcode & 0xf800u) == 0x9000u) {
        uint32_t address = cpu->registers[REG_SP] + ((opcode & 0xffu) << 2);
        status = rp2040_write32(chip, address, cpu->registers[reg]);
        if (status != RP2040_OK) return status;
    } else if ((opcode & 0xf800u) == 0x9800u) {
        uint32_t address = cpu->registers[REG_SP] + ((opcode & 0xffu) << 2);
        status = rp2040_read32(chip, address, &value);
        if (status != RP2040_OK) return status;
        cpu->registers[reg] = value;
    } else if ((opcode & 0xf800u) == 0x8000u) {
        unsigned base = (opcode >> 3) & 7u;
        uint32_t address = cpu->registers[base] + (((opcode >> 6) & 31u) << 1);
        status = rp2040_write16(chip, address, (uint16_t)cpu->registers[opcode & 7u]);
        if (status != RP2040_OK) return status;
    } else if ((opcode & 0xf800u) == 0x8800u) {
        unsigned base = (opcode >> 3) & 7u;
        uint32_t address = cpu->registers[base] + (((opcode >> 6) & 31u) << 1);
        uint16_t halfword;
        status = rp2040_read16(chip, address, &halfword);
        if (status != RP2040_OK) return status;
        cpu->registers[opcode & 7u] = halfword;
    } else if ((opcode & 0xf800u) == 0xc000u) {
        unsigned registers = opcode & 0xffu;
        uint32_t address = cpu->registers[reg];
        unsigned i;
        if (registers == 0 || (registers & (1u << reg)) != 0) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
        }
        for (i = 0; i < 8; ++i) {
            if ((registers & (1u << i)) != 0) {
                status = rp2040_write32(chip, address, cpu->registers[i]);
                if (status != RP2040_OK) return status;
                address += 4;
            }
        }
        cpu->registers[reg] = address;
    } else if ((opcode & 0xf800u) == 0xc800u) {
        unsigned registers = opcode & 0xffu;
        uint32_t address = cpu->registers[reg];
        unsigned i;
        if (registers == 0) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
        }
        for (i = 0; i < 8; ++i) {
            if ((registers & (1u << i)) != 0) {
                status = rp2040_read32(chip, address, &value);
                if (status != RP2040_OK) return status;
                cpu->registers[i] = value;
                address += 4;
            }
        }
        if ((registers & (1u << reg)) == 0) {
            cpu->registers[reg] = address;
        }
    } else if ((opcode & 0xff00u) == 0xb000u) {
        uint32_t offset = (opcode & 0x7fu) << 2;
        if ((opcode & 0x80u) != 0) {
            cpu->registers[REG_SP] -= offset;
        } else {
            cpu->registers[REG_SP] += offset;
        }
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    } else if ((opcode & 0xfe00u) == 0xb400u) {
        unsigned registers = opcode & 0xffu;
        unsigned include_lr = (opcode >> 8) & 1u;
        unsigned count = include_lr;
        unsigned i;
        uint32_t address;
        if (registers == 0 && !include_lr) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
        }
        for (i = 0; i < 8; ++i) {
            count += (registers >> i) & 1u;
        }
        address = cpu->registers[REG_SP] - 4u * count;
        for (i = 0; i < 8; ++i) {
            if ((registers & (1u << i)) != 0) {
                status = rp2040_write32(chip, address, cpu->registers[i]);
                if (status != RP2040_OK) return status;
                address += 4;
            }
        }
        if (include_lr) {
            status = rp2040_write32(chip, address, cpu->registers[REG_LR]);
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
        for (i = 0; i < 8; ++i) {
            if ((registers & (1u << i)) != 0) {
                status = rp2040_read32(chip, address, &value);
                if (status != RP2040_OK) return status;
                cpu->registers[i] = value;
                address += 4;
            }
        }
        if (include_pc) {
            status = rp2040_read32(chip, address, &value);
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
    } else if ((opcode & 0xf800u) == 0x2000u) {
        cpu->registers[reg] = opcode & 0xffu;
        set_nz(cpu, cpu->registers[reg]);
    } else if ((opcode & 0xf800u) == 0x2800u) {
        (void)sub_flags(cpu, cpu->registers[reg], opcode & 0xffu);
    } else if ((opcode & 0xf800u) == 0x3000u) {
        cpu->registers[reg] = add_flags(cpu, cpu->registers[reg], opcode & 0xffu);
    } else if ((opcode & 0xf800u) == 0x3800u) {
        cpu->registers[reg] = sub_flags(cpu, cpu->registers[reg], opcode & 0xffu);
    } else if ((opcode & 0xf800u) == 0xa000u) {
        cpu->registers[reg] = ((pc + 4) & ~UINT32_C(3)) + ((opcode & 0xffu) << 2);
    } else if ((opcode & 0xf800u) == 0xa800u) {
        cpu->registers[reg] = cpu->registers[REG_SP] + ((opcode & 0xffu) << 2);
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
    } else if ((opcode & 0xff00u) == 0x4400u) {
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
    } else if ((opcode & 0xffc0u) == 0x4300u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        cpu->registers[dest] |= cpu->registers[source];
        set_nz(cpu, cpu->registers[dest]);
    } else if ((opcode & 0xffc0u) == 0x4340u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        cpu->registers[dest] = (uint32_t)((uint64_t)cpu->registers[dest] * cpu->registers[source]);
        set_nz(cpu, cpu->registers[dest]);
    } else if ((opcode & 0xffc0u) == 0x4380u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        cpu->registers[dest] &= ~cpu->registers[source];
        set_nz(cpu, cpu->registers[dest]);
    } else if ((opcode & 0xffc0u) == 0x4000u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        cpu->registers[dest] &= cpu->registers[source];
        set_nz(cpu, cpu->registers[dest]);
    } else if ((opcode & 0xffc0u) == 0x4040u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        cpu->registers[dest] ^= cpu->registers[source];
        set_nz(cpu, cpu->registers[dest]);
    } else if ((opcode & 0xffc0u) == 0x4080u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        unsigned shift = cpu->registers[source] & 0xffu;
        value = cpu->registers[dest];
        if (shift != 0) {
            cpu->carry = shift <= 32 && ((value >> (32u - shift)) & 1u) != 0;
            value = shift < 32 ? value << shift : 0;
        }
        cpu->registers[dest] = value;
        set_nz(cpu, value);
    } else if ((opcode & 0xffc0u) == 0x40c0u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        unsigned shift = cpu->registers[source] & 0xffu;
        value = cpu->registers[dest];
        if (shift != 0) {
            cpu->carry = shift <= 32 && ((value >> (shift - 1u)) & 1u) != 0;
            value = shift < 32 ? value >> shift : 0;
        }
        cpu->registers[dest] = value;
        set_nz(cpu, value);
    } else if ((opcode & 0xffc0u) == 0x4100u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        unsigned shift = cpu->registers[source] & 0xffu;
        value = arithmetic_shift_right(cpu, cpu->registers[dest], shift);
        cpu->registers[dest] = value;
        set_nz(cpu, value);
    } else if ((opcode & 0xffc0u) == 0x4140u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        cpu->registers[dest] = add_carry_flags(cpu, cpu->registers[dest],
                                               cpu->registers[source], cpu->carry ? 1u : 0u);
    } else if ((opcode & 0xffc0u) == 0x4180u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        cpu->registers[dest] = sub_borrow_flags(cpu, cpu->registers[dest],
                                                cpu->registers[source], cpu->carry ? 0u : 1u);
    } else if ((opcode & 0xffc0u) == 0x41c0u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        unsigned amount = cpu->registers[source] & 0xffu;
        unsigned rotation = amount & 31u;
        value = cpu->registers[dest];
        if (amount != 0) {
            if (rotation != 0)
                value = (value >> rotation) | (value << (32u - rotation));
            cpu->carry = (value >> 31) != 0;
        }
        cpu->registers[dest] = value;
        set_nz(cpu, value);
    } else if ((opcode & 0xffc0u) == 0x4200u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        set_nz(cpu, cpu->registers[dest] & cpu->registers[source]);
    } else if ((opcode & 0xffc0u) == 0x4240u) {
        unsigned source = (opcode >> 3) & 7u;
        cpu->registers[opcode & 7u] = sub_flags(cpu, 0, cpu->registers[source]);
    } else if ((opcode & 0xffc0u) == 0x4280u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        (void)sub_flags(cpu, cpu->registers[dest], cpu->registers[source]);
    } else if ((opcode & 0xffc0u) == 0x42c0u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        (void)add_flags(cpu, cpu->registers[dest], cpu->registers[source]);
    } else if ((opcode & 0xffc0u) == 0x43c0u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        cpu->registers[dest] = ~cpu->registers[source];
        set_nz(cpu, cpu->registers[dest]);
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
    } else if ((opcode & 0xff00u) == 0xdf00u) {
        return rp2040_enter_exception(chip, 11u, pc + 2u);
    } else if ((opcode & 0xff00u) == 0xbe00u &&
               !(opcode == 0xbe1bu && pc == UINT32_C(0x23ac) &&
                 chip->flash.writable_image != NULL &&
                 memcmp(chip->bootrom + 0xb6, "RP\xad\x23", 4) == 0 &&
                 memcmp(chip->bootrom + 0x23ac, "\x1b\xbe\x70\x47", 4) == 0)) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
    } else if ((opcode & 0xf000u) == 0xd000u && ((opcode >> 8) & 15u) < 14) {
        int32_t offset = (int32_t)((opcode & 0x7fu) << 1) -
                         (int32_t)((opcode & 0x80u) << 1);
        if (condition_passed(cpu, (opcode >> 8) & 15u)) {
            next_pc = pc + 4 + (uint32_t)offset;
        }
        cpu->registers[REG_PC] = next_pc;
        return RP2040_OK;
    } else if ((opcode & 0xf800u) == 0xe000u) {
        int32_t offset = (int32_t)((opcode & 0x3ffu) << 1) -
                         (int32_t)((opcode & 0x400u) << 1);
        next_pc = pc + 4 + (uint32_t)offset;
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
    } else if (opcode == 0xbf30u && chip->experimental_multicore) {
        cpu->waiting_for_interrupt = true;
    } else if (opcode == 0xb662u || opcode == 0xb672u) {
        cpu->primask = opcode == 0xb672u;
    } else if (opcode == 0xf3efu) {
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
    } else if ((opcode & 0xf800u) == 0xf000u) {
        uint16_t second;
        uint32_t sign, j1, j2, encoded;
        int32_t offset;
        status = rp2040_read16(chip, pc + 2, &second);
        if (status != RP2040_OK) return status;
        if ((second & 0xd000u) != 0xd000u) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
        }
        sign = (opcode >> 10) & 1u;
        j1 = (second >> 13) & 1u;
        j2 = (second >> 11) & 1u;
        encoded = (sign << 24) | ((~(j1 ^ sign) & 1u) << 23) |
                  ((~(j2 ^ sign) & 1u) << 22) | ((opcode & 0x3ffu) << 12) |
                  ((second & 0x7ffu) << 1);
        offset = (int32_t)(encoded & 0xffffffu) - (int32_t)(encoded & 0x1000000u);
        cpu->registers[REG_LR] = (pc + 4) | 1u;
        next_pc = pc + 4 + (uint32_t)offset;
    } else if (opcode == 0xbe1bu && pc == UINT32_C(0x23ac) &&
               chip->flash.writable_image != NULL &&
               memcmp(chip->bootrom + 0xb6, "RP\xad\x23", 4) == 0 &&
               memcmp(chip->bootrom + 0x23ac, "\x1b\xbe\x70\x47", 4) == 0) {
        status = rp2040_editor_flash_program(chip);
        if (status != RP2040_OK) return status;
    } else if (opcode != 0xbf00u) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
    }
    cpu->registers[REG_PC] = next_pc;
    return RP2040_OK;
}
