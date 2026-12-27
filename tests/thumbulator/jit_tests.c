// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"

#include <stdio.h>
#include <string.h>

static uint8_t rom[RP2040_BOOTROM_SIZE];
static rp2040 interpreter;
static rp2040 jit;

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "JIT check failed at %s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static void put16(unsigned address, uint16_t value)
{
    rom[address] = (uint8_t)value;
    rom[address + 1] = (uint8_t)(value >> 8);
}

static void put32(unsigned address, uint32_t value)
{
    put16(address, (uint16_t)value);
    put16(address + 2, (uint16_t)(value >> 16));
}

static int compare_batch(size_t limit, size_t expected_steps)
{
    size_t interpreter_steps = 0, jit_steps = 0;
    rp2040_status interpreter_status, jit_status;
    interpreter_status = rp2040_step_batch(&interpreter, limit, &interpreter_steps);
    jit_status = rp2040_step_batch(&jit, limit, &jit_steps);
    CHECK(interpreter_status == jit_status);
    CHECK(interpreter_status == RP2040_OK);
    if (interpreter_steps != jit_steps)
        fprintf(stderr, "batch step counts interpreter=%zu jit=%zu pcs=%08x/%08x op=%04x/%04x\n",
                interpreter_steps, jit_steps, interpreter.cpu.registers[15], jit.cpu.registers[15],
                interpreter.fault_instruction, jit.fault_instruction);
    CHECK(interpreter_steps == jit_steps);
    CHECK(interpreter_steps == expected_steps);
    CHECK(memcmp(&interpreter.cpu, &jit.cpu, sizeof(interpreter.cpu)) == 0);
    CHECK(interpreter.fault_instruction == jit.fault_instruction);
    CHECK(interpreter.fault_address == jit.fault_address);
    return 0;
}

int main(void)
{
    memset(rom, 0, sizeof(rom));
    put32(0, RP2040_SRAM_BASE + RP2040_SRAM_SIZE);
    put32(4, 0x101);
    put16(0x100, 0x2005); /* MOVS r0, #5 */
    put16(0x102, 0x2100); /* MOVS r1, #0 */
    put16(0x104, 0x4680); /* MOV r8, r0 */
    put16(0x106, 0x4488); /* ADD r8, r1; ends interpreter batch */
    put16(0x108, 0x4602); /* MOV r2, r0 */
    put16(0x10a, 0x2300); /* MOVS r3, #0 */

    CHECK(rp2040_init(&interpreter, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_init(&jit, rom, sizeof(rom)) == RP2040_OK);
    interpreter.cpu.registers[15] = 0x100;
    interpreter.cpu.registers[1] = 7;
    interpreter.cpu.carry = true;
    interpreter.cpu.overflow = true;
    jit.cpu = interpreter.cpu;
    CHECK(rp2040_set_jit_enabled(&jit, true) == RP2040_OK);

    CHECK(compare_batch(6, 3) == 0);
    CHECK(compare_batch(6, 1) == 0);
    CHECK(jit.cpu.registers[0] == 5);
    CHECK(jit.cpu.registers[1] == 0);
    CHECK(jit.cpu.registers[8] == 5);
    CHECK(jit.cpu.zero && !jit.cpu.negative && jit.cpu.carry && jit.cpu.overflow);

    CHECK(compare_batch(6, 6) == 0);
    CHECK(jit.cpu.registers[2] == 5);
    CHECK(jit.cpu.registers[3] == 0);
    CHECK(!jit.cpu.zero && !jit.cpu.negative && jit.cpu.carry && jit.cpu.overflow);

    rp2040_jit_destroy(&jit);
    puts("JIT translated block equivalence passed");
    return 0;
}
