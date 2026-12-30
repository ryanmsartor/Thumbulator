// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_MACHINE_TIME_INTERNAL_H
#define THUMBULATOR_MACHINE_TIME_INTERNAL_H

#include "machine.h"

/* Advance exactly one system clock, without applying time already ahead. */
thumby_machine_status thumby_machine_step_time(thumby_machine *machine, thumby_machine_time *time,
                                               uint16_t spi_input, uint64_t *elapsed);
thumby_machine_status thumby_machine_step_time_cached(thumby_machine *machine, thumby_machine_time *time,
                                                      uint16_t spi_input, uint64_t *elapsed,
                                                      uint64_t *revision, uint64_t *quantum, bool *valid);

#endif
