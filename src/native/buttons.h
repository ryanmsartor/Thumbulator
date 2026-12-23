// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_BUTTONS_H
#define THUMBULATOR_NATIVE_BUTTONS_H

#include "runtime.h"

void thumbulator_native_buttons_register(const thumbulator_native_config *config);
void thumbulator_native_buttons_detach(void);
void thumbulator_native_buttons_update_all(void);

#endif
