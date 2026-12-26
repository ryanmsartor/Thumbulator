// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040.h"
#include "machine.h"

#include <stdio.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s (core 1 PC %08x, fault %08x)\n", \
                __FILE__, __LINE__, #condition, chip.core1.registers[15], chip.fault_address); \
        return 1; \
    } \
} while (0)

static rp2040 chip;
static uint8_t rom[RP2040_BOOTROM_SIZE];
static uint8_t flash[RP2040_FLASH_SIZE];
static thumby_machine machine;

static int step_until_rx(void)
{
    unsigned i;
    for (i = 0; i < 10000; ++i) {
        uint32_t status;
        rp2040_status step;
        CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x50, &status) == RP2040_OK);
        if ((status & 1u) != 0) return 0;
        step = rp2040_step_core1(&chip);
        CHECK(step == RP2040_OK || step == RP2040_WAITING_EVENT);
    }
    CHECK(false);
    return 1;
}

static int test_gpio_irq_on_core1_release(void)
{
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_set_buttons(&machine, 0, 0) == THUMBY_MACHINE_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_IO_BANK0) == RP2040_OK);
    CHECK(thumby_machine_set_buttons(&machine, 0, 0) == THUMBY_MACHINE_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_IO_BANK0_BASE + 0x140, 1) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PSM_BASE + 0x3004, 0x10000) == RP2040_OK);
    CHECK((machine.chip.core1.interrupt_pending & (1u << 13)) != 0);
    return 0;
}

static int test_scheduler(void)
{
    CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
    CHECK(rp2040_set_experimental_multicore(&machine.chip, true) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_PSM_BASE + 0x3004, 0x10000) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 0x20, UINT32_C(0xe7fd3001)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE, UINT32_C(0xbf302101)) == RP2040_OK);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0xde003101)) == RP2040_OK);
    machine.chip.cpu.registers[15] = RP2040_SRAM_BASE + 0x20;
    machine.chip.cpu.event_state_known = true;
    machine.chip.cpu.waiting_for_event = true;
    machine.chip.core1.registers[15] = RP2040_SRAM_BASE;
    CHECK(thumby_machine_step(&machine, 0) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.core1.registers[1] == 1 && machine.chip.cpu.registers[0] == 0);
    CHECK(thumby_machine_step(&machine, 0) == THUMBY_MACHINE_OK);
    CHECK(thumby_machine_step(&machine, 0) == THUMBY_MACHINE_WAITING);
    CHECK(rp2040_send_event(&machine.chip) == RP2040_OK);
    CHECK(thumby_machine_step(&machine, 0) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.cpu.registers[0] == 1 && machine.chip.core1.waiting_for_interrupt);
    machine.chip.core1.primask = true;
    machine.chip.core1.interrupt_enabled = 1u << 17;
    machine.chip.core1.interrupt_pending = 1u << 17;
    CHECK(thumby_machine_step(&machine, 0) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.core1.registers[1] == 2 && !machine.chip.core1.waiting_for_interrupt);
    CHECK(thumby_machine_step(&machine, 0) == THUMBY_MACHINE_CPU_ERROR);
    CHECK(machine.fault_core == 1 && machine.chip.cpu.registers[0] == 2);
    CHECK(rp2040_write32(&machine.chip, RP2040_SRAM_BASE + 4, UINT32_C(0xbf003101)) == RP2040_OK);
    CHECK(thumby_machine_step(&machine, 0) == THUMBY_MACHINE_OK);
    CHECK(machine.chip.cpu.registers[0] == 2);
    return 0;
}

static int test_masked_interrupt_wakes_core1(void)
{
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_set_experimental_multicore(&chip, true) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE, UINT32_C(0x2107bf20)) == RP2040_OK);
    chip.core1.registers[15] = RP2040_SRAM_BASE;
    chip.core1.primask = true;
    chip.core1.event_state_known = true;
    CHECK(rp2040_step_core1(&chip) == RP2040_OK && chip.core1.waiting_for_event);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x54, 42) == RP2040_OK);
    CHECK(rp2040_step_core1(&chip) == RP2040_WAITING_EVENT);
    chip.core1.interrupt_enabled = UINT32_C(1) << 16;
    CHECK(rp2040_step_core1(&chip) == RP2040_OK);
    CHECK(chip.core1.registers[1] == 7 && !chip.core1.waiting_for_event &&
          chip.core1.active_exception == 0);
    return 0;
}

