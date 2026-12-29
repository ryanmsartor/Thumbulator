// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_CLOCK_TIME_H
#define THUMBULATOR_CLOCK_TIME_H

#include <stdbool.h>
#include <stdint.h>

/* Fractional microseconds in Q0.32. The state can be saved as a uint32_t. */
typedef struct {
    uint32_t fraction;
} thumby_clock_time;

/* Convert clock cycles at hz into elapsed whole microseconds, carrying the
 * fractional remainder across calls, including when hz changes. Each call
 * rounds down by less than one Q0.32 microsecond. Failure leaves outputs intact. */
bool thumby_clock_time_advance(thumby_clock_time *time, uint64_t cycles,
                               uint32_t hz, uint64_t *microseconds);

#endif
