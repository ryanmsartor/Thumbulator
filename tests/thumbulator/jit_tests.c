// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040_internal.h"
#include "jit.h"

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

static int compare_batch(size_t limit, size_t expected_steps, bool expect_jit_translation)
{
    size_t interpreter_steps = 0, jit_steps = 0;
    bool jit_handled = false;
    rp2040_status interpreter_status, jit_status;
    interpreter_status = rp2040_step_batch(&interpreter, limit, &interpreter_steps);
    jit_status = rp2040_jit_step_batch(&jit, limit, &jit_steps, &jit_handled);
    CHECK(jit_handled == expect_jit_translation);
    if (!jit_handled) jit_status = rp2040_step_batch(&jit, limit, &jit_steps);
    CHECK(interpreter_status == jit_status);
    CHECK(interpreter_status == RP2040_OK);
    if (interpreter_steps != jit_steps)
        fprintf(stderr, "batch step counts interpreter=%zu jit=%zu pcs=%08x/%08x op=%04x/%04x\n",
                interpreter_steps, jit_steps, interpreter.cpu.registers[15], jit.cpu.registers[15],
                interpreter.fault_instruction, jit.fault_instruction);
    CHECK(interpreter_steps == jit_steps);
    if (interpreter_steps != expected_steps)
        fprintf(stderr, "expected steps=%zu actual=%zu pc=%08x opcode=%04x\n",
                expected_steps, interpreter_steps, interpreter.cpu.registers[15],
                interpreter.fault_instruction);
    CHECK(interpreter_steps == expected_steps);
    if (memcmp(&interpreter.cpu, &jit.cpu, sizeof(interpreter.cpu)) != 0) {
        unsigned reg;
        for (reg = 0; reg < 16; ++reg)
            if (interpreter.cpu.registers[reg] != jit.cpu.registers[reg])
                fprintf(stderr, "r%u interpreter=%08x jit=%08x\n", reg,
                        interpreter.cpu.registers[reg], jit.cpu.registers[reg]);
        fprintf(stderr, "flags interpreter=%u%u%u%u jit=%u%u%u%u\n",
                interpreter.cpu.negative, interpreter.cpu.zero, interpreter.cpu.carry,
                interpreter.cpu.overflow, jit.cpu.negative, jit.cpu.zero, jit.cpu.carry,
                jit.cpu.overflow);
    }
    CHECK(memcmp(&interpreter.cpu, &jit.cpu, sizeof(interpreter.cpu)) == 0);
    CHECK(interpreter.fault_instruction == jit.fault_instruction);
    CHECK(interpreter.fault_address == jit.fault_address);
    return 0;
}