static int test_event_on_pending(void)
{
    uint32_t value;
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_set_experimental_multicore(&chip, true) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE, UINT32_C(0xbf20bf20)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE + 4, UINT32_C(0xbf002107)) == RP2040_OK);
    chip.cpu.registers[15] = RP2040_SRAM_BASE;
    chip.cpu.event_state_known = true;
    CHECK(rp2040_write32(&chip, UINT32_C(0xe000ed10), 0x10) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ISPR, 4) == RP2040_OK && chip.cpu.event_pending);
    CHECK(rp2040_step(&chip) == RP2040_OK && !chip.cpu.event_pending);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ISPR, 4) == RP2040_OK && !chip.cpu.event_pending);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.waiting_for_event);
    CHECK(rp2040_step(&chip) == RP2040_WAITING_EVENT);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ICPR, 4) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_NVIC_ISPR, 4) == RP2040_OK);
    CHECK(rp2040_step(&chip) == RP2040_OK && chip.cpu.registers[1] == 7);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE, UINT32_C(0xbf206008)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE + 4, UINT32_C(0xbf002107)) == RP2040_OK);
    chip.core1.registers[15] = RP2040_SRAM_BASE;
    chip.core1.registers[0] = 0x10;
    chip.core1.registers[1] = UINT32_C(0xe000ed10);
    chip.core1.event_state_known = true;
    CHECK(rp2040_step_core1(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, UINT32_C(0xe000ed10), &value) == RP2040_OK && value == 0);
    CHECK(rp2040_step_core1(&chip) == RP2040_OK && chip.core1.waiting_for_event);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x54, 42) == RP2040_OK);
    CHECK(rp2040_step_core1(&chip) == RP2040_OK && chip.core1.registers[1] == 7);
    CHECK(!chip.cpu.event_pending && !chip.core1.event_pending);
    return 0;
}

static int test_shared_irq_latching(void)
{
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_set_experimental_multicore(&chip, true) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_TIMER) == RP2040_OK);
    chip.core1.system_control = 0x10;
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x3c, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x3c, 0) == RP2040_OK);
    CHECK((chip.cpu.interrupt_pending & 1u) && (chip.core1.interrupt_pending & 1u));
    CHECK(chip.core1.event_pending);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_DMA) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x408, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_DMA_BASE + 0x408, 0) == RP2040_OK);
    CHECK((chip.cpu.interrupt_pending & (1u << 11)) && (chip.core1.interrupt_pending & (1u << 11)));
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_TIMER) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE, UINT32_C(0xbf006008)) == RP2040_OK);
    chip.core1.registers[15] = RP2040_SRAM_BASE;
    chip.core1.registers[0] = 1;
    chip.core1.registers[1] = RP2040_TIMER_BASE + 0x3c;
    CHECK(rp2040_step_core1(&chip) == RP2040_OK);
    CHECK((chip.cpu.interrupt_pending & 1u) && (chip.core1.interrupt_pending & 1u));
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_TIMER) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PSM_BASE + 0x2004, 0x10000) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x3c, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_TIMER_BASE + 0x3c, 0) == RP2040_OK);
    CHECK((chip.cpu.interrupt_pending & 1u) && !(chip.core1.interrupt_pending & 1u));
    return 0;
}

static int test_core1_self_reset(void)
{
    uint32_t value, reset_pc;
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_set_experimental_multicore(&chip, true) == RP2040_OK);
    reset_pc = chip.core1.registers[15];
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE, UINT32_C(0xbf006008)) == RP2040_OK);
    chip.cpu.registers[4] = 123;
    chip.core1.registers[15] = RP2040_SRAM_BASE;
    chip.core1.registers[0] = 0x10000;
    chip.core1.registers[1] = RP2040_PSM_BASE + 0x2004;
    chip.core1.interrupt_enabled = 1u << 16;
    CHECK(rp2040_step_core1(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PSM_BASE + 4, &value) == RP2040_OK && value == 0x10000);
    CHECK(chip.core1.registers[15] == reset_pc && chip.core1.interrupt_enabled == 0 &&
          chip.cpu.registers[4] == 123);
    CHECK(rp2040_step_core1(&chip) == RP2040_WAITING_EVENT);
    CHECK(rp2040_write32(&chip, RP2040_PSM_BASE + 0x3004, 0x10000) == RP2040_OK);
    CHECK(step_until_rx() == 0);
    return 0;
}

