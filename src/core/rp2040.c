#include "rp2040.h"

#include <string.h>

enum {
    REG_SP = 13,
    REG_LR = 14,
    REG_PC = 15
};

#define MODELED_RESETS (RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_BANK0 | \
                        RP2040_RESET_PADS_QSPI | RP2040_RESET_TIMER)

static rp2040_status fault(rp2040 *chip, rp2040_status status, uint32_t address)
{
    chip->fault_address = address;
    return status;
}

static rp2040_status read_qspi_inputs(rp2040 *chip, uint32_t *value)
{
    static const unsigned pad_index[6] = {1, 6, 2, 3, 4, 5};
    uint32_t result = 0;
    unsigned i;
    if ((chip->peripherals.reset_control & (RP2040_RESET_IO_QSPI | RP2040_RESET_PADS_QSPI)) != 0) {
        return fault(chip, RP2040_PERIPHERAL_IN_RESET, RP2040_SIO_BASE + 8);
    }
    for (i = 0; i < 6; ++i) {
        unsigned override = (chip->peripherals.io_qspi_ctrl[i] >> 16) & 3u;
        bool level = false;
        if (override < 2 && (chip->peripherals.pads_qspi[pad_index[i]] & 0x40u) != 0) {
            if (!chip->qspi_inputs_configured) {
                return fault(chip, RP2040_INPUT_UNAVAILABLE, RP2040_SIO_BASE + 8);
            }
            level = (chip->qspi_input_levels & (1u << i)) != 0;
        }
        if (override == 1) {
            level = !level;
        } else if (override >= 2) {
            level = override == 3;
        }
        if (level) {
            result |= 1u << i;
        }
    }
    *value = result;
    return RP2040_OK;
}

