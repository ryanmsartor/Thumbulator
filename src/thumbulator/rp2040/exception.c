// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

void rp2040_pend_interrupts(rp2040_cpu *cpu, uint32_t interrupts)
{
    if ((interrupts & ~cpu->interrupt_pending) != 0 && (cpu->system_control & 0x10u) != 0) {
        cpu->event_state_known = true;
        cpu->event_pending = true;
    }
    cpu->interrupt_pending |= interrupts;
}

static unsigned priority(const rp2040_cpu *cpu, unsigned irq)
{
    return (cpu->interrupt_priority[irq / 4] >> ((irq % 4) * 8)) & 0xffu;
}

static bool stack_frame_in_sram(uint32_t address)
{
    return address >= RP2040_SRAM_BASE &&
           address - RP2040_SRAM_BASE <= RP2040_SRAM_SIZE - 32u;
}

rp2040_status rp2040_enter_exception(rp2040 *chip, unsigned exception, uint32_t return_pc)
{
    rp2040_cpu *cpu = &chip->cpu;
    uint32_t vector, frame, words[8];
    unsigned i;
    rp2040_status status;
    if (exception < 2 || exception >= 16 || cpu->active_exception != 0 ||
        cpu->registers[REG_SP] < RP2040_SRAM_BASE + 32u ||
        cpu->registers[REG_SP] > RP2040_SRAM_BASE + RP2040_SRAM_SIZE) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_EXCEPTION, cpu->registers[REG_PC]);
    }
    status = rp2040_read32(chip, cpu->vector_table_offset + 4u * exception, &vector);
    if (status != RP2040_OK) return status;
    if ((vector & 1u) == 0) return rp2040_fault(chip, RP2040_UNSUPPORTED_EXCEPTION, cpu->registers[REG_PC]);
    frame = (cpu->registers[REG_SP] - 32u) & ~UINT32_C(7);
    if (!stack_frame_in_sram(frame)) return rp2040_fault(chip, RP2040_UNSUPPORTED_EXCEPTION, cpu->registers[REG_PC]);
    for (i = 0; i < 4; ++i) words[i] = cpu->registers[i];
    words[4] = cpu->registers[12];
    words[5] = cpu->registers[REG_LR];
    words[6] = return_pc;
    words[7] = UINT32_C(0x01000000) |
               (cpu->negative ? UINT32_C(0x80000000) : 0) |
               (cpu->zero ? UINT32_C(0x40000000) : 0) |
               (cpu->carry ? UINT32_C(0x20000000) : 0) |
               (cpu->overflow ? UINT32_C(0x10000000) : 0) |
               ((cpu->registers[REG_SP] & 4u) ? UINT32_C(0x200) : 0);
    for (i = 0; i < 8; ++i) {
        status = rp2040_write32(chip, frame + 4u * i, words[i]);
        if (status != RP2040_OK) return status;
    }
    cpu->active_exception = exception;
    cpu->registers[REG_SP] = frame;
    cpu->registers[REG_LR] = UINT32_C(0xfffffff9);
    cpu->registers[REG_PC] = vector & ~UINT32_C(1);
    cpu->waiting_for_event = false;
    cpu->waiting_for_interrupt = false;
    cpu->event_state_known = true;
    cpu->event_pending = true;
    return RP2040_OK;
}

