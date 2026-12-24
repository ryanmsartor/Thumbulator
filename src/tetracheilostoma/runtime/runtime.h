// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_RUNTIME_H
#define THUMBULATOR_NATIVE_RUNTIME_H

#include "framebuffer.h"
#include "button_state.h"
#include <stddef.h>

typedef bool (*thumbulator_native_present_fn)(void *context, const thumby_framebuffer *buffer);
/* On success, write a combination of THUMBULATOR_BUTTON_* bits to buttons. */
typedef bool (*thumbulator_native_buttons_fn)(void *context, uint32_t *buttons);
/* Called at MicroPython VM jump checks; return false to request interruption. */
typedef bool (*thumbulator_native_poll_fn)(void *context);
/* Start a nonblocking tone; the host must stop it after duration_ms. */
typedef bool (*thumbulator_native_tone_fn)(void *context, uint32_t frequency_hz, uint32_t duration_ms);
typedef bool (*thumbulator_native_stop_tone_fn)(void *context);

typedef struct {
    const char *path;
    const uint8_t *data;
    size_t length;
} thumbulator_native_font;

typedef struct {
    thumby_framebuffer *framebuffer;
    thumbulator_native_present_fn present;
    thumbulator_native_buttons_fn buttons;
    void *context;
    thumbulator_native_poll_fn poll;
    /* Grants the script unrestricted host filesystem access; never enable for untrusted code. */
    bool allow_host_filesystem;
    /* Optional root for a per-game filesystem mounted at /. */
    const char *filesystem_root;
    /* Optional absolute import directory inside filesystem_root. */
    const char *filesystem_import_path;
    /* Optional ASCII-space-based 5x7 font, five bytes per glyph; borrowed for the run. */
    const uint8_t *default_font;
    size_t default_font_length;
    /* Optional path-to-font mappings, borrowed for the run; no filesystem access is implied. */
    const thumbulator_native_font *fonts;
    size_t font_count;
    thumbulator_native_tone_fn play_tone;
    thumbulator_native_stop_tone_fn stop_tone;
} thumbulator_native_config;

typedef enum {
    THUMBULATOR_NATIVE_OK,
    THUMBULATOR_NATIVE_INVALID_ARGUMENT,
    THUMBULATOR_NATIVE_OUT_OF_MEMORY,
    THUMBULATOR_NATIVE_BUSY,
    THUMBULATOR_NATIVE_INTERRUPTED,
    THUMBULATOR_NATIVE_EXCEPTION
} thumbulator_native_status;

/* Executes one trusted source string in a fresh runtime on the calling thread.
 * Concurrent and reentrant calls return THUMBULATOR_NATIVE_BUSY.
 * The presentation callback, if provided, borrows the framebuffer during the call. */
thumbulator_native_status thumbulator_native_run(const thumbulator_native_config *config, const char *source);
/* Like thumbulator_native_run, but accepts a named, non-NUL-terminated source span.
 * Embedded NUL bytes are rejected instead of silently truncating the program. */
thumbulator_native_status thumbulator_native_run_source(const thumbulator_native_config *config,
                                                        const char *name, const char *source,
                                                        size_t length);

#endif
