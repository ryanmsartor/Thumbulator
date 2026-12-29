// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "machine.h"

#include <stddef.h>

thumby_machine_status thumby_machine_run_for_us(thumby_machine *machine,
                                                thumby_machine_time *time,
                                                uint64_t microseconds, uint16_t spi_input,
                                                uint64_t *cycles)
{
    uint64_t remaining;
    if (machine == NULL || !machine->initialized || time == NULL || cycles == NULL)
        return THUMBY_MACHINE_INVALID_ARGUMENT;
    *cycles = 0;
    if (time->ahead_microseconds >= microseconds) {
        time->ahead_microseconds -= microseconds;
        return THUMBY_MACHINE_OK;
    }
    remaining = microseconds - time->ahead_microseconds;
    time->ahead_microseconds = 0;
    while (remaining != 0) {
        uint64_t hz = rp2040_clock_frequency_hz(&machine->chip, RP2040_CLOCK_SYS);
        uint64_t elapsed;
        thumby_machine_status status;
        thumby_machine_timing clocks = { 1, 1, 0 };
        if (hz == 0 || hz > UINT32_MAX) {
            machine->clock_status = RP2040_INPUT_UNAVAILABLE;
            return THUMBY_MACHINE_CLOCK_ERROR;
        }
        status = thumby_machine_step(machine, spi_input);
        if (status != THUMBY_MACHINE_OK && status != THUMBY_MACHINE_WAITING) return status;
        if (!thumby_clock_time_advance(&time->fractional, 1, (uint32_t)hz, &elapsed))
            return THUMBY_MACHINE_CLOCK_ERROR;
        clocks.timer_microseconds = elapsed;
        status = thumby_machine_advance_clocks(machine, &clocks);
        if (status != THUMBY_MACHINE_OK) return status;
        ++*cycles;
        if (elapsed >= remaining) {
            time->ahead_microseconds = elapsed - remaining;
            remaining = 0;
        } else {
            remaining -= elapsed;
        }
    }
    return THUMBY_MACHINE_OK;
}
