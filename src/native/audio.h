// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_AUDIO_H
#define THUMBULATOR_NATIVE_AUDIO_H

#include "runtime.h"

void thumbulator_native_audio_register(const thumbulator_native_config *config);
void thumbulator_native_audio_detach(void);

#endif