rp2040_status rp2040_service_interrupt(rp2040 *chip, bool *taken)
{
    rp2040_cpu *cpu = &chip->cpu;
    uint32_t eligible = cpu->interrupt_pending & cpu->interrupt_enabled;
    unsigned selected = 32;
    unsigned i;
    uint32_t vector;
    uint32_t frame;
    uint32_t words[8];
    rp2040_status status;

    *taken = false;
    if (cpu->primask || eligible == 0) {
        return RP2040_OK;
    }
    for (i = 0; i < 32; ++i) {
        if ((eligible & (UINT32_C(1) << i)) != 0 &&
            (selected == 32 || priority(cpu, i) < priority(cpu, selected))) {
            selected = i;
        }
    }
    if (cpu->active_exception != 0) {
        if (priority(cpu, selected) < priority(cpu, cpu->active_exception - 16)) {
            return rp2040_fault(chip, RP2040_UNSUPPORTED_EXCEPTION, cpu->registers[REG_PC]);
        }
        return RP2040_OK;
    }
    status = rp2040_read32(chip, cpu->vector_table_offset + 4u * (selected + 16u), &vector);
    if (status != RP2040_OK) {
        return status;
    }
    if ((vector & 1u) == 0 || cpu->registers[REG_SP] < RP2040_SRAM_BASE + 32u ||
        cpu->registers[REG_SP] > RP2040_SRAM_BASE + RP2040_SRAM_SIZE) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_EXCEPTION, cpu->registers[REG_PC]);
    }
    frame = (cpu->registers[REG_SP] - 32u) & ~UINT32_C(7);
    if (!stack_frame_in_sram(frame)) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_EXCEPTION, cpu->registers[REG_PC]);
    }
    for (i = 0; i < 4; ++i) words[i] = cpu->registers[i];
    words[4] = cpu->registers[12];
    words[5] = cpu->registers[REG_LR];
    words[6] = cpu->registers[REG_PC];
    words[7] = UINT32_C(0x01000000) |
               (cpu->negative ? UINT32_C(0x80000000) : 0) |
               (cpu->zero ? UINT32_C(0x40000000) : 0) |
               (cpu->carry ? UINT32_C(0x20000000) : 0) |
               (cpu->overflow ? UINT32_C(0x10000000) : 0) |
               ((cpu->registers[REG_SP] & 4u) ? UINT32_C(0x200) : 0);
    for (i = 0; i < 8; ++i) {
        status = rp2040_write32(chip, frame + 4u * i, words[i]);
        if (status != RP2040_OK) return status;
    }
    cpu->interrupt_pending &= ~(UINT32_C(1) << selected);
    cpu->active_exception = selected + 16u;
    cpu->registers[REG_SP] = frame;
    cpu->registers[REG_LR] = UINT32_C(0xfffffff9);
    cpu->registers[REG_PC] = vector & ~UINT32_C(1);
    cpu->waiting_for_event = false;
    cpu->waiting_for_interrupt = false;
    cpu->event_state_known = true;
    cpu->event_pending = true;
    *taken = true;
    return RP2040_OK;
}

rp2040_status rp2040_exception_return(rp2040 *chip, uint32_t sp)
{
    rp2040_cpu *cpu = &chip->cpu;
    uint32_t words[8];
    unsigned i;
    rp2040_status status;
    if (cpu->active_exception == 0 || (sp & 7u) != 0 || !stack_frame_in_sram(sp)) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_EXCEPTION, cpu->registers[REG_PC]);
    }
    for (i = 0; i < 8; ++i) {
        status = rp2040_read32(chip, sp + 4u * i, &words[i]);
        if (status != RP2040_OK) return status;
    }
    if ((words[7] & UINT32_C(0x01000000)) == 0 || (words[7] & 0x3fu) != 0 ||
        sp + 32u + ((words[7] & 0x200u) ? 4u : 0u) > RP2040_SRAM_BASE + RP2040_SRAM_SIZE) {
        return rp2040_fault(chip, RP2040_UNSUPPORTED_EXCEPTION, cpu->registers[REG_PC]);
    }
    for (i = 0; i < 4; ++i) cpu->registers[i] = words[i];
    cpu->registers[12] = words[4];
    cpu->registers[REG_LR] = words[5];
    cpu->registers[REG_PC] = words[6] & ~UINT32_C(1);
    cpu->registers[REG_SP] = sp + 32u + ((words[7] & 0x200u) ? 4u : 0u);
    cpu->negative = (words[7] & UINT32_C(0x80000000)) != 0;
    cpu->zero = (words[7] & UINT32_C(0x40000000)) != 0;
    cpu->carry = (words[7] & UINT32_C(0x20000000)) != 0;
    cpu->overflow = (words[7] & UINT32_C(0x10000000)) != 0;
    cpu->active_exception = 0;
    cpu->event_state_known = true;
    cpu->event_pending = true;
    rp2040_timer_update_irq(chip);
    rp2040_dma_update_irq(chip);
    return RP2040_OK;
}
