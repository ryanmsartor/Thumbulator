// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_DISPLAY_H
#define THUMBULATOR_NATIVE_DISPLAY_H

#include "framebuffer.h"

void thumbulator_native_display_register(thumby_framebuffer *buffer);
void thumbulator_native_display_detach(void);

#endif