int main(int argc, char **argv)
{
    FILE *file;
    uint32_t value;
    unsigned i;
    const uint32_t commands[] = { 0, 0, 1, RP2040_SRAM_BASE + 0x100,
                                  RP2040_SRAM_BASE + 0x1000, RP2040_SRAM_BASE + 1 };
    CHECK(argc == 2);
    file = fopen(argv[1], "rb");
    CHECK(file != NULL);
    CHECK(fread(rom, 1, sizeof(rom), file) == sizeof(rom));
    CHECK(fclose(file) == 0);
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_set_experimental_multicore(&chip, true) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x50, &value) == RP2040_OK && value == 2);
    for (i = 0; i < 8; ++i) CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x54, i) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x54, 99) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x58, &value) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x50, &value) == RP2040_OK && value == 12);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x50, 0) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x50, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_reset(&chip) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE, UINT32_C(0x4901202a)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE + 4, UINT32_C(0xe7fe6008)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE + 8, RP2040_SRAM_BASE + 0x40) == RP2040_OK);
    CHECK(step_until_rx() == 0);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x58, &value) == RP2040_OK && value == 0);
    for (i = 0; i < sizeof(commands) / sizeof(commands[0]); ++i) {
        CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x54, commands[i]) == RP2040_OK);
        CHECK(rp2040_send_event(&chip) == RP2040_OK);
        CHECK(step_until_rx() == 0);
        CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x58, &value) == RP2040_OK && value == commands[i]);
    }
    for (i = 0; i < 1000; ++i) {
        CHECK(rp2040_read32(&chip, RP2040_SRAM_BASE + 0x40, &value) == RP2040_OK);
        if (value == 42) break;
        CHECK(rp2040_step_core1(&chip) == RP2040_OK);
    }
    CHECK(i < 1000);
    CHECK(chip.core1.vector_table_offset == RP2040_SRAM_BASE + 0x100);
    CHECK(chip.core1.registers[13] == RP2040_SRAM_BASE + 0x1000);
    CHECK(rp2040_write32(&chip, RP2040_SRAM_BASE + 0x1000, UINT32_C(0x6008680a)) == RP2040_OK);
    chip.core1.registers[15] = RP2040_SRAM_BASE + 0x1000;
    chip.core1.registers[1] = RP2040_SIO_BASE;
    CHECK(rp2040_step_core1(&chip) == RP2040_OK && chip.core1.registers[2] == 1);
    chip.core1.registers[0] = UINT32_C(0x12345678);
    chip.core1.registers[1] = RP2040_SIO_BASE + 0x54;
    CHECK(rp2040_step_core1(&chip) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x58, &value) == RP2040_OK &&
          value == UINT32_C(0x12345678));
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x58, &value) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_SIO_BASE + 0x50, &value) == RP2040_OK && (value & 8u));
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x50, 8) == RP2040_OK);
    chip.core1.registers[15] = RP2040_SRAM_BASE + 0x1002;
    chip.core1.registers[0] = 12;
    chip.core1.registers[1] = RP2040_SIO_BASE + 0x50;
    CHECK(rp2040_step_core1(&chip) == RP2040_OK && chip.intercore_errors[1] == 0);
    chip.core1.interrupt_pending = 0;
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x54, UINT32_C(0xabcdef01)) == RP2040_OK);
    chip.core1.registers[15] = RP2040_SRAM_BASE + 0x1000;
    chip.core1.registers[1] = RP2040_SIO_BASE + 0x58;
    CHECK(rp2040_step_core1(&chip) == RP2040_OK);
    CHECK(chip.core1.registers[2] == UINT32_C(0xabcdef01) &&
          (chip.core1.interrupt_pending & (1u << 16)) != 0);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x60, 42) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_SIO_BASE + 0x64, 7) == RP2040_OK);
    chip.core1.registers[15] = RP2040_SRAM_BASE + 0x1002;
    chip.core1.registers[0] = 100;
    chip.core1.registers[1] = RP2040_SIO_BASE + 0x60;
    CHECK(rp2040_step_core1(&chip) == RP2040_OK);
    CHECK(chip.peripherals.divider.dividend == 42 && chip.core1_divider.dividend == 100);
    chip.core1.registers[15] = RP2040_SRAM_BASE + 0x1002;
    chip.core1.registers[0] = 10;
    chip.core1.registers[1] = RP2040_SIO_BASE + 0x64;
    CHECK(rp2040_step_core1(&chip) == RP2040_OK);
    CHECK(rp2040_advance_divider(&chip, 8) == RP2040_OK);
    CHECK(chip.peripherals.divider.quotient == 6 && chip.core1_divider.quotient == 10);
    CHECK(rp2040_write32(&chip, RP2040_PSM_BASE + 0x2004, 0x10000) == RP2040_OK);
    CHECK(rp2040_step_core1(&chip) == RP2040_WAITING_EVENT);
    CHECK(chip.core1.registers[15] == chip.cpu.registers[15]);
    CHECK(rp2040_write32(&chip, RP2040_PSM_BASE + 0x3004, 0x10000) == RP2040_OK);
    CHECK(step_until_rx() == 0);
    CHECK(test_gpio_irq_on_core1_release() == 0);
    CHECK(test_scheduler() == 0);
    CHECK(test_masked_interrupt_wakes_core1() == 0);
    CHECK(test_event_on_pending() == 0);
    CHECK(test_shared_irq_latching() == 0);
    CHECK(test_core1_self_reset() == 0);
    return 0;
}
