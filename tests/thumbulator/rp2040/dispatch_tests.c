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
    return 0;
}
