// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#define _POSIX_C_SOURCE 200809L
#include "guest_registers.h"
#include <time.h>

static tetracheilostoma_guest_gpio_reader gpio_reader;
void tetracheilostoma_guest_set_gpio_reader(tetracheilostoma_guest_gpio_reader reader) { gpio_reader = reader; }
bool tetracheilostoma_guest_pointer32(uint32_t address)
{
    return address == TETRACHEILOSTOMA_TIMERAWL || (gpio_reader && address == TETRACHEILOSTOMA_GPIO_STATUS_BASE);
}

bool tetracheilostoma_guest_read32(uint32_t address, uint32_t *value)
{
    struct timespec now;
    if (value == NULL) return false;
    if (gpio_reader && address >= TETRACHEILOSTOMA_GPIO_STATUS_BASE &&
        address < TETRACHEILOSTOMA_GPIO_STATUS_BASE + 30 * 8 &&
        (address - TETRACHEILOSTOMA_GPIO_STATUS_BASE) % 8 == 0) {
        *value = gpio_reader((address - TETRACHEILOSTOMA_GPIO_STATUS_BASE) / 8) ? 1u << 9 : 0;
        return true;
    }
    if (address != TETRACHEILOSTOMA_TIMERAWL) return false;
    if (clock_gettime(CLOCK_MONOTONIC, &now) != 0) return false;
    *value = (uint32_t)((uint64_t)now.tv_sec * UINT64_C(1000000) + (uint64_t)now.tv_nsec / 1000);
    return true;
}