static int compare_jit_continuation(size_t limit, size_t expected_steps)
{
    size_t jit_steps = 0;
    bool handled = false;
    rp2040_status status = rp2040_jit_step_batch(&jit, limit, &jit_steps, &handled);
    CHECK(status == RP2040_OK && handled && jit_steps == expected_steps);
    for (size_t i = 0; i < jit_steps; ++i) CHECK(rp2040_step(&interpreter) == RP2040_OK);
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
    put16(0x10c, 0x3401); /* ADDS r4, #1 */
    put16(0x10e, 0x2203); /* MOVS r2, #3 */
    put16(0x110, 0x4488); /* terminal high-register ADD */
    put16(0x112, 0x3d01); /* SUBS r5, #1 */
    put16(0x114, 0x2301); /* MOVS r3, #1 */
    put16(0x116, 0x2600); /* MOVS r6, #0 */
    put16(0x118, 0x2c80); /* CMP r4, #0x80 */
    put16(0x11a, 0x1de6); /* ADDS r6, r4, #7 */
    put16(0x11c, 0x1b37); /* SUBS r7, r6, r4 */
    put16(0x11e, 0x2301); /* MOVS r3, #1 */
    put16(0x120, 0x4480); /* terminal high-register ADD */
    put16(0x122, 0x0060); /* LSLS r0, r4, #1 */
    put16(0x124, 0x0021); /* LSLS r1, r4, #0 */
    put16(0x126, 0x0863); /* LSRS r3, r4, #1 */
    put16(0x128, 0x0822); /* LSRS r2, r4, #0 (32) */
    put16(0x12a, 0x1067); /* ASRS r7, r4, #1 */
    put16(0x12c, 0x1025); /* ASRS r5, r4, #0 (32) */
    put16(0x12e, 0x4480); /* terminal high-register ADD */
    put16(0x200, 0x4008); /* ANDS r0, r1 */
    put16(0x202, 0x404a); /* EORS r2, r1 */
    put16(0x204, 0x4282); /* CMP r2, r0 */
    put16(0x206, 0x4480); /* batch boundary */
    put16(0x210, 0x4208); /* TST r0, r1 */
    put16(0x212, 0x460b); /* MOV r3, r1; preserves flags */
    put16(0x214, 0x460c); /* MOV r4, r1; preserves flags */
    put16(0x216, 0x42ca); /* CMN r2, r1 */
    put16(0x218, 0x460d); /* MOV r5, r1; preserves flags */
    put16(0x21a, 0x460e); /* MOV r6, r1; preserves flags */
    put16(0x220, 0x4308); /* ORRS r0, r1 */
    put16(0x222, 0x438a); /* BICS r2, r1 */
    put16(0x224, 0x460b); /* MOV r3, r1; preserves flags */
    put16(0x228, 0x4348); /* MULS r0, r1 */
    put16(0x22a, 0x460b); /* MOV r3, r1; preserves flags */
    put16(0x22c, 0x460c); /* MOV r4, r1; preserves flags */
    put16(0x230, 0x4148); /* ADCS r0, r1 */
    put16(0x232, 0x418a); /* SBCS r2, r1 */
    put16(0x234, 0x40a3); /* LSLS r3, r4 */
    put16(0x236, 0x40e5); /* LSRS r5, r4 */
    put16(0x238, 0x4126); /* ASRS r6, r4 */
    put16(0x23a, 0x41e7); /* RORS r7, r4 */
    put16(0x23c, 0x4248); /* NEGS r0, r1 */
    put16(0x23e, 0x43ca); /* MVNS r2, r1 */
    put16(0x240, 0x4588); /* CMP r8, r1 */
    put16(0x250, 0xa001); /* ADD r0, PC, #4 */
    put16(0x252, 0xa902); /* ADD r1, SP, #8 */
    put16(0x254, 0xb002); /* ADD SP, #8 */
    put16(0x256, 0xb081); /* SUB SP, #4 */
    put16(0x258, 0x469d); /* MOV SP, r3; aligns SP */
    put16(0x25a, 0x4601); /* MOV r1, r0 */
    put16(0x25c, 0x4602); /* MOV r2, r0 */
    put16(0x260, 0xb208); /* SXTH r0, r1 */
    put16(0x262, 0xb24a); /* SXTB r2, r1 */
    put16(0x264, 0xb28b); /* UXTH r3, r1 */
    put16(0x266, 0xb2cc); /* UXTB r4, r1 */
    put16(0x268, 0xba0d); /* REV r5, r1 */
    put16(0x26a, 0xbf00); /* NOP */
    put16(0x26c, 0xba4e); /* REV16 r6, r1 */
    put16(0x26e, 0xbacf); /* REVSH r7, r1 */
    put16(0x270, 0x418a); /* SBCS r2, r1 */
    put16(0x272, 0x4600); /* MOV r0, r0; preserves flags */
    put16(0x274, 0x4600); /* MOV r0, r0; preserves flags */
    put16(0x276, 0xa801); /* ADD r0, SP, #4 */
    put16(0x280, 0xd000); /* BEQ 0x284 */
    put16(0x282, 0xe001); /* B 0x288 */
    put16(0x284, 0x2001); /* MOVS r0, #1 */
    put16(0x286, 0x2002); /* MOVS r0, #2 */
    put16(0x288, 0x2103); /* MOVS r1, #3 */
    put16(0x290, 0x3801); /* SUBS r0, #1 */
    put16(0x292, 0x2800); /* CMP r0, #0 */
    put16(0x294, 0xd1fc); /* BNE 0x290 */
    put16(0x296, 0x4800); /* LDR r0, [PC, #0] */
    put32(0x298, UINT32_C(0x12345678));
    put16(0x2a0, 0x2007); /* MOVS r0, #7 */
    put16(0x2a2, 0xe001); /* B 0x2a8 */
    put16(0x2b0, 0x2100); /* MOVS r1, #0 */
    put16(0x2b2, 0x4600); /* MOV r0, r0 */
    put16(0x2b4, 0xe7f9); /* B 0x2aa */
    put16(0x2c0, 0x4600); /* MOV r0, r0 */
    put16(0x2c2, 0xe001); /* B 0x2c8 */
    put16(0x2c4, 0x4600); /* MOV r0, r0 */
    put16(0x2c6, 0xe000); /* B 0x2ca */
    put16(0x2c8, 0x6848); /* LDR r0, [r1, #4] */
    put16(0x2ca, 0x5889); /* LDR r1, [r1, r2] */
    put16(0x300, 0xf000); /* BL 0x310 */
    put16(0x302, 0xf806);
    put16(0x304, 0x4770); /* BX lr */
    put16(0x310, 0xf7ff); /* BL 0x304 */
    put16(0x312, 0xfff8);
    put16(0x314, 0xf000); /* Invalid BL suffix */
    put16(0x316, 0x0000);
    put16(0x318, 0x4600); /* MOV r0, r0 */
    put16(0x31a, 0xe7f1); /* B 0x300 */
    put16(0x320, 0xb585); /* PUSH {r0,r2,r7,lr} */
    put16(0x322, 0xbd85); /* POP {r0,r2,r7,pc} */
    put16(0x324, 0xc385); /* STM r3!, {r0,r2,r7} */
    put16(0x326, 0xcb85); /* LDM r3!, {r0,r2,r7} */
    put16(0x328, 0xcb09); /* LDM r3, {r0,r3} */
    put16(0x32a, 0xc308); /* Invalid STM with base in list */
    put16(0x32c, 0xb400); /* Empty PUSH */
    put16(0x32e, 0xbd00); /* POP {pc} */
    put16(0x330, 0x4600); /* MOV r0, r0 */
    put16(0x332, 0xe7f5); /* B 0x320 */
    put16(0x334, 0xf3ef); /* MRS prefix with invalid second halfword */
    put16(0x336, 0xd000);
    put16(0x340, 0xf000); /* BL 0x350 */
    put16(0x342, 0xf806);
    put16(0x344, 0x4770); /* BX lr */
    put16(0x350, 0x2001); /* MOVS r0, #1 */
    put16(0x352, 0x2102); /* MOVS r1, #2 */
    put16(0x354, 0x2203); /* MOVS r2, #3 */
    put16(0x356, 0x4800); /* LDR literal */
    put16(0x360, 0xf7ff); /* BL 0x320 */
    put16(0x362, 0xffde);
    put16(0x364, 0x2001); /* MOVS r0, #1 */
    put16(0x366, 0x2102); /* MOVS r1, #2 */
    put16(0x368, 0x2203); /* MOVS r2, #3 */
    put16(0x36a, 0x4800); /* LDR literal */
    put16(0x3a0, 0x4288); /* CMP r0, r1 */
    put16(0x3a2, 0xd100); /* BNE 0x3a6 */
    put16(0x3a4, 0x7000); /* STRB ends the batch */
    put16(0x3a6, 0x7000);
    put16(0x3b0, 0x2000); /* MOVS r0, #0 preserves C and V */
    put16(0x3b2, 0x3001); /* ADDS r0, #1 */
    put16(0x3b4, 0x30ff); /* ADDS r0, #255 */
    put16(0x3b6, 0x2101); /* MOVS r1, #1 */
    put16(0x3b8, 0x0840); /* LSRS r0, r0, #1 */
    put16(0x3ba, 0x1040); /* ASRS r0, r0, #1 */
    put16(0x3bc, 0x2880); /* CMP r0, #0x80 */
    put16(0x3be, 0x3801); /* SUBS r0, #1 */
    put16(0x3c0, 0x0800); /* LSRS r0, r0, #0 (32) */
    put16(0x3c2, 0x1009); /* ASRS r1, r1, #0 (32) */
    put16(0x3c4, 0x2207); /* MOVS r2, #7 */
    put16(0x3c6, 0xe001); /* B 0x3cc */
    put16(0x3cc, 0xe001); /* B 0x3d2 */
    put16(0x3d2, 0x439c); /* BICS r4, r3 */
    put16(0x3d4, 0x4360); /* MULS r0, r4 */
    put16(0x3d6, 0x2309); /* MOVS r3, #9 */
    put16(0x3d8, 0x4798); /* BLX r3 */
    put16(0x3e0, 0x4148); /* ADCS r0, r1 */
    put16(0x3e2, 0x418a); /* SBCS r2, r1 */
    put16(0x3e4, 0x466a); /* MOV r2, SP */
    put16(0x3e6, 0x46be); /* MOV LR, r7 */
    put16(0x3e8, 0x46f4); /* MOV r12, LR */
    put16(0x3ea, 0x46bd); /* MOV SP, r7; aligns SP */
    put16(0x2a8, 0x9001); /* STR r0, [SP, #4] */
    put16(0x2aa, 0x9901); /* LDR r1, [SP, #4] */

    CHECK(rp2040_init(&interpreter, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_init(&jit, rom, sizeof(rom)) == RP2040_OK);
    interpreter.cpu.registers[15] = 0x100;
    interpreter.cpu.registers[1] = 7;
    interpreter.cpu.registers[4] = UINT32_C(0x7fffffff);
    interpreter.cpu.carry = true;
    interpreter.cpu.overflow = true;
    jit.cpu = interpreter.cpu;
    CHECK(rp2040_set_jit_enabled(&jit, true) == RP2040_OK);

    CHECK(compare_batch(6, 3, true) == 0);
    CHECK(compare_batch(6, 1, true) == 0);
    CHECK(jit.cpu.registers[0] == 5);
    CHECK(jit.cpu.registers[1] == 0);
    CHECK(jit.cpu.registers[8] == 5);
    CHECK(jit.cpu.zero && !jit.cpu.negative && jit.cpu.carry && jit.cpu.overflow);

    CHECK(compare_batch(6, 4, true) == 0);
    CHECK(jit.cpu.registers[4] == UINT32_C(0x80000000));
    CHECK(jit.cpu.registers[2] == 3);
    CHECK(jit.cpu.registers[3] == 0);
    CHECK(!jit.cpu.zero && !jit.cpu.negative && !jit.cpu.carry && jit.cpu.overflow);

    CHECK(compare_batch(6, 1, true) == 0);
    CHECK(jit.cpu.registers[8] == 5);

    CHECK(compare_batch(3, 3, true) == 0);
    CHECK(jit.cpu.registers[5] == UINT32_MAX);
    CHECK(jit.cpu.registers[3] == 1);
    CHECK(jit.cpu.registers[6] == 0);
    CHECK(jit.cpu.zero && !jit.cpu.negative && !jit.cpu.carry && !jit.cpu.overflow);

    CHECK(compare_batch(6, 4, true) == 0);
    CHECK(jit.cpu.registers[6] == UINT32_C(0x80000007));
    CHECK(jit.cpu.registers[7] == 7);
    CHECK(jit.cpu.registers[3] == 1);
    CHECK(!jit.cpu.zero && !jit.cpu.negative && jit.cpu.carry && !jit.cpu.overflow);

    CHECK(compare_batch(6, 1, true) == 0);
    CHECK(compare_batch(6, 6, true) == 0);
    CHECK(jit.cpu.registers[0] == 0);
    CHECK(jit.cpu.registers[1] == UINT32_C(0x80000000));
    CHECK(jit.cpu.registers[2] == 0);
    CHECK(jit.cpu.registers[3] == UINT32_C(0x40000000));
    CHECK(jit.cpu.registers[5] == UINT32_MAX);
    CHECK(jit.cpu.registers[7] == UINT32_C(0xc0000000));
    CHECK(!jit.cpu.zero && jit.cpu.negative && jit.cpu.carry && !jit.cpu.overflow);

    /* A budget-limited scan must not prevent a later, longer translation. */
    interpreter.cpu.registers[15] = jit.cpu.registers[15] = 0x100;
    CHECK(compare_batch(2, 2, false) == 0);
    interpreter.cpu.registers[15] = jit.cpu.registers[15] = 0x100;
    CHECK(compare_batch(6, 3, true) == 0);

    /* Invalidation permits translation after the instruction stream changes. */
    interpreter.bootrom[0x136] = jit.bootrom[0x136] = 0x00;
    interpreter.bootrom[0x137] = jit.bootrom[0x137] = 0x48; /* LDR literal */
    interpreter.bootrom[0x132] = jit.bootrom[0x132] = 0x01;
    interpreter.bootrom[0x133] = jit.bootrom[0x133] = 0x20;
    interpreter.bootrom[0x134] = jit.bootrom[0x134] = 0x02;
    interpreter.bootrom[0x135] = jit.bootrom[0x135] = 0x21;
    interpreter.cpu.registers[15] = jit.cpu.registers[15] = 0x132;
    CHECK(compare_batch(6, 2, false) == 0);
    interpreter.bootrom[0x136] = jit.bootrom[0x136] = 0x03;
    interpreter.bootrom[0x137] = jit.bootrom[0x137] = 0x22;
    rp2040_jit_cache_invalidate(&jit);
    interpreter.cpu.registers[15] = jit.cpu.registers[15] = 0x132;
    CHECK(compare_batch(3, 3, true) == 0);

    /* SRAM blocks must be rechecked after guest writes, including middle ops. */
    CHECK(rp2040_write32(&interpreter, RP2040_SRAM_BASE, UINT32_C(0x21022001)) == RP2040_OK);
    CHECK(rp2040_write32(&jit, RP2040_SRAM_BASE, UINT32_C(0x21022001)) == RP2040_OK);
    CHECK(rp2040_write32(&interpreter, RP2040_SRAM_BASE + 4, UINT32_C(0x44802203)) == RP2040_OK);
    CHECK(rp2040_write32(&jit, RP2040_SRAM_BASE + 4, UINT32_C(0x44802203)) == RP2040_OK);
    interpreter.cpu.registers[15] = jit.cpu.registers[15] = RP2040_SRAM_BASE;
    CHECK(compare_batch(6, 3, true) == 0);
    interpreter.cpu.registers[15] = jit.cpu.registers[15] = RP2040_SRAM_BASE;
    CHECK(compare_batch(6, 3, true) == 0); /* cached */
    CHECK(rp2040_write32(&interpreter, RP2040_SRAM_BASE, UINT32_C(0x21092001)) == RP2040_OK);
    CHECK(rp2040_write32(&jit, RP2040_SRAM_BASE, UINT32_C(0x21092001)) == RP2040_OK);
    interpreter.cpu.registers[15] = jit.cpu.registers[15] = RP2040_SRAM_BASE;
    CHECK(compare_batch(6, 3, true) == 0);
    CHECK(jit.cpu.registers[1] == 9);
    CHECK(rp2040_write32(&interpreter, RP2040_SRAM_BASE + 4, UINT32_C(0x44804800)) == RP2040_OK);
    CHECK(rp2040_write32(&jit, RP2040_SRAM_BASE + 4, UINT32_C(0x44804800)) == RP2040_OK);
    interpreter.cpu.registers[15] = jit.cpu.registers[15] = RP2040_SRAM_BASE;
    CHECK(compare_batch(6, 2, false) == 0); /* changed to a non-translatable instruction */

    interpreter.cpu.registers[15] = jit.cpu.registers[15] = 0x200;
    interpreter.cpu.registers[0] = jit.cpu.registers[0] = UINT32_C(0xf000000f);
    interpreter.cpu.registers[1] = jit.cpu.registers[1] = UINT32_C(0x80000003);
    interpreter.cpu.registers[2] = jit.cpu.registers[2] = UINT32_C(0x7fffffff);
    interpreter.cpu.carry = jit.cpu.carry = true;
    interpreter.cpu.overflow = jit.cpu.overflow = true;
    CHECK(compare_batch(6, 3, true) == 0);
    CHECK(jit.cpu.registers[0] == UINT32_C(0x80000003));
    CHECK(jit.cpu.registers[2] == UINT32_C(0xfffffffc));
    CHECK(jit.cpu.carry && !jit.cpu.overflow && !jit.cpu.zero && !jit.cpu.negative);

    /* SBC consumes carry as no-borrow; a clear input carry must borrow one. */
    interpreter.cpu.registers[15] = jit.cpu.registers[15] = 0x270;
    interpreter.cpu.registers[1] = jit.cpu.registers[1] = 0;
    interpreter.cpu.registers[2] = jit.cpu.registers[2] = 0;
    interpreter.cpu.carry = jit.cpu.carry = false;
    CHECK(compare_batch(3, 3, true) == 0);
    CHECK(jit.cpu.registers[2] == UINT32_MAX);
    CHECK(jit.cpu.negative && !jit.cpu.zero && !jit.cpu.carry && !jit.cpu.overflow);

    interpreter.cpu.registers[15] = jit.cpu.registers[15] = 0x276;
    interpreter.cpu.registers[REG_SP] = jit.cpu.registers[REG_SP] = UINT32_C(0x2000);
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(jit.cpu.registers[0] == UINT32_C(0x2004));

    interpreter.cpu.registers[15] = jit.cpu.registers[15] = 0x210;
    interpreter.cpu.registers[0] = jit.cpu.registers[0] = UINT32_MAX;
    interpreter.cpu.registers[1] = jit.cpu.registers[1] = UINT32_C(0x80000000);
    interpreter.cpu.carry = jit.cpu.carry = true;
    interpreter.cpu.overflow = jit.cpu.overflow = true;
    CHECK(compare_batch(3, 3, true) == 0);
    CHECK(jit.cpu.negative && !jit.cpu.zero && jit.cpu.carry && jit.cpu.overflow);
    CHECK(jit.cpu.registers[0] == UINT32_MAX);
    CHECK(jit.cpu.registers[3] == UINT32_C(0x80000000));

    interpreter.cpu.registers[15] = jit.cpu.registers[15] = 0x216;
    interpreter.cpu.registers[1] = jit.cpu.registers[1] = 1;
    interpreter.cpu.registers[2] = jit.cpu.registers[2] = UINT32_C(0x7fffffff);
    interpreter.cpu.carry = jit.cpu.carry = true;
    interpreter.cpu.overflow = jit.cpu.overflow = false;
    CHECK(compare_batch(3, 3, true) == 0);
    CHECK(jit.cpu.negative && !jit.cpu.zero && !jit.cpu.carry && jit.cpu.overflow);
    CHECK(jit.cpu.registers[2] == UINT32_C(0x7fffffff));
    CHECK(jit.cpu.registers[5] == 1);

    interpreter.cpu.registers[15] = jit.cpu.registers[15] = 0x220;
    interpreter.cpu.registers[0] = jit.cpu.registers[0] = UINT32_C(0x80000000);
    interpreter.cpu.registers[1] = jit.cpu.registers[1] = UINT32_C(0x0000000f);
    interpreter.cpu.registers[2] = jit.cpu.registers[2] = UINT32_MAX;
    interpreter.cpu.carry = jit.cpu.carry = true;
    interpreter.cpu.overflow = jit.cpu.overflow = true;
    CHECK(compare_batch(3, 3, true) == 0);
    CHECK(jit.cpu.registers[0] == UINT32_C(0x8000000f));
    CHECK(jit.cpu.registers[2] == UINT32_C(0xfffffff0));
    CHECK(jit.cpu.negative && !jit.cpu.zero && jit.cpu.carry && jit.cpu.overflow);

    interpreter.cpu.registers[15] = jit.cpu.registers[15] = 0x228;
    interpreter.cpu.registers[1] = jit.cpu.registers[1] = UINT32_C(0x80000000);
    interpreter.cpu.carry = jit.cpu.carry = true;
    interpreter.cpu.overflow = jit.cpu.overflow = true;
    CHECK(compare_batch(3, 3, true) == 0);
    CHECK(jit.cpu.registers[0] == UINT32_C(0x80000000));
    CHECK(jit.cpu.negative && !jit.cpu.zero && jit.cpu.carry && jit.cpu.overflow);

    interpreter.cpu.registers[15] = jit.cpu.registers[15] = 0x230;
    interpreter.cpu.registers[0] = jit.cpu.registers[0] = UINT32_C(0x7fffffff);
    interpreter.cpu.registers[1] = jit.cpu.registers[1] = 2;
    interpreter.cpu.registers[2] = jit.cpu.registers[2] = UINT32_C(0xfffffff0);
    interpreter.cpu.registers[4] = jit.cpu.registers[4] = UINT32_C(0x80000009);
    interpreter.cpu.registers[8] = jit.cpu.registers[8] = 2;
    interpreter.cpu.carry = jit.cpu.carry = true;
    interpreter.cpu.overflow = jit.cpu.overflow = false;
    CHECK(compare_batch(8, 8, true) == 0);
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(jit.cpu.registers[0] == UINT32_C(0xfffffffe));
    CHECK(jit.cpu.registers[2] == UINT32_C(0xfffffffd));
    CHECK(jit.cpu.zero && jit.cpu.carry && !jit.cpu.overflow);

    interpreter.cpu.registers[15] = jit.cpu.registers[15] = 0x250;
    interpreter.cpu.registers[REG_SP] = jit.cpu.registers[REG_SP] = UINT32_C(0x2000);
    interpreter.cpu.registers[3] = jit.cpu.registers[3] = UINT32_C(0x200b);
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(jit.cpu.registers[1] == UINT32_C(0x2008));
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(jit.cpu.registers[REG_SP] == UINT32_C(0x2004));
    CHECK(compare_batch(3, 3, true) == 0);
    CHECK(jit.cpu.registers[0] == UINT32_C(0x258));
    CHECK(jit.cpu.registers[REG_SP] == UINT32_C(0x2008));

    interpreter.cpu.registers[15] = jit.cpu.registers[15] = 0x260;
    interpreter.cpu.registers[1] = jit.cpu.registers[1] = UINT32_C(0x80ff80aa);
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(jit.cpu.registers[0] == UINT32_C(0xffff80aa));
    CHECK(jit.cpu.registers[2] == UINT32_C(0xffffffaa));
    CHECK(jit.cpu.registers[3] == UINT32_C(0x000080aa));
    CHECK(jit.cpu.registers[4] == UINT32_C(0x000000aa));
    CHECK(jit.cpu.registers[5] == UINT32_C(0xaa80ff80));
    CHECK(jit.cpu.registers[6] == UINT32_C(0xff80aa80));
    CHECK(jit.cpu.registers[7] == UINT32_C(0xffffaa80));

#if THUMBULATOR_JIT_EARLY_REJECT
    /* Follow standalone branches within the interpreter's batch budget. */
    for (unsigned taken = 0; taken < 2; ++taken) {
        interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = 0x280;
        interpreter.cpu.zero = jit.cpu.zero = taken != 0;
        CHECK(compare_batch(3, 3, false) == 0);
        CHECK(jit.cpu.registers[REG_PC] == (taken ? 0x288u : 0x28au));
    }
#endif

    /* CMP must publish all four flags before either branch outcome. */
    const uint32_t comparisons[][2] = {
        { 0, 0 }, { 0, 1 }, { UINT32_C(0x80000000), 1 },
        { UINT32_C(0x7fffffff), UINT32_MAX }, { UINT32_MAX, 1 }
    };
    for (unsigned i = 0; i < sizeof(comparisons) / sizeof(comparisons[0]); ++i) {
        interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = 0x3a0;
        interpreter.cpu.registers[0] = jit.cpu.registers[0] = comparisons[i][0];
        interpreter.cpu.registers[1] = jit.cpu.registers[1] = comparisons[i][1];
        CHECK(compare_batch(3, 2, true) == 0);
    }

    /* Two iterations fit in seven steps. The last iteration exits the loop. */
    interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = 0x290;
    interpreter.cpu.registers[0] = jit.cpu.registers[0] = 3;
    size_t steps;
    bool handled;
    CHECK(rp2040_jit_step_batch(&jit, 7, &steps, &handled) == RP2040_OK && handled);
    CHECK(steps == 6 && jit.cpu.registers[REG_PC] == 0x290);
    CHECK(rp2040_step_batch(&interpreter, 6, &steps) == RP2040_OK && steps == 6);
    CHECK(memcmp(&interpreter.cpu, &jit.cpu, sizeof(jit.cpu)) == 0);
    CHECK(compare_batch(3, 3, true) == 0);
    CHECK(jit.cpu.registers[REG_PC] == 0x296 && jit.cpu.registers[0] == 0);
    jit.cpu.registers[REG_PC] = 0x290;
    jit.cpu.registers[0] = 1;
    CHECK(rp2040_jit_step_batch(&jit, 4, &steps, &handled) == RP2040_OK && handled);
    CHECK(steps == 4 && jit.cpu.registers[REG_PC] == 0x298 && jit.fault_instruction == 0x4800);
    CHECK(jit.cpu.registers[0] == UINT32_C(0x12345678));
    CHECK(rp2040_step_batch(&interpreter, 1, &steps) == RP2040_OK && steps == 1);

    interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = 0x300;
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(jit.cpu.registers[REG_PC] == 0x310 && jit.cpu.registers[REG_LR] == 0x305);
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(jit.cpu.registers[REG_PC] == 0x304 && jit.cpu.registers[REG_LR] == 0x315);
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(jit.cpu.registers[REG_PC] == 0x314);

    /* MOVS immediate preserves C/V; ADDS immediate updates NZCV. */
    interpreter.cpu = jit.cpu;
    interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = 0x3b0;
    interpreter.cpu.registers[0] = jit.cpu.registers[0] = UINT32_C(0x7fffffff);
    interpreter.cpu.carry = jit.cpu.carry = true;
    interpreter.cpu.overflow = jit.cpu.overflow = true;
    CHECK(compare_batch(4, 4, true) == 0);
    CHECK(jit.cpu.registers[0] == UINT32_C(0x100));
    CHECK(jit.cpu.registers[1] == 1);
    CHECK(!jit.cpu.carry && !jit.cpu.overflow && !jit.cpu.negative && !jit.cpu.zero);
    CHECK(compare_batch(6, 6, true) == 0);
    CHECK(jit.cpu.registers[0] == 0 && jit.cpu.registers[1] == 0);
    CHECK(!jit.cpu.negative && jit.cpu.zero && !jit.cpu.carry && !jit.cpu.overflow);
    interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = 0x3c4;
    interpreter.cpu.registers[0] = jit.cpu.registers[0] = 3;
    interpreter.cpu.registers[3] = jit.cpu.registers[3] = 0x0f;
    interpreter.cpu.registers[4] = jit.cpu.registers[4] = 0xff;
    CHECK(compare_batch(6, 6, true) == 0);
    CHECK(jit.cpu.registers[0] == 720 && jit.cpu.registers[2] == 7);
    CHECK(jit.cpu.registers[3] == 9 && jit.cpu.registers[4] == 0xf0);
    CHECK(jit.cpu.registers[REG_PC] == 0x3d8);
    interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = 0x3d8;
    interpreter.cpu.registers[3] = jit.cpu.registers[3] = 0x3e1;
    CHECK(compare_batch(1, 1, true) == 0);
    CHECK(jit.cpu.registers[REG_PC] == 0x3e0 && jit.cpu.registers[REG_LR] == 0x3db);
    interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = 0x3d8;
    interpreter.cpu.registers[3] = jit.cpu.registers[3] = 0x3e1;
    interpreter.cpu.registers[0] = jit.cpu.registers[0] = UINT32_C(0x7fffffff);
    interpreter.cpu.registers[1] = jit.cpu.registers[1] = 0;
    interpreter.cpu.registers[2] = jit.cpu.registers[2] = UINT32_C(0x80000000);
    interpreter.cpu.registers[7] = jit.cpu.registers[7] = 0x1237;
    interpreter.cpu.registers[REG_SP] = jit.cpu.registers[REG_SP] = UINT32_C(0x20042003);
    interpreter.cpu.carry = jit.cpu.carry = true;
    interpreter.cpu.overflow = jit.cpu.overflow = false;
    {
        size_t jit_steps = 0;
        bool handled = false;
        CHECK(rp2040_jit_step_batch(&jit, 7, &jit_steps, &handled) == RP2040_OK && handled);
        CHECK(jit_steps == 7);
        for (unsigned i = 0; i < 7; ++i) CHECK(rp2040_step(&interpreter) == RP2040_OK);
        CHECK(memcmp(&interpreter.cpu, &jit.cpu, sizeof(jit.cpu)) == 0);
    }
    CHECK(jit.cpu.registers[0] == UINT32_C(0x80000000));
    CHECK(!jit.cpu.zero && !jit.cpu.negative);
    CHECK(jit.cpu.carry && jit.cpu.overflow && jit.cpu.registers[REG_PC] == 0x3ec);
    CHECK(jit.cpu.registers[2] == UINT32_C(0x20042003));
    CHECK(jit.cpu.registers[12] == 0x1237 && jit.cpu.registers[REG_LR] == 0x1237);
    CHECK(jit.cpu.registers[REG_SP] == 0x1234);
    jit.cpu.registers[REG_PC] = 0x314;
    CHECK(rp2040_jit_step_batch(&jit, 4, &steps, &handled) == RP2040_OK && !handled);
    jit.cpu.registers[REG_PC] = 0x334;
    CHECK(rp2040_jit_step_batch(&jit, 4, &steps, &handled) == RP2040_OK && !handled);
    jit.cpu.registers[REG_PC] = 0x304;
    jit.cpu.registers[REG_LR] = 0x310;
    CHECK(rp2040_jit_step_batch(&jit, 4, &steps, &handled) == RP2040_OK && !handled);
    jit.cpu.active_exception = 1;
    jit.cpu.registers[REG_LR] = UINT32_C(0xfffffff9);
    CHECK(rp2040_jit_step_batch(&jit, 4, &steps, &handled) == RP2040_OK && !handled);
    jit.cpu = interpreter.cpu;
    jit.cpu.registers[REG_PC] = 0x318;
    CHECK(rp2040_jit_step_batch(&jit, 3, &steps, &handled) == RP2040_OK && handled);
    CHECK(steps == 3 && jit.cpu.registers[REG_PC] == 0x310 && jit.cpu.registers[REG_LR] == 0x305);

    jit.cpu.registers[REG_PC] = 0x300;
    CHECK(rp2040_jit_step_batch(&jit, 4, &steps, &handled) == RP2040_OK && handled);
    CHECK(steps == 3 && jit.cpu.registers[REG_PC] == 0x314 && jit.fault_instruction == 0x4770);

    /* A cached destination is eligible only when the complete block fits. */
    jit.cpu.registers[REG_PC] = 0x350;
    CHECK(rp2040_jit_step_batch(&jit, 3, &steps, &handled) == RP2040_OK && handled);
    jit.cpu.registers[REG_PC] = 0x340;
    jit.cpu.registers[0] = 0;
    CHECK(rp2040_jit_step_batch(&jit, 3, &steps, &handled) == RP2040_OK && handled);
    CHECK(steps == 1 && jit.cpu.registers[REG_PC] == 0x350 && jit.cpu.registers[0] == 0);
    jit.cpu.registers[REG_PC] = 0x340;
    CHECK(rp2040_jit_step_batch(&jit, 4, &steps, &handled) == RP2040_OK && handled);
    CHECK(steps == 4 && jit.cpu.registers[REG_PC] == 0x356 && jit.cpu.registers[REG_LR] == 0x345);
    CHECK(jit.fault_instruction == 0x2203 && jit.cpu.registers[0] == 1);
    jit.cpu.registers[REG_PC] = 0x344;
    jit.cpu.registers[REG_LR] = 0x351;
    jit.cpu.registers[0] = 0;
    CHECK(rp2040_jit_step_batch(&jit, 4, &steps, &handled) == RP2040_OK && handled);
    CHECK(steps == 4 && jit.cpu.registers[REG_PC] == 0x356 && jit.cpu.registers[0] == 1);

    const uint32_t top = RP2040_SRAM_BASE + RP2040_SRAM_SIZE;
    jit.cpu.registers[REG_PC] = 0x320;
    jit.cpu.registers[REG_SP] = top;
    jit.cpu.registers[REG_LR] = 0x325;
    jit.cpu.registers[0] = 11;
    jit.cpu.registers[2] = 22;
    jit.cpu.registers[7] = 77;
    interpreter.cpu = jit.cpu;
    CHECK(compare_batch(4, 1, true) == 0);
    CHECK(jit.cpu.registers[REG_SP] == top - 16);
    CHECK(memcmp(&jit.sram[RP2040_SRAM_SIZE - 16], &interpreter.sram[RP2040_SRAM_SIZE - 16], 16) == 0);
    jit.cpu.registers[0] = interpreter.cpu.registers[0] = 0;
    CHECK(compare_batch(4, 1, true) == 0);
    CHECK(jit.cpu.registers[REG_PC] == 0x324 && jit.cpu.registers[0] == 11);
    CHECK(jit.cpu.registers[REG_SP] == top);
    jit.cpu.registers[3] = interpreter.cpu.registers[3] = top - 12;
    CHECK(compare_batch(4, 1, true) == 0);
    CHECK(jit.cpu.registers[3] == top);
    CHECK(memcmp(&jit.sram[RP2040_SRAM_SIZE - 12], &interpreter.sram[RP2040_SRAM_SIZE - 12], 12) == 0);
    jit.cpu.registers[3] = interpreter.cpu.registers[3] = top - 12;
    jit.cpu.registers[7] = interpreter.cpu.registers[7] = 0;
    CHECK(compare_batch(4, 1, true) == 0);
    CHECK(jit.cpu.registers[7] == 77 && jit.cpu.registers[3] == top);
    jit.cpu.registers[3] = interpreter.cpu.registers[3] = top - 12;
    CHECK(compare_batch(4, 1, true) == 0);
    CHECK(jit.cpu.registers[3] == 22);
    jit.cpu.registers[REG_PC] = 0x330;
    CHECK(rp2040_jit_step_batch(&jit, 3, &steps, &handled) == RP2040_OK && handled);
    CHECK(steps == 3 && jit.cpu.registers[REG_SP] == top - 16 && jit.fault_instruction == 0xb585);

    /* A call can push LR, pop PC and resume in a cached caller. */
    jit.cpu.registers[REG_SP] = top;
    jit.cpu.registers[REG_PC] = 0x364;
    CHECK(rp2040_jit_step_batch(&jit, 3, &steps, &handled) == RP2040_OK && handled);
    jit.cpu.registers[REG_PC] = 0x360;
    CHECK(rp2040_jit_step_batch(&jit, 6, &steps, &handled) == RP2040_OK && handled);
    CHECK(steps == 6 && jit.cpu.registers[REG_PC] == 0x36a && jit.cpu.registers[REG_SP] == top);
    CHECK(jit.cpu.registers[REG_LR] == 0x365 && jit.fault_instruction == 0x2203);
    jit.cpu.registers[REG_PC] = 0x360;
    CHECK(rp2040_jit_step_batch(&jit, 2, &steps, &handled) == RP2040_OK && handled);
    CHECK(steps == 2 && jit.cpu.registers[REG_PC] == 0x322 && jit.cpu.registers[REG_SP] == top - 16);

    /* Reject the whole operation before a fault or exception return. */
    jit.cpu.registers[REG_SP] = top - 4;
    jit.cpu.active_exception = 1;
    rp2040_write_le32(&jit.sram[RP2040_SRAM_SIZE - 4], UINT32_C(0xfffffff9));
    jit.cpu.registers[3] = top - 4;
    const unsigned rejected[] = { 0x322, 0x324, 0x326, 0x32a, 0x32c, 0x32e };
    for (unsigned i = 0; i < sizeof(rejected) / sizeof(rejected[0]); ++i) {
        jit.cpu.registers[REG_PC] = rejected[i];
        rp2040_cpu before = jit.cpu;
        CHECK(rp2040_jit_step_batch(&jit, 4, &steps, &handled) == RP2040_OK && !handled);
        CHECK(memcmp(&before, &jit.cpu, sizeof(before)) == 0);
        CHECK(rp2040_read_le32(&jit.sram[RP2040_SRAM_SIZE - 4]) == UINT32_C(0xfffffff9));
    }
    jit.cpu.active_exception = 0;

    /* A branch can finish its stack transfer within the remaining budget. */
    jit.cpu.registers[REG_SP] = RP2040_SRAM_BASE + RP2040_SRAM_SIZE - 8;
    jit.cpu.registers[REG_PC] = 0x2a0;
    CHECK(rp2040_jit_step_batch(&jit, 3, &steps, &handled) == RP2040_OK && handled);
    CHECK(steps == 3 && jit.cpu.registers[REG_PC] == 0x2aa && jit.fault_instruction == 0x9001);
    jit.cpu.registers[REG_PC] = 0x2b0;
    CHECK(rp2040_jit_step_batch(&jit, 4, &steps, &handled) == RP2040_OK && handled);
    CHECK(steps == 4 && jit.cpu.registers[1] == 7 && jit.fault_instruction == 0x9901);
    jit.cpu.registers[REG_PC] = 0x2b0;
    CHECK(rp2040_jit_step_batch(&jit, 3, &steps, &handled) == RP2040_OK && handled);
    CHECK(steps == 3 && jit.cpu.registers[REG_PC] == 0x2aa && jit.cpu.registers[1] == 0);
    const uint32_t invalid_sp[] = { RP2040_SRAM_BASE + 1, RP2040_SRAM_BASE + RP2040_SRAM_SIZE - 4,
                                    UINT32_C(0x40000000) };
    for (unsigned i = 0; i < 3; ++i) {
        jit.cpu.registers[REG_PC] = 0x2b0;
        jit.cpu.registers[REG_SP] = invalid_sp[i];
        CHECK(rp2040_jit_step_batch(&jit, 4, &steps, &handled) == RP2040_OK && handled);
        CHECK(steps == 3 && jit.cpu.registers[REG_PC] == 0x2aa && jit.fault_instruction == 0xe7f9);
    }

    /* Follow consecutive validated word loads after a branch, up to budget. */
    jit.cpu.registers[REG_PC] = 0x2c0;
    jit.cpu.registers[1] = RP2040_SRAM_BASE;
    jit.cpu.registers[2] = 4;
    rp2040_write_le32(&jit.sram[4], UINT32_C(0x12345678));
    rp2040_write_le32(&interpreter.sram[4], UINT32_C(0x12345678));
    interpreter.cpu = jit.cpu;
    CHECK(rp2040_jit_step_batch(&jit, 4, &steps, &handled) == RP2040_OK && handled);
    CHECK(steps == 4 && jit.cpu.registers[REG_PC] == 0x2cc);
    for (unsigned i = 0; i < 4; ++i) CHECK(rp2040_step(&interpreter) == RP2040_OK);
    CHECK(memcmp(&interpreter.cpu, &jit.cpu, sizeof(jit.cpu)) == 0);
    CHECK(jit.cpu.registers[0] == UINT32_C(0x12345678));
    CHECK(jit.cpu.registers[1] == UINT32_C(0x12345678));

    /* Peripheral loads still stop before accessing the bus. */
    jit.cpu.registers[REG_PC] = 0x2c0;
    jit.cpu.registers[1] = RP2040_TIMER_BASE;
    CHECK(rp2040_jit_step_batch(&jit, 4, &steps, &handled) == RP2040_OK && handled);
    CHECK(steps == 2 && jit.cpu.registers[REG_PC] == 0x2c8);

    /* Only immediate word loads allow unaligned SRAM. The indexed form
     * aliases the base and destination, so compute the address first. */
    jit.cpu.registers[REG_PC] = 0x2c0;
    jit.cpu.registers[1] = RP2040_SRAM_BASE + 1;
    rp2040_write_le32(&jit.sram[5], UINT32_C(0x12345678));
    CHECK(rp2040_jit_step_batch(&jit, 3, &steps, &handled) == RP2040_OK && handled);
    CHECK(steps == 3 && jit.cpu.registers[0] == UINT32_C(0x12345678));
    jit.cpu.registers[REG_PC] = 0x2c4;
    jit.cpu.registers[2] = 4;
    CHECK(rp2040_jit_step_batch(&jit, 3, &steps, &handled) == RP2040_OK && handled);
    CHECK(steps == 2 && jit.cpu.registers[REG_PC] == 0x2ca);
    CHECK(jit.cpu.registers[1] == RP2040_SRAM_BASE + 1);

    /* A short budget must not blacklist a longer block. A flash rewrite
     * must also clear a cached rejection at the same address. */
    {
        static uint8_t flash[RP2040_FLASH_SIZE] = { 1, 0x20, 2, 0x21, 3, 0x22, 0, 0x48 };
        bool handled;
        size_t steps;
        jit.flash.image = flash;
        jit.cpu.registers[REG_PC] = 0x2c4;
        jit.cpu.registers[1] = RP2040_XIP_BASE;
        jit.flash.xip_read_ready = false;
        CHECK(rp2040_jit_step_batch(&jit, 3, &steps, &handled) == RP2040_OK && handled);
        CHECK(steps == 2 && jit.cpu.registers[1] == RP2040_XIP_BASE);
        jit.flash.xip_read_ready = true;
        /* A literal at a halfword PC uses the aligned PC plus four. */
        flash[0x10] = 0x00; flash[0x11] = 0x46; /* MOV r0, r0 */
        flash[0x12] = 0x00; flash[0x13] = 0xe0; /* B +0 */
        flash[0x16] = 0x01; flash[0x17] = 0x49; /* LDR r1, [PC, #4] */
        rp2040_write_le32(&flash[0x1c], UINT32_C(0x87654321));
        jit.cpu.registers[REG_PC] = RP2040_XIP_BASE + 0x10;
        CHECK(rp2040_jit_step_batch(&jit, 3, &steps, &handled) == RP2040_OK && handled);
        CHECK(steps == 3 && jit.cpu.registers[1] == UINT32_C(0x87654321));
        jit.cpu.registers[1] = RP2040_XIP_BASE;
        jit.cpu.registers[REG_PC] = 0x2c4;
        CHECK(rp2040_jit_step_batch(&jit, 3, &steps, &handled) == RP2040_OK && handled);
        CHECK(steps == 3 && jit.cpu.registers[1] == UINT32_C(0x48002203));
        jit.cpu.registers[REG_PC] = RP2040_XIP_BASE;
        CHECK(rp2040_jit_step_batch(&jit, 2, &steps, &handled) == RP2040_OK && !handled);
        CHECK(rp2040_jit_step_batch(&jit, 3, &steps, &handled) == RP2040_OK && handled);
        CHECK(steps == 3 && jit.cpu.registers[2] == 3);
        jit.cpu.registers[REG_PC] = RP2040_XIP_BASE + 2;
        CHECK(rp2040_jit_step_batch(&jit, 4, &steps, &handled) == RP2040_OK && !handled);
        flash[7] = 0x23;
        rp2040_jit_cache_invalidate(&jit);
        CHECK(rp2040_jit_step_batch(&jit, 3, &steps, &handled) == RP2040_OK && handled);
        CHECK(steps == 3 && jit.cpu.registers[3] == 0);

        /* Safe LDMIA reads may continue directly from ready XIP flash. */
        flash[0x20] = 0x78; flash[0x21] = 0xc9; /* LDMIA r1!, {r3-r6} */
        rp2040_write_le32(&flash[0x100], UINT32_C(0x11112222));
        rp2040_write_le32(&flash[0x104], UINT32_C(0x33334444));
        rp2040_write_le32(&flash[0x108], UINT32_C(0x55556666));
        rp2040_write_le32(&flash[0x10c], UINT32_C(0x77778888));
        interpreter.flash.image = flash;
        interpreter.flash.xip_read_ready = true;
        jit.cpu = interpreter.cpu;
        jit.cpu.active_exception = interpreter.cpu.active_exception = 0;
        jit.cpu.registers[REG_PC] = RP2040_XIP_BASE + 0x20;
        jit.cpu.registers[1] = RP2040_XIP_BASE + 0x100;
        interpreter.cpu = jit.cpu;
        CHECK(compare_batch(1, 1, true) == 0);
        CHECK(jit.cpu.registers[1] == RP2040_XIP_BASE + 0x110);
        CHECK(jit.cpu.registers[3] == UINT32_C(0x11112222));
        CHECK(jit.cpu.registers[4] == UINT32_C(0x33334444));
        CHECK(jit.cpu.registers[5] == UINT32_C(0x55556666));
        CHECK(jit.cpu.registers[6] == UINT32_C(0x77778888));
    }

    /* Calls may continue into SRAM; cached code is rechecked after a write. */
    interpreter.bootrom[0x3ec] = jit.bootrom[0x3ec] = 0x98;
    interpreter.bootrom[0x3ed] = jit.bootrom[0x3ed] = 0x47; /* BLX r3 */
    CHECK(rp2040_write16(&interpreter, RP2040_SRAM_BASE + 0x100, 0x2407) == RP2040_OK);
    CHECK(rp2040_write16(&jit, RP2040_SRAM_BASE + 0x100, 0x2407) == RP2040_OK);
    CHECK(rp2040_write16(&interpreter, RP2040_SRAM_BASE + 0x102, 0x2508) == RP2040_OK);
    CHECK(rp2040_write16(&jit, RP2040_SRAM_BASE + 0x102, 0x2508) == RP2040_OK);
    CHECK(rp2040_write16(&interpreter, RP2040_SRAM_BASE + 0x104, 0x2609) == RP2040_OK);
    CHECK(rp2040_write16(&jit, RP2040_SRAM_BASE + 0x104, 0x2609) == RP2040_OK);
    interpreter.cpu = jit.cpu;
    interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = 0x3ec;
    interpreter.cpu.registers[3] = jit.cpu.registers[3] = RP2040_SRAM_BASE + 0x101;
    {
        size_t jit_steps = 0;
        bool handled = false;
        CHECK(rp2040_jit_step_batch(&jit, 4, &jit_steps, &handled) == RP2040_OK && handled);
        CHECK(jit_steps == 4);
        for (unsigned i = 0; i < 4; ++i) CHECK(rp2040_step(&interpreter) == RP2040_OK);
        CHECK(memcmp(&interpreter.cpu, &jit.cpu, sizeof(jit.cpu)) == 0);
    }
    CHECK(jit.cpu.registers[4] == 7 && jit.cpu.registers[5] == 8 && jit.cpu.registers[6] == 9);
    interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = RP2040_SRAM_BASE + 0x100;
    CHECK(compare_batch(3, 3, true) == 0); /* Cache the SRAM block. */
    interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = 0x3ec;
    {
        size_t jit_steps = 0;
        bool handled = false;
        CHECK(rp2040_jit_step_batch(&jit, 4, &jit_steps, &handled) == RP2040_OK && handled);
        CHECK(jit_steps == 4);
        for (unsigned i = 0; i < 4; ++i) CHECK(rp2040_step(&interpreter) == RP2040_OK);
        CHECK(memcmp(&interpreter.cpu, &jit.cpu, sizeof(jit.cpu)) == 0);
    }
    CHECK(rp2040_write16(&interpreter, RP2040_SRAM_BASE + 0x102, 0x250a) == RP2040_OK);
    CHECK(rp2040_write16(&jit, RP2040_SRAM_BASE + 0x102, 0x250a) == RP2040_OK);
    interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = 0x3ec;
    {
        size_t jit_steps = 0;
        bool handled = false;
        CHECK(rp2040_jit_step_batch(&jit, 4, &jit_steps, &handled) == RP2040_OK && handled);
        CHECK(jit_steps == 4);
        for (unsigned i = 0; i < 4; ++i) CHECK(rp2040_step(&interpreter) == RP2040_OK);
        CHECK(memcmp(&interpreter.cpu, &jit.cpu, sizeof(jit.cpu)) == 0);
    }
    CHECK(jit.cpu.registers[5] == 10);
    /* Chain through an immediate word store and indexed halfword loads. */
    interpreter.bootrom[0x400] = jit.bootrom[0x400] = 0x00; /* MOV r0, r0 */
    interpreter.bootrom[0x401] = jit.bootrom[0x401] = 0x46;
    interpreter.bootrom[0x402] = jit.bootrom[0x402] = 0xff; /* B 0x404 */
    interpreter.bootrom[0x403] = jit.bootrom[0x403] = 0xe7;
    interpreter.bootrom[0x404] = jit.bootrom[0x404] = 0x61; /* STR r1, [r4, #4] */
    interpreter.bootrom[0x405] = jit.bootrom[0x405] = 0x60;
    interpreter.bootrom[0x406] = jit.bootrom[0x406] = 0x9b; /* LDRH r3, [r3, r6] */
    interpreter.bootrom[0x407] = jit.bootrom[0x407] = 0x5b;
    interpreter.cpu = jit.cpu;
    interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = 0x400;
    interpreter.cpu.registers[4] = jit.cpu.registers[4] = RP2040_SRAM_BASE + 0x200;
    interpreter.cpu.registers[1] = jit.cpu.registers[1] = UINT32_C(0x12348001);
    interpreter.cpu.registers[3] = jit.cpu.registers[3] = RP2040_SRAM_BASE + 0x200;
    interpreter.cpu.registers[6] = jit.cpu.registers[6] = 4;
    {
        size_t jit_steps = 0;
        bool handled = false;
        CHECK(rp2040_jit_step_batch(&jit, 4, &jit_steps, &handled) == RP2040_OK && handled);
        CHECK(jit_steps == 4);
        for (unsigned i = 0; i < 4; ++i) CHECK(rp2040_step(&interpreter) == RP2040_OK);
        CHECK(memcmp(&interpreter.cpu, &jit.cpu, sizeof(jit.cpu)) == 0);
        CHECK(memcmp(&interpreter.sram[0x204], &jit.sram[0x204], 4) == 0);
        CHECK(jit.cpu.registers[3] == UINT32_C(0x8001));
    }
    /* STRH immediate and STR indexed continue only for aligned SRAM. */
    interpreter.bootrom[0x404] = jit.bootrom[0x404] = 0xe2;
    interpreter.bootrom[0x405] = jit.bootrom[0x405] = 0x80; /* STRH r2, [r4, #6] */
    interpreter.bootrom[0x406] = jit.bootrom[0x406] = 0x9d;
    interpreter.bootrom[0x407] = jit.bootrom[0x407] = 0x50; /* STR r5, [r3, r2] */
    interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = 0x400;
    interpreter.cpu.registers[4] = jit.cpu.registers[4] = RP2040_SRAM_BASE + 0x200;
    interpreter.cpu.registers[3] = jit.cpu.registers[3] = RP2040_SRAM_BASE + 0x200;
    interpreter.cpu.registers[2] = jit.cpu.registers[2] = 4;
    interpreter.cpu.registers[5] = jit.cpu.registers[5] = UINT32_C(0x12345678);
    {
        size_t jit_steps = 0;
        bool handled = false;
        CHECK(rp2040_jit_step_batch(&jit, 4, &jit_steps, &handled) == RP2040_OK && handled);
        CHECK(jit_steps == 4);
        for (unsigned i = 0; i < 4; ++i) CHECK(rp2040_step(&interpreter) == RP2040_OK);
        CHECK(memcmp(&interpreter.cpu, &jit.cpu, sizeof(jit.cpu)) == 0);
        CHECK(memcmp(&interpreter.sram[0x200], &jit.sram[0x200], 12) == 0);
        CHECK(rp2040_read_le32(&jit.sram[0x204]) == UINT32_C(0x12345678));
        jit.cpu.registers[REG_PC] = 0x400;
        jit.cpu.registers[4] = RP2040_SRAM_BASE + 0x201;
        CHECK(rp2040_jit_step_batch(&jit, 4, &jit_steps, &handled) == RP2040_OK && handled);
        CHECK(jit_steps == 2 && jit.cpu.registers[REG_PC] == 0x404);
    }
    interpreter.bootrom[0x40a] = jit.bootrom[0x40a] = 0x01;
    interpreter.bootrom[0x40b] = jit.bootrom[0x40b] = 0x20; /* MOVS r0, #1 */
    interpreter.bootrom[0x40c] = jit.bootrom[0x40c] = 0x00;
    interpreter.bootrom[0x40d] = jit.bootrom[0x40d] = 0xe0; /* B 0x410 */
    interpreter.bootrom[0x410] = jit.bootrom[0x410] = 0x93;
    interpreter.bootrom[0x411] = jit.bootrom[0x411] = 0x6f; /* LDR r3, [r2, #120] */
    interpreter.bootrom[0x412] = jit.bootrom[0x412] = 0x12;
    interpreter.bootrom[0x413] = jit.bootrom[0x413] = 0x68; /* LDR r2, [r2, #0] */
    interpreter.peripherals.divider.cycles_remaining = 0;
    interpreter.peripherals.divider.dirty = true;
    jit.peripherals.divider.cycles_remaining = 0;
    jit.peripherals.divider.dirty = true;
    interpreter.cpu = jit.cpu;
    interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = 0x40a;
    interpreter.cpu.registers[2] = jit.cpu.registers[2] = RP2040_SIO_BASE;
    {
        size_t jit_steps = 0;
        bool handled = false;
        CHECK(rp2040_jit_step_batch(&jit, 4, &jit_steps, &handled) == RP2040_OK && handled);
        CHECK(jit_steps == 4);
        for (unsigned i = 0; i < 4; ++i) CHECK(rp2040_step(&interpreter) == RP2040_OK);
        CHECK(memcmp(&interpreter.cpu, &jit.cpu, sizeof(jit.cpu)) == 0);
    }
    CHECK(jit.cpu.registers[3] == 3 && jit.cpu.registers[2] == 0);

    /* Continue through MRS PRIMASK and the three supported Thumb-2 barriers. */
    put16(0x420, 0x2000); /* MOVS r0, #0 */
    put16(0x422, 0xe000); /* B 0x426 */
    put16(0x424, 0xbf00); /* skipped NOP */
    put16(0x426, 0xf3ef); /* MRS r0, PRIMASK */
    put16(0x428, 0x8010);
    put16(0x42a, 0xf3bf); /* DMB */
    put16(0x42c, 0x8f5f);
    put16(0x42e, 0xf3bf); /* DSB */
    put16(0x430, 0x8f4f);
    put16(0x432, 0xf3bf); /* ISB */
    put16(0x434, 0x8f6f);
    memcpy(interpreter.bootrom + 0x420, rom + 0x420, 0x16);
    memcpy(jit.bootrom + 0x420, rom + 0x420, 0x16);
    interpreter.cpu = jit.cpu;
    interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = 0x420;
    interpreter.cpu.primask = jit.cpu.primask = true;
    CHECK(compare_jit_continuation(6, 6) == 0);
    CHECK(jit.cpu.registers[0] == 1 && jit.cpu.registers[REG_PC] == 0x436);

    /* MRS IPSR must copy the active exception value and preserve the batch. */
    put16(0x440, 0x2000); /* MOVS r0, #0 */
    put16(0x442, 0xe000); /* B 0x446 */
    put16(0x444, 0xbf00); /* skipped NOP */
    put16(0x446, 0xf3ef); /* MRS r1, IPSR */
    put16(0x448, 0x8105);
    memcpy(interpreter.bootrom + 0x420, rom + 0x420, 0x2a);
    memcpy(jit.bootrom + 0x420, rom + 0x420, 0x2a);
    interpreter.cpu = jit.cpu;
    interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = 0x440;
    interpreter.cpu.active_exception = jit.cpu.active_exception = 11;
    CHECK(compare_jit_continuation(3, 3) == 0);
    CHECK(jit.cpu.registers[1] == 11 && jit.cpu.registers[REG_PC] == 0x44a);

    /* MOV PC, Rm continues at the validated Thumb target. */
    put16(0x450, 0x2000); /* MOVS r0, #0 */
    put16(0x452, 0xe000); /* B 0x456 */
    put16(0x454, 0xbf00); /* skipped NOP */
    put16(0x456, 0x469f); /* MOV PC, r3 */
    put16(0x4b0, 0x2007); /* MOVS r0, #7 */
    memcpy(interpreter.bootrom + 0x450, rom + 0x450, 0x08);
    memcpy(jit.bootrom + 0x450, rom + 0x450, 0x08);
    memcpy(interpreter.bootrom + 0x4b0, rom + 0x4b0, 0x02);
    memcpy(jit.bootrom + 0x4b0, rom + 0x4b0, 0x02);
    interpreter.cpu = jit.cpu;
    interpreter.cpu.registers[REG_PC] = jit.cpu.registers[REG_PC] = 0x450;
    interpreter.cpu.registers[3] = jit.cpu.registers[3] = 0x4b1;
    CHECK(compare_jit_continuation(4, 4) == 0);
    CHECK(jit.cpu.registers[0] == 7 && jit.cpu.registers[REG_PC] == 0x4b2);

    rp2040_jit_destroy(&jit);
    puts("JIT translated block equivalence passed");
    return 0;
}
