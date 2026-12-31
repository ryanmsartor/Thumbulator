// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef TETRACHEILOSTOMA_PIN_COMPAT_H
#define TETRACHEILOSTOMA_PIN_COMPAT_H
#include <stdbool.h>
#include <stdint.h>
#include "py/obj.h"
bool tetracheilostoma_machine_pin_id(mp_obj_t pin, uint32_t *number);
#endif