static uint32_t read_le32(const uint8_t *bytes)
{
    return (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
           ((uint32_t)bytes[2] << 16) | ((uint32_t)bytes[3] << 24);
}
static void reset_pads_bank0(rp2040 *chip)
{
    unsigned i;
    chip->peripherals.pads_bank0[0] = 0;
    for (i = 1; i <= 30; ++i) {
        chip->peripherals.pads_bank0[i] = 0x56;
    }
    chip->peripherals.pads_bank0[31] = 0xda;
    chip->peripherals.pads_bank0[32] = 0x5a;
}

static void reset_io_qspi(rp2040 *chip)
{
    unsigned i;
    for (i = 0; i < 6; ++i) {
        chip->peripherals.io_qspi_ctrl[i] = 0x1f;
    }
}

static void reset_pads_qspi(rp2040 *chip)
{
    unsigned i;
    chip->peripherals.pads_qspi[0] = 0;
    chip->peripherals.pads_qspi[1] = 0x56;
    for (i = 2; i <= 5; ++i) {
        chip->peripherals.pads_qspi[i] = 0x52;
    }
    chip->peripherals.pads_qspi[6] = 0x5a;
}

static void reset_timer(rp2040 *chip)
{
    chip->peripherals.timer_time = 0;
    chip->peripherals.timer_latched_high = 0;
    chip->peripherals.timer_write_low = 0;
    chip->peripherals.timer_pause = 0;
}

static uint32_t peripheral_reset_bit(uint32_t address)
{
    switch (address & ~UINT32_C(0x3fff)) {
    case RP2040_IO_QSPI_BASE: return RP2040_RESET_IO_QSPI;
    case RP2040_PADS_BANK0_BASE: return RP2040_RESET_PADS_BANK0;
    case RP2040_PADS_QSPI_BASE: return RP2040_RESET_PADS_QSPI;
    case RP2040_TIMER_BASE: return RP2040_RESET_TIMER;
    default: return 0;
    }
}

static uint32_t atomic_write_value(uint32_t current, uint32_t value, uint32_t address)
{
    switch ((address >> 12) & 3u) {
    case 0: return value;
    case 1: return current ^ value;
    case 2: return current | value;
    default: return current & ~value;
    }
}

static const uint8_t *memory_at(const rp2040 *chip, uint32_t address, size_t size)
{
    if (address < RP2040_BOOTROM_SIZE && size <= RP2040_BOOTROM_SIZE - address) {
        return &chip->bootrom[address];
    }
    if (address >= RP2040_SRAM_BASE) {
        uint32_t offset = address - RP2040_SRAM_BASE;
        if (offset < RP2040_SRAM_SIZE && size <= RP2040_SRAM_SIZE - offset) {
            return &chip->sram[offset];
        }
    }
    return NULL;
}

static uint32_t *peripheral_register(rp2040 *chip, uint32_t address, uint32_t *mask)
{
    uint32_t block = address & ~UINT32_C(0x3fff);
    uint32_t offset = address & UINT32_C(0xfff);
    *mask = UINT32_MAX;

    if (block == RP2040_CLOCKS_BASE) {
        switch (offset) {
        case 0xa0: return &chip->peripherals.wake_enable[0];
        case 0xa4:
            *mask = 0x7fff;
            return &chip->peripherals.wake_enable[1];
        case 0xa8: return &chip->peripherals.sleep_enable[0];
        case 0xac:
            *mask = 0x7fff;
            return &chip->peripherals.sleep_enable[1];
        default: break;
        }
    } else if (block == RP2040_SYSCFG_BASE) {
        switch (offset) {
        case 0x00: return &chip->peripherals.nmi_mask[0];
        case 0x04: return &chip->peripherals.nmi_mask[1];
        default: break;
        }
    } else if (block == RP2040_PADS_BANK0_BASE && offset <= 0x80) {
        *mask = offset == 0 ? 1u : 0xffu;
        return &chip->peripherals.pads_bank0[offset / 4];
    } else if (block == RP2040_IO_QSPI_BASE && offset <= 0x2c && (offset & 7u) == 4) {
        *mask = UINT32_C(0x3003331f);
        return &chip->peripherals.io_qspi_ctrl[offset / 8];
    } else if (block == RP2040_PADS_QSPI_BASE && offset <= 0x18) {
        *mask = offset == 0 ? 1u : 0xffu;
        return &chip->peripherals.pads_qspi[offset / 4];
    } else if (block == RP2040_TIMER_BASE && offset == 0x30) {
        *mask = 1u;
        return &chip->peripherals.timer_pause;
    } else if (block == RP2040_WATCHDOG_BASE && offset >= 0x0c && offset <= 0x28) {
        return &chip->peripherals.watchdog_scratch[(offset - 0x0c) / 4];
    }
    return NULL;
}

rp2040_status rp2040_read32(rp2040 *chip, uint32_t address, uint32_t *value)
{
    const uint8_t *bytes;
    uint32_t *reg;
    uint32_t mask;

    if (chip == NULL || value == NULL) {
        return RP2040_INVALID_ARGUMENT;
    }
    if ((address & 3u) != 0) {
        return fault(chip, RP2040_UNALIGNED_ACCESS, address);
    }
    if (address == RP2040_SIO_BASE) {
        *value = 0; /* SIO CPUID for the one implemented processor. */
        return RP2040_OK;
    }
    if (address == RP2040_SIO_BASE + 8) {
        return read_qspi_inputs(chip, value);
    }
    if (address == RP2040_TBMAN_BASE) {
        *value = 1; /* Physical RP2040 ASIC, not an FPGA. */
        return RP2040_OK;
    }
    if (address == RP2040_VREG_BASE + 8) {
        *value = chip->peripherals.chip_reset_status & UINT32_C(0x01110100);
        return RP2040_OK;
    }
    if (address == RP2040_RESETS_BASE) {
        *value = chip->peripherals.reset_control;
        return RP2040_OK;
    }
    if (address == RP2040_RESETS_BASE + 8) {
        *value = ~chip->peripherals.reset_control & MODELED_RESETS;
        return RP2040_OK;
    }
    if (address == RP2040_TIMER_BASE + 0x08 || address == RP2040_TIMER_BASE + 0x0c ||
        address == RP2040_TIMER_BASE + 0x24 || address == RP2040_TIMER_BASE + 0x28) {
        if ((chip->peripherals.reset_control & RP2040_RESET_TIMER) != 0) {
            return fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (address == RP2040_TIMER_BASE + 0x0c) {
            chip->peripherals.timer_latched_high = (uint32_t)(chip->peripherals.timer_time >> 32);
            *value = (uint32_t)chip->peripherals.timer_time;
        } else if (address == RP2040_TIMER_BASE + 0x08) {
            *value = chip->peripherals.timer_latched_high;
        } else if (address == RP2040_TIMER_BASE + 0x24) {
            *value = (uint32_t)(chip->peripherals.timer_time >> 32);
        } else {
            *value = (uint32_t)chip->peripherals.timer_time;
        }
        return RP2040_OK;
    }
    if ((address & UINT32_C(0x3000)) == 0) {
        reg = peripheral_register(chip, address, &mask);
        if (reg != NULL) {
            if ((chip->peripherals.reset_control & peripheral_reset_bit(address)) != 0) {
                return fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
            }
            *value = *reg;
            return RP2040_OK;
        }
    }
    bytes = memory_at(chip, address, 4);
    if (bytes == NULL) {
        return fault(chip, RP2040_UNMAPPED_READ, address);
    }
    *value = read_le32(bytes);
    return RP2040_OK;
}

rp2040_status rp2040_write32(rp2040 *chip, uint32_t address, uint32_t value)
{
    uint32_t offset;
    uint32_t mask;
    uint32_t *reg;

    if (chip == NULL) {
        return RP2040_INVALID_ARGUMENT;
    }
    if ((address & 3u) != 0) {
        return fault(chip, RP2040_UNALIGNED_ACCESS, address);
    }
    if (address == RP2040_VREG_BASE + 8) {
        chip->peripherals.chip_reset_status &= ~(value & UINT32_C(0x01000000));
        return RP2040_OK;
    }
    if ((address & ~UINT32_C(0x3fff)) == RP2040_RESETS_BASE &&
        (address & UINT32_C(0xfff)) == 0) {
        uint32_t current = chip->peripherals.reset_control;
        uint32_t next = atomic_write_value(current, value, address) & UINT32_C(0x01ffffff);
        if (((current ^ next) & ~MODELED_RESETS) != 0) {
            return fault(chip, RP2040_UNSUPPORTED_PERIPHERAL, address);
        }
        if ((next & RP2040_RESET_PADS_BANK0) != 0) {
            reset_pads_bank0(chip);
        }
        if ((next & RP2040_RESET_IO_QSPI) != 0) {
            reset_io_qspi(chip);
        }
        if ((next & RP2040_RESET_PADS_QSPI) != 0) {
            reset_pads_qspi(chip);
        }
        if ((next & RP2040_RESET_TIMER) != 0) {
            reset_timer(chip);
        }
        chip->peripherals.reset_control = next;
        return RP2040_OK;
    }
    if (address == RP2040_TIMER_BASE || address == RP2040_TIMER_BASE + 4) {
        if ((chip->peripherals.reset_control & RP2040_RESET_TIMER) != 0) {
            return fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        if (address == RP2040_TIMER_BASE + 4) {
            chip->peripherals.timer_write_low = value;
        } else {
            chip->peripherals.timer_time = ((uint64_t)value << 32) | chip->peripherals.timer_write_low;
        }
        return RP2040_OK;
    }
    reg = peripheral_register(chip, address, &mask);
    if (reg != NULL) {
        if ((chip->peripherals.reset_control & peripheral_reset_bit(address)) != 0) {
            return fault(chip, RP2040_PERIPHERAL_IN_RESET, address);
        }
        *reg = atomic_write_value(*reg, value, address) & mask;
        return RP2040_OK;
    }
    if (address < RP2040_SRAM_BASE) {
        return fault(chip, RP2040_UNMAPPED_WRITE, address);
    }
    offset = address - RP2040_SRAM_BASE;
    if (offset >= RP2040_SRAM_SIZE || RP2040_SRAM_SIZE - offset < 4) {
        return fault(chip, RP2040_UNMAPPED_WRITE, address);
    }
    chip->sram[offset] = (uint8_t)value;
    chip->sram[offset + 1] = (uint8_t)(value >> 8);
    chip->sram[offset + 2] = (uint8_t)(value >> 16);
    chip->sram[offset + 3] = (uint8_t)(value >> 24);
    return RP2040_OK;
}

static rp2040_status read16(rp2040 *chip, uint32_t address, uint16_t *value)
{
    const uint8_t *bytes;

    if ((address & 1u) != 0) {
        return fault(chip, RP2040_UNALIGNED_ACCESS, address);
    }
    bytes = memory_at(chip, address, 2);
    if (bytes == NULL) {
        return fault(chip, RP2040_UNMAPPED_READ, address);
    }
    *value = (uint16_t)((uint16_t)bytes[0] | ((uint16_t)bytes[1] << 8));
    return RP2040_OK;
}

rp2040_status rp2040_reset(rp2040 *chip)
{
    uint32_t sp;
    uint32_t vector;
    rp2040_status status;

    if (chip == NULL) {
        return RP2040_INVALID_ARGUMENT;
    }
    status = rp2040_read32(chip, 0, &sp);
    if (status != RP2040_OK) {
        return status;
    }
    status = rp2040_read32(chip, 4, &vector);
    if (status != RP2040_OK) {
        return status;
    }
    if ((vector & 1u) == 0) {
        return fault(chip, RP2040_INVALID_RESET_VECTOR, 4);
    }
    memset(&chip->cpu, 0, sizeof(chip->cpu));
    chip->peripherals.wake_enable[0] = UINT32_MAX;
    chip->peripherals.wake_enable[1] = 0x7fff;
    chip->peripherals.sleep_enable[0] = UINT32_MAX;
    chip->peripherals.sleep_enable[1] = 0x7fff;
    chip->peripherals.nmi_mask[0] = 0;
    chip->peripherals.nmi_mask[1] = 0;
    chip->peripherals.chip_reset_status = 0;
    chip->peripherals.reset_control = UINT32_C(0x01ffffff);
    reset_pads_bank0(chip);
    reset_io_qspi(chip);
    reset_pads_qspi(chip);
    reset_timer(chip);
    chip->cpu.registers[REG_SP] = sp & ~UINT32_C(3);
    chip->cpu.registers[REG_PC] = vector & ~UINT32_C(1);
    return RP2040_OK;
}

rp2040_status rp2040_advance_time(rp2040 *chip, uint64_t microseconds)
{
    if (chip == NULL) {
        return RP2040_INVALID_ARGUMENT;
    }
    if ((chip->peripherals.reset_control & RP2040_RESET_TIMER) == 0 &&
        chip->peripherals.timer_pause == 0) {
        chip->peripherals.timer_time += microseconds;
    }
    return RP2040_OK;
}

rp2040_status rp2040_set_qspi_inputs(rp2040 *chip, uint32_t levels)
{
    if (chip == NULL || (levels & ~UINT32_C(0x3f)) != 0) {
        return RP2040_INVALID_ARGUMENT;
    }
    chip->qspi_input_levels = levels;
    chip->qspi_inputs_configured = true;
    return RP2040_OK;
}

rp2040_status rp2040_init(rp2040 *chip, const uint8_t *bootrom, size_t size)
{
    if (chip == NULL || bootrom == NULL || size != RP2040_BOOTROM_SIZE) {
        return RP2040_INVALID_ARGUMENT;
    }
    memmove(chip->bootrom, bootrom, RP2040_BOOTROM_SIZE);
    memset(&chip->cpu, 0, sizeof(chip->cpu));
    memset(chip->sram, 0, sizeof(chip->sram));
    memset(chip->peripherals.watchdog_scratch, 0, sizeof(chip->peripherals.watchdog_scratch));
    chip->qspi_input_levels = 0;
    chip->qspi_inputs_configured = false;
    chip->fault_address = 0;
    chip->fault_instruction = 0;
    return rp2040_reset(chip);
}

static void set_nz(rp2040_cpu *cpu, uint32_t value)
{
    cpu->negative = (value & UINT32_C(0x80000000)) != 0;
    cpu->zero = value == 0;
}

static uint32_t add_flags(rp2040_cpu *cpu, uint32_t left, uint32_t right)
{
    uint64_t sum = (uint64_t)left + right;
    uint32_t result = (uint32_t)sum;
    set_nz(cpu, result);
    cpu->carry = (sum >> 32) != 0;
    cpu->overflow = ((~(left ^ right) & (left ^ result)) >> 31) != 0;
    return result;
}

static uint32_t sub_flags(rp2040_cpu *cpu, uint32_t left, uint32_t right)
{
    uint32_t result = left - right;
    set_nz(cpu, result);
    cpu->carry = left >= right;
    cpu->overflow = (((left ^ right) & (left ^ result)) >> 31) != 0;
    return result;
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

    if (chip == NULL) {
        return RP2040_INVALID_ARGUMENT;
    }
    cpu = &chip->cpu;
    pc = cpu->registers[REG_PC];
    status = read16(chip, pc, &opcode);
    if (status != RP2040_OK) {
        return status;
    }
    chip->fault_instruction = opcode;
    next_pc = pc + 2;
    reg = (opcode >> 8) & 7u;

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
    } else if ((opcode & 0xfe00u) == 0x1800u) {
        unsigned left = (opcode >> 3) & 7u;
        unsigned right = (opcode >> 6) & 7u;
        cpu->registers[opcode & 7u] = add_flags(cpu, cpu->registers[left], cpu->registers[right]);
    } else if ((opcode & 0xf800u) == 0x4800u) {
        uint32_t address = ((pc + 4) & ~UINT32_C(3)) + ((opcode & 0xffu) << 2);
        status = rp2040_read32(chip, address, &value);
        if (status != RP2040_OK) return status;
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
    } else if ((opcode & 0xf800u) == 0xc800u) {
        unsigned registers = opcode & 0xffu;
        uint32_t address = cpu->registers[reg];
        unsigned i;
        if (registers == 0) {
            return fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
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
    } else if ((opcode & 0xfe00u) == 0xb400u) {
        unsigned registers = opcode & 0xffu;
        unsigned include_lr = (opcode >> 8) & 1u;
        unsigned count = include_lr;
        unsigned i;
        uint32_t address;
        if (registers == 0 && !include_lr) {
            return fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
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
            return fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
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
            if ((value & 1u) == 0) {
                return fault(chip, RP2040_INVALID_BRANCH_TARGET, value);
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
    } else if ((opcode & 0xff00u) == 0x4600u) {
        unsigned dest = (opcode & 7u) | ((opcode >> 4) & 8u);
        unsigned source = (opcode >> 3) & 15u;
        value = source == REG_PC ? pc + 4 : cpu->registers[source];
        if (dest == REG_PC) {
            next_pc = value & ~UINT32_C(1);
        } else {
            cpu->registers[dest] = dest == REG_SP ? value & ~UINT32_C(3) : value;
        }
    } else if ((opcode & 0xff87u) == 0x4700u) {
        unsigned source = (opcode >> 3) & 15u;
        if (source == REG_PC) {
            return fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
        }
        value = cpu->registers[source];
        if ((value & 1u) == 0) {
            return fault(chip, RP2040_INVALID_BRANCH_TARGET, value);
        }
        next_pc = value & ~UINT32_C(1);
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
    } else if ((opcode & 0xffc0u) == 0x4200u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        set_nz(cpu, cpu->registers[dest] & cpu->registers[source]);
    } else if ((opcode & 0xffc0u) == 0x4280u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        (void)sub_flags(cpu, cpu->registers[dest], cpu->registers[source]);
    } else if ((opcode & 0xffc0u) == 0x43c0u) {
        unsigned source = (opcode >> 3) & 7u;
        unsigned dest = opcode & 7u;
        cpu->registers[dest] = ~cpu->registers[source];
        set_nz(cpu, cpu->registers[dest]);
    } else if ((opcode & 0xf000u) == 0xd000u && ((opcode >> 8) & 15u) < 14) {
        int32_t offset = (int32_t)((opcode & 0x7fu) << 1) -
                         (int32_t)((opcode & 0x80u) << 1);
        if (condition_passed(cpu, (opcode >> 8) & 15u)) {
            next_pc = pc + 4 + (uint32_t)offset;
        }
    } else if ((opcode & 0xf800u) == 0xe000u) {
        int32_t offset = (int32_t)((opcode & 0x3ffu) << 1) -
                         (int32_t)((opcode & 0x400u) << 1);
        next_pc = pc + 4 + (uint32_t)offset;
    } else if ((opcode & 0xf800u) == 0xf000u) {
        uint16_t second;
        uint32_t sign, j1, j2, encoded;
        int32_t offset;
        status = read16(chip, pc + 2, &second);
        if (status != RP2040_OK) return status;
        if ((second & 0xd000u) != 0xd000u) {
            return fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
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
    } else if (opcode != 0xbf00u) {
        return fault(chip, RP2040_UNSUPPORTED_INSTRUCTION, pc);
    }
    cpu->registers[REG_PC] = next_pc;
    return RP2040_OK;
}
