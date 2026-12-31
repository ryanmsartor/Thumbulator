// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "cpu_budget.h"

#include <stdio.h>
#include <string.h>

static rp2040 chip;
static uint8_t flash_image[RP2040_FLASH_SIZE];

int main(void)
{
    static const uint32_t addresses[] = {
        0, RP2040_BOOTROM_SIZE - 4u, RP2040_BOOTROM_SIZE,
        RP2040_SRAM_BASE, RP2040_SRAM_BASE + 1u,
        RP2040_SRAM_BASE + RP2040_SRAM_SIZE - 4u,
        RP2040_SRAM_BASE + RP2040_SRAM_SIZE,
        RP2040_XIP_BASE, RP2040_XIP_BASE + RP2040_FLASH_SIZE - 4u,
        RP2040_XIP_BASE + RP2040_FLASH_SIZE,
        RP2040_SIO_BASE, RP2040_SIO_BASE + 0xfffu,
        UINT32_C(0x40000000), UINT32_C(0x50000000), UINT32_MAX
    };
    unsigned accepted = 0, eligible_memory = 0, ineligible_sio = 0;
    memset(&chip, 0, sizeof(chip));
    chip.flash.image = flash_image;
    chip.flash.xip_read_ready = true;

    for (unsigned scenario = 0; scenario < 32; ++scenario) {
        for (unsigned reg = 0; reg < 16; ++reg) {
            unsigned index = (reg * 7u + scenario * 3u) %
                             (unsigned)(sizeof(addresses) / sizeof(addresses[0]));
            chip.cpu.registers[reg] = addresses[index];
        }
        chip.cpu.registers[15] = addresses[scenario %
            (sizeof(addresses) / sizeof(addresses[0]))] & ~1u;
        chip.cpu.registers[13] = addresses[(scenario * 5u + 2u) %
            (sizeof(addresses) / sizeof(addresses[0]))];
        chip.cpu.zero = (scenario & 1u) != 0;
        chip.cpu.carry = (scenario & 2u) != 0;
        chip.cpu.negative = (scenario & 4u) != 0;
        chip.cpu.overflow = (scenario & 8u) != 0;
        chip.cpu.active_exception = (scenario & 16u) != 0;

        for (unsigned raw = 0; raw <= UINT16_MAX; ++raw) {
            uint16_t opcode = (uint16_t)raw;
            if (!rp2040_budget_opcode(&chip, opcode)) {
                if (opcode >= 0x4800u && opcode < 0xa000u) {
                    uint32_t address;
                    if ((opcode & 0xf800u) == 0x4800u)
                        address = ((chip.cpu.registers[15] + 4u) & ~3u) + ((opcode & 0xffu) << 2);
                    else if ((opcode & 0xf000u) == 0x5000u)
                        address = chip.cpu.registers[(opcode >> 3) & 7u] +
                                  chip.cpu.registers[(opcode >> 6) & 7u];
                    else if ((opcode & 0xe000u) == 0x6000u)
                        address = chip.cpu.registers[(opcode >> 3) & 7u] +
                                  (((opcode >> 6) & 31u) << ((opcode & 0x1000u) ? 0 : 2));
                    else if ((opcode & 0xf000u) == 0x8000u)
                        address = chip.cpu.registers[(opcode >> 3) & 7u] + (((opcode >> 6) & 31u) << 1);
                    else if ((opcode & 0xf000u) == 0x9000u)
                        address = chip.cpu.registers[13] + ((opcode & 0xffu) << 2);
                    else continue;
                    if (address >= RP2040_SIO_BASE && address < RP2040_SIO_BASE + 0x1000u)
                        ++ineligible_sio;
                }
                continue;
            }
            ++accepted;
            unsigned generic = rp2040_instruction_cycles(opcode, &chip.cpu);
            unsigned budgeted = rp2040_budget_instruction_cycles(opcode, &chip.cpu);
            if (generic != budgeted) {
                fprintf(stderr, "cycle mismatch opcode=%04x scenario=%u generic=%u budgeted=%u\n",
                        opcode, scenario, generic, budgeted);
                return 1;
            }
            if (opcode >= 0x4800u && opcode < 0xa000u) ++eligible_memory;
        }
    }
    if (!accepted || !eligible_memory || !ineligible_sio) {
        fprintf(stderr, "coverage failure accepted=%u memory=%u sio=%u\n",
                accepted, eligible_memory, ineligible_sio);
        return 1;
    }
    printf("budget cycles matched: accepted=%u memory=%u rejected SIO=%u\n",
           accepted, eligible_memory, ineligible_sio);
    return 0;
}
