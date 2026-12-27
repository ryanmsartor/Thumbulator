// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

#include <stdio.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static rp2040 chip;
static uint8_t rom[RP2040_BOOTROM_SIZE];

static void put16(uint32_t address, uint16_t value)
{
    chip.sram[address - RP2040_SRAM_BASE] = (uint8_t)value;
    chip.sram[address - RP2040_SRAM_BASE + 1] = (uint8_t)(value >> 8);
}

static void put32(uint32_t address, uint32_t value)
{
    uint32_t offset = address - RP2040_SRAM_BASE;
    chip.sram[offset] = (uint8_t)value;
    chip.sram[offset + 1] = (uint8_t)(value >> 8);
    chip.sram[offset + 2] = (uint8_t)(value >> 16);
    chip.sram[offset + 3] = (uint8_t)(value >> 24);
}

static rp2040_status execute(uint16_t opcode)
{
    chip.cpu.registers[REG_PC] = RP2040_SRAM_BASE;
    put16(RP2040_SRAM_BASE, opcode);
    return rp2040_step(&chip);
}

static int test_shared_prefixes(void)
{
    const uint32_t pc = RP2040_SRAM_BASE;
    chip.cpu.registers[0] = 0x81;
    chip.cpu.registers[1] = 0x01;
    CHECK(execute(0x4048) == RP2040_OK && chip.cpu.registers[0] == 0x80); /* EOR */
    CHECK(execute(0x4680) == RP2040_OK && chip.cpu.registers[8] == 0x80); /* MOV r8, r0 */
    CHECK(execute(0x4478) == RP2040_OK && chip.cpu.registers[0] == pc + 0x84); /* ADD r0, pc */
    chip.cpu.registers[1] = pc + 0x101;
    CHECK(execute(0x4788) == RP2040_OK && chip.cpu.registers[REG_PC] == pc + 0x100);
    CHECK(chip.cpu.registers[REG_LR] == pc + 3);
    CHECK(execute(0x4708) == RP2040_OK && chip.cpu.registers[REG_PC] == pc + 0x100);
    CHECK(execute(0x4709) == RP2040_UNSUPPORTED_INSTRUCTION);
    CHECK(chip.cpu.registers[REG_PC] == pc && chip.fault_instruction == 0x4709);

    chip.cpu.carry = true;
    chip.cpu.zero = false;
    CHECK(execute(0xd8fc) == RP2040_OK && chip.cpu.registers[REG_PC] == pc - 4);
    CHECK(execute(0xd9fc) == RP2040_OK && chip.cpu.registers[REG_PC] == pc + 2);
    CHECK(execute(0xde00) == RP2040_UNSUPPORTED_INSTRUCTION);
    CHECK(chip.cpu.registers[REG_PC] == pc && chip.fault_address == pc);
    CHECK(execute(0xf800) == RP2040_UNSUPPORTED_INSTRUCTION);
    CHECK(chip.cpu.registers[REG_PC] == pc);
    return 0;
}

static int test_shift_and_memory(void)
{
    chip.cpu.registers[0] = UINT32_C(0x80000001);
    chip.cpu.carry = true;
    CHECK(execute(0x0001) == RP2040_OK && chip.cpu.carry && chip.cpu.negative);
    CHECK(execute(0x0801) == RP2040_OK && chip.cpu.carry && chip.cpu.zero);
    CHECK(execute(0x1001) == RP2040_OK && chip.cpu.registers[1] == UINT32_MAX);
    chip.cpu.registers[1] = 33;
    CHECK(execute(0x4088) == RP2040_OK && chip.cpu.zero && !chip.cpu.carry);

    chip.cpu.registers[1] = RP2040_SRAM_BASE + 0x100;
    chip.cpu.registers[2] = 2;
    put16(RP2040_SRAM_BASE + 0x102, 0x8081);
    CHECK(execute(0x5688) == RP2040_OK && chip.cpu.registers[0] == UINT32_C(0xffffff81));
    CHECK(execute(0x5e88) == RP2040_OK && chip.cpu.registers[0] == UINT32_C(0xffff8081));
    CHECK(execute(0x5a88) == RP2040_OK && chip.cpu.registers[0] == 0x8081);
    chip.cpu.registers[1] = UINT32_MAX - 3;
    CHECK(execute(0x5e88) == RP2040_UNMAPPED_READ);
    CHECK(chip.fault_address == UINT32_MAX - 1);
    CHECK(chip.cpu.registers[0] == 0x8081 && chip.cpu.registers[REG_PC] == RP2040_SRAM_BASE);
    return 0;
}

static int test_bounded_dispatch(void)
{
    const uint32_t pc = RP2040_SRAM_BASE;
    size_t steps;
    chip.cpu.registers[REG_PC] = pc;
    chip.cpu.registers[1] = pc + 0x100;
    put16(pc, 0x2001);     /* MOVS r0, #1 */
    put16(pc + 2, 0x3002); /* ADDS r0, #2 */
    put16(pc + 4, 0x6008); /* STR r0, [r1] */
    put16(pc + 6, 0xe7fe); /* B . */
    CHECK(rp2040_step_batch(&chip, 8, &steps) == RP2040_OK && steps == 2);
    CHECK(chip.cpu.registers[REG_PC] == pc + 4 && chip.cpu.registers[0] == 3);
    CHECK(rp2040_step_batch(&chip, 8, &steps) == RP2040_OK && steps == 1);
    CHECK(chip.sram[0x100] == 3);
    CHECK(rp2040_step_batch(&chip, 7, &steps) == RP2040_OK && steps == 7);
    CHECK(chip.cpu.registers[REG_PC] == pc + 6);
    put16(pc + 6, 0xde00);
    CHECK(rp2040_step(&chip) == RP2040_UNSUPPORTED_INSTRUCTION);
    return 0;
}

int main(void)
{
    rom[3] = RP2040_SRAM_BASE >> 24;
    rom[4] = 0x01;
    put16(RP2040_SRAM_BASE, 0x2001);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    chip.cpu.registers[REG_PC] = RP2040_SRAM_BASE;

    put16(RP2040_SRAM_BASE, 0x2001);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 1);
    put16(RP2040_SRAM_BASE + 2, 0x2801);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[REG_PC] == RP2040_SRAM_BASE + 4);
    put16(RP2040_SRAM_BASE + 4, 0x3002);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 3);
    put16(RP2040_SRAM_BASE + 6, 0x3801);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[0] == 2);

    chip.cpu.registers[1] = RP2040_SRAM_BASE + 0x100;
    put16(RP2040_SRAM_BASE + 8, 0x6108);
    CHECK(rp2040_step(&chip) == RP2040_OK &&
          chip.sram[0x110] == 2 && chip.sram[0x111] == 0);
    put16(RP2040_SRAM_BASE + 10, 0x690a);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[2] == 2);
    put32(RP2040_SRAM_BASE + 16, UINT32_C(0x12345678));
    put16(RP2040_SRAM_BASE + 12, 0x4b00);
    CHECK(rp2040_step(&chip) == RP2040_OK &&
          chip.cpu.registers[3] == UINT32_C(0x12345678));
    put16(RP2040_SRAM_BASE + 14, 0xe7fe);
    CHECK(rp2040_step(&chip) == RP2040_OK &&
          chip.cpu.registers[REG_PC] == RP2040_SRAM_BASE + 14);
    CHECK(test_shared_prefixes() == 0);
    CHECK(test_shift_and_memory() == 0);
    CHECK(test_bounded_dispatch() == 0);
    return 0;
}
