// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef TETRACHEILOSTOMA_GUEST_REGISTERS_H
#define TETRACHEILOSTOMA_GUEST_REGISTERS_H
#include <stdbool.h>
#include <stdint.h>

/* RP2040 TIMERAWL: a read-only 32-bit microsecond counter. */
enum { TETRACHEILOSTOMA_TIMERAWL = 0x40054028u, TETRACHEILOSTOMA_GPIO_STATUS_BASE = 0x40014000u };
typedef bool (*tetracheilostoma_guest_gpio_reader)(unsigned pin);
void tetracheilostoma_guest_set_gpio_reader(tetracheilostoma_guest_gpio_reader reader);
bool tetracheilostoma_guest_pointer32(uint32_t address);
bool tetracheilostoma_guest_read32(uint32_t address, uint32_t *value);
#endif
