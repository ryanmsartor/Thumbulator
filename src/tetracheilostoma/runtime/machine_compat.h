// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_MACHINE_COMPAT_H
#define TETRACHEILOSTOMA_MACHINE_COMPAT_H

#include <stdbool.h>

void tetracheilostoma_machine_compat_register(void);
bool tetracheilostoma_machine_reset_requested(void);
void tetracheilostoma_machine_compat_poll(void);

#endif
