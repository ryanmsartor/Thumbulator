// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "jit.h"
#include "rp2040_internal.h"
#include <stdio.h>
#include <string.h>

static rp2040 reference_chip, native_chip;
static uint8_t rom[RP2040_BOOTROM_SIZE];
static uint32_t random_state = 0x9e3779b9u;

static uint32_t random_word(void)
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state;
}

int main(void)
{
    /* Cover each implemented instruction family, including shift amounts 0 and
     * 32, signed arithmetic boundaries, preserved flags, and SP alignment. */
    static const uint16_t operations[] = {
        0x2000, 0x21ff, 0x0008, 0x07ca, 0x0808, 0x0fca, 0x1008, 0x17ca,
        0x3000, 0x30ff, 0x3801, 0x28ff, 0x1808, 0x1a08, 0x1dc8, 0x1fc8,
        0x4008, 0x4048, 0x4208, 0x4288, 0x42c8, 0x4308, 0x4388, 0x4248,
        0x43c8, 0x4348, 0x4148, 0x4188, 0x4088, 0x40c8, 0x4108, 0x41c8,
        0x4608, 0x4688, 0x4488, 0x4588, 0x468d, 0x448d, 0xbf00,
        0xa001, 0xa901, 0xb001, 0xb081, 0xb208, 0xb248, 0xb288, 0xb2c8,
        0xba08, 0xba48, 0xbac8
    };
    rom[1] = 0x10; rom[3] = 0x20; /* SP = 0x20001000 */
    rom[4] = 1; rom[5] = 1; /* PC = 0x101 */
    if (!rp2040_jit_host_supported()) return 0;
    if (rp2040_init(&reference_chip, rom, sizeof(rom)) != RP2040_OK ||
        rp2040_init(&native_chip, rom, sizeof(rom)) != RP2040_OK ||
        rp2040_set_jit_enabled(&native_chip, true) != RP2040_OK) return 1;
    for (unsigned op = 0; op < sizeof(operations) / sizeof(operations[0]); ++op) {
        for (unsigned i = 0; i < 3; ++i) {
            native_chip.bootrom[0x100 + i * 2] = reference_chip.bootrom[0x100 + i * 2] = operations[op];
            native_chip.bootrom[0x101 + i * 2] = reference_chip.bootrom[0x101 + i * 2] = operations[op] >> 8;
        }
        rp2040_jit_cache_invalidate(&native_chip);
        for (unsigned iteration = 0; iteration < 128; ++iteration) {
            for (unsigned r = 0; r < 15; ++r) {
                uint32_t value = iteration < 4 ? (iteration == 0 ? 0 : iteration == 1 ? UINT32_MAX :
                                                 iteration == 2 ? 0x80000000u : 0x7fffffffu) : random_word();
                reference_chip.cpu.registers[r] = value;
            }
            reference_chip.cpu.registers[15] = 0x100;
            reference_chip.cpu.negative = (iteration & 1) != 0;
            reference_chip.cpu.zero = (iteration & 2) != 0;
            reference_chip.cpu.carry = (iteration & 4) != 0;
            reference_chip.cpu.overflow = (iteration & 8) != 0;
            native_chip.cpu = reference_chip.cpu;
            size_t steps = 0;
            bool handled = false;
            if (rp2040_jit_step_batch(&native_chip, 3, &steps, &handled) != RP2040_OK || !handled || !steps) {
                fprintf(stderr, "opcode %04x was not translated\n", operations[op]); return 1;
            }
            for (size_t i = 0; i < steps; ++i)
                if (rp2040_step(&reference_chip) != RP2040_OK) return 1;
            if (memcmp(&reference_chip.cpu, &native_chip.cpu, sizeof(native_chip.cpu))) {
                fprintf(stderr, "opcode %04x iteration %u differs; flags %d%d%d%d vs %d%d%d%d\n", operations[op], iteration,
                    reference_chip.cpu.negative, reference_chip.cpu.zero, reference_chip.cpu.carry, reference_chip.cpu.overflow,
                    native_chip.cpu.negative, native_chip.cpu.zero, native_chip.cpu.carry, native_chip.cpu.overflow);
                return 1;
            }
        }
    }
    rp2040_jit_destroy(&native_chip);
    puts("JIT instruction differential tests passed");
    return 0;
}
