// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_RUNTIME_H
#define THUMBULATOR_NATIVE_RUNTIME_H

#include "framebuffer.h"

typedef bool (*thumbulator_native_present_fn)(void *context, const thumby_framebuffer *buffer);

typedef struct {
    thumby_framebuffer *framebuffer;
    thumbulator_native_present_fn present;
    void *context;
} thumbulator_native_config;

typedef enum {
    THUMBULATOR_NATIVE_OK,
    THUMBULATOR_NATIVE_INVALID_ARGUMENT,
    THUMBULATOR_NATIVE_OUT_OF_MEMORY,
    THUMBULATOR_NATIVE_BUSY,
    THUMBULATOR_NATIVE_EXCEPTION
} thumbulator_native_status;

/* Executes one trusted source string in a fresh runtime on the calling thread.
 * Concurrent and reentrant calls return THUMBULATOR_NATIVE_BUSY.
 * The presentation callback, if provided, borrows the framebuffer during the call. */
thumbulator_native_status thumbulator_native_run(const thumbulator_native_config *config, const char *source);

#endif
