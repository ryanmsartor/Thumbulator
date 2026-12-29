// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#include "clock_time.h"

#include <stddef.h>

bool thumby_clock_time_advance(thumby_clock_time *time, uint64_t cycles,
                               uint32_t hz, uint64_t *microseconds)
{
    uint64_t seconds, scaled, whole, fractional;
    if (time == NULL || microseconds == NULL || hz == 0) return false;
    seconds = cycles / hz;
    if (seconds > UINT64_MAX / UINT64_C(1000000)) return false;
    whole = seconds * UINT64_C(1000000);
    scaled = (cycles % hz) * UINT64_C(1000000);
    if (whole > UINT64_MAX - scaled / hz) return false;
    whole += scaled / hz;
    fractional = ((scaled % hz) << 32) / hz + time->fraction;
    if (whole == UINT64_MAX && (fractional >> 32) != 0) return false;
    *microseconds = whole + (fractional >> 32);
    time->fraction = (uint32_t)fractional;
    return true;
}
