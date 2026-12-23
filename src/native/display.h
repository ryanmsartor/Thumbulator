// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_DISPLAY_H
#define THUMBULATOR_NATIVE_DISPLAY_H

#include "runtime.h"

void thumbulator_native_display_register(const thumbulator_native_config *config);
void thumbulator_native_display_detach(void);

#endif
