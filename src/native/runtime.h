// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_RUNTIME_H
#define THUMBULATOR_NATIVE_RUNTIME_H

#include "framebuffer.h"

typedef enum {
    THUMBULATOR_NATIVE_OK,
    THUMBULATOR_NATIVE_INVALID_ARGUMENT,
    THUMBULATOR_NATIVE_OUT_OF_MEMORY,
    THUMBULATOR_NATIVE_EXCEPTION
} thumbulator_native_status;

/* Executes one trusted source string in a fresh runtime on the calling thread. */
thumbulator_native_status thumbulator_native_run(thumby_framebuffer *buffer, const char *source);

#endif
