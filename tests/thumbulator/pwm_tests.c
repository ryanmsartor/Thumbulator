// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "rp2040.h"
#include "machine.h"

#include <stdio.h>

#define CHECK(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
        return 1; \
    } \
} while (0)

static rp2040 chip;
static thumby_machine machine;
static uint8_t flash[RP2040_FLASH_SIZE];
static uint8_t rom[RP2040_BOOTROM_SIZE] = { [3] = 0x20, [4] = 1 };

int main(void)
{
    uint32_t value;
    unsigned i;
    CHECK(rp2040_init(&chip, rom, sizeof(rom)) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 0x7c, 0x10) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE, &value) == RP2040_PERIPHERAL_IN_RESET);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_PWM) == RP2040_OK);
    for (i = 0; i < 8; ++i) {
        uint32_t base = RP2040_PWM_BASE + i * 0x14;
        CHECK(rp2040_read32(&chip, base, &value) == RP2040_OK && value == 0);
        CHECK(rp2040_read32(&chip, base + 4, &value) == RP2040_OK && value == 0x10);
        CHECK(rp2040_read32(&chip, base + 16, &value) == RP2040_OK && value == 0xffff);
    }
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 0x7c, 0xfffffabc) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 0x7c, &value) == RP2040_OK && value == 0xabc);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 0x207c, 3) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 0x7c, &value) == RP2040_OK && value == 0xabf);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 0x84, 0x12345678) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 0x84, &value) == RP2040_OK && value == 0x12345678);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 0x88, 0x12345678) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 0x88, &value) == RP2040_OK && value == 0x5678);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 0x80, 42) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 0x7c, 0x0f) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 0x78, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 0x80, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 0x2080, 1) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 0xa0, &value) == RP2040_OK && value == 0x40);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 0x78, 0x11) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 0x78, &value) == RP2040_OK && value == 0x11);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 0x30a0, 0x40) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 0x80, &value) == RP2040_INPUT_UNAVAILABLE);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 0x80, 42) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 0x80, &value) == RP2040_OK && value == 42);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x2000, RP2040_RESET_PWM) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_PWM) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 0x7c, &value) == RP2040_OK && value == 0x10);
    CHECK(rp2040_advance_pwm(NULL, 1) == RP2040_INVALID_ARGUMENT);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 4, 0x20) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 16, 3) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE, 1) == RP2040_OK);
    CHECK(rp2040_advance_pwm(&chip, 7) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 3);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 16, 1) == RP2040_OK);
    CHECK(rp2040_advance_pwm(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_advance_pwm(&chip, 6) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE, 0) == RP2040_OK);
    CHECK(rp2040_advance_pwm(&chip, UINT64_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 4, 0x10) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 16, 3) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 8, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE, 1) == RP2040_OK);
    CHECK(rp2040_advance_pwm(&chip, UINT64_MAX) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 3);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 4, 0x18) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 16, 9) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 8, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE, 1) == RP2040_OK);
    CHECK(rp2040_advance_pwm(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_advance_pwm(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_advance_pwm(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE, 65) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE, &value) == RP2040_OK && value == 65);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 12, UINT32_C(0x12345678)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 12, &value) == RP2040_OK &&
          value == UINT32_C(0x12345678));
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 4, 0x10) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 16, 9) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 8, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE, 3) == RP2040_OK);
    CHECK(rp2040_advance_pwm(&chip, 16) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_advance_pwm(&chip, 144) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_PWM) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 16, 9) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 12, UINT32_C(0x12345678)) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 12, &value) == RP2040_OK &&
          value == UINT32_C(0x12345678));
    CHECK(chip.peripherals.pwm[0].active_top == 9 &&
          chip.peripherals.pwm[0].active_compare == UINT32_C(0x12345678));
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE, 1) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 16, 5) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 12, UINT32_C(0x01020304)) == RP2040_OK);
    CHECK(chip.peripherals.pwm[0].active_top == 9 &&
          chip.peripherals.pwm[0].active_compare == UINT32_C(0x12345678));
    CHECK(rp2040_advance_pwm(&chip, 160) == RP2040_OK);
    CHECK(chip.peripherals.pwm[0].active_top == 5 &&
          chip.peripherals.pwm[0].active_compare == UINT32_C(0x01020304));
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 16, 3) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 8, 0) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE, 3) == RP2040_OK);
    CHECK(rp2040_advance_pwm(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_advance_pwm(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_advance_pwm(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 3);
    CHECK(rp2040_advance_pwm(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 2);
    CHECK(rp2040_advance_pwm(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_advance_pwm(&chip, 1) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_write32(&chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_PWM) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 16, 9) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE, 0x11) == RP2040_OK);
    CHECK(rp2040_set_gpio_inputs(&chip, 0) == RP2040_OK);
    CHECK(rp2040_advance_pwm(&chip, 16) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 0);
    CHECK(rp2040_set_gpio_inputs(&chip, UINT32_C(1) << 1) == RP2040_OK);
    CHECK(rp2040_advance_pwm(&chip, 16) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 6);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE, 0x21) == RP2040_OK);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE + 8, 0) == RP2040_OK);
    CHECK(rp2040_set_gpio_inputs(&chip, 0) == RP2040_OK);
    CHECK(rp2040_advance_pwm(&chip, 16) == RP2040_OK);
    CHECK(rp2040_set_gpio_inputs(&chip, UINT32_C(1) << 1) == RP2040_OK);
    CHECK(rp2040_advance_pwm(&chip, 16) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 1);
    CHECK(rp2040_write32(&chip, RP2040_PWM_BASE, 0x31) == RP2040_OK);
    CHECK(rp2040_set_gpio_inputs(&chip, 0) == RP2040_OK);
    CHECK(rp2040_advance_pwm(&chip, 16) == RP2040_OK);
    CHECK(rp2040_set_gpio_inputs(&chip, UINT32_C(1) << 1) == RP2040_OK);
    CHECK(rp2040_advance_pwm(&chip, 16) == RP2040_OK);
    CHECK(rp2040_set_gpio_inputs(&chip, 0) == RP2040_OK);
    CHECK(rp2040_advance_pwm(&chip, 16) == RP2040_OK);
    CHECK(rp2040_read32(&chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 3);
    {
        const thumby_machine_timing timing = { 0, 5, 0 };
        CHECK(thumby_machine_init(&machine, rom, sizeof(rom), flash, sizeof(flash)) == THUMBY_MACHINE_OK);
        CHECK(rp2040_write32(&machine.chip, RP2040_RESETS_BASE + 0x3000, RP2040_RESET_PWM) == RP2040_OK);
        CHECK(rp2040_write32(&machine.chip, RP2040_PWM_BASE + 16, 2) == RP2040_OK);
        CHECK(rp2040_write32(&machine.chip, RP2040_PWM_BASE, 1) == RP2040_OK);
        CHECK(thumby_machine_advance(&machine, &timing) == THUMBY_MACHINE_OK);
        CHECK(rp2040_read32(&machine.chip, RP2040_PWM_BASE + 8, &value) == RP2040_OK && value == 2);
    }
    return 0;
}
