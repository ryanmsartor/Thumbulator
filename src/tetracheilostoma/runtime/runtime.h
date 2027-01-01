// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_RUNTIME_H
#define TETRACHEILOSTOMA_RUNTIME_H

#include "framebuffer.h"
#include "button_state.h"
#include "poly_protocol.h"
#include <stddef.h>
#include <stdint.h>

typedef bool (*tetracheilostoma_present_fn)(void *context, const thumby_framebuffer *buffer);
/* On success, write a combination of THUMBULATOR_BUTTON_* bits to buttons. */
typedef bool (*tetracheilostoma_buttons_fn)(void *context, uint32_t *buttons);
/* Called at MicroPython VM jump checks; return false to request interruption. */
typedef bool (*tetracheilostoma_poll_fn)(void *context);
/* Wait until input or a timer deadline. UINT64_MAX means no timer deadline. */
typedef void (*tetracheilostoma_idle_fn)(void *context, uint64_t timeout_ns);
/* Start a nonblocking tone; the host must stop it after duration_ms. */
typedef bool (*tetracheilostoma_tone_fn)(void *context, uint32_t frequency_hz, uint32_t duration_ms);
typedef bool (*tetracheilostoma_stop_tone_fn)(void *context);
/* Queue one duty-cycle sample from the buzzer PWM stream. */
typedef bool (*tetracheilostoma_pwm_sample_fn)(void *context, uint16_t duty_u16);
typedef bool (*tetracheilostoma_link_send_fn)(void *context, const uint8_t *data, size_t length);
typedef bool (*tetracheilostoma_link_receive_fn)(void *context, uint8_t *data, size_t capacity,
                                                size_t *length);
typedef bool (*tetracheilostoma_link_connected_fn)(void *context);

typedef struct {
    const char *path;
    const uint8_t *data;
    size_t length;
} tetracheilostoma_font;

typedef struct {
    thumby_framebuffer *framebuffer;
    tetracheilostoma_present_fn present;
    tetracheilostoma_buttons_fn buttons;
    void *context;
    tetracheilostoma_poll_fn poll;
    /* Grants the script unrestricted host filesystem access; never enable for untrusted code. */
    bool allow_host_filesystem;
    /* Optional root for a per-game filesystem mounted at /. */
    const char *filesystem_root;
    /* Optional absolute import directory inside filesystem_root. */
    const char *filesystem_import_path;
    /* Optional ASCII-space-based 5x7 font, five bytes per glyph; borrowed for the run. */
    const uint8_t *default_font;
    size_t default_font_length;
    /* Optional path-to-font mappings, including packed 3x5 glyphs; borrowed for the run. */
    const tetracheilostoma_font *fonts;
    size_t font_count;
    tetracheilostoma_tone_fn play_tone;
    tetracheilostoma_stop_tone_fn stop_tone;
    tetracheilostoma_pwm_sample_fn pwm_sample;
    /* Hide the editor emulator module for the current runtime. */
    bool hide_emulator_module;
    /* Replace a supported SSD1306 grayscale driver with the host display. */
    bool ssd1306grey_compat;
    /* Replace a supported contiguous dual-plane display driver. */
    bool dualplane_compat;
    /* Optional display contrast callback, from 0 to 127. */
    bool (*brightness)(void *context, uint8_t level);
    bool polysynth_compat;
    bool (*poly_event)(void *context, const tetracheilostoma_poly_event *event);
    /* Replace empty custom fonts with a canonical font when dimensions match. */
    bool empty_font_fallback;
    uint64_t random_seed;
    /* Optional event-aware implementation for machine.idle(). */
    tetracheilostoma_idle_fn idle;
    tetracheilostoma_link_send_fn link_send;
    tetracheilostoma_link_receive_fn link_receive;
    tetracheilostoma_link_connected_fn link_connected;
} tetracheilostoma_config;

typedef enum {
    TETRACHEILOSTOMA_OK,
    TETRACHEILOSTOMA_INVALID_ARGUMENT,
    TETRACHEILOSTOMA_OUT_OF_MEMORY,
    TETRACHEILOSTOMA_BUSY,
    TETRACHEILOSTOMA_INTERRUPTED,
    TETRACHEILOSTOMA_EXCEPTION
} tetracheilostoma_status;

/* Executes one trusted source string in a fresh runtime on the calling thread.
 * Concurrent and reentrant calls return TETRACHEILOSTOMA_BUSY.
 * The presentation callback, if provided, borrows the framebuffer during the call. */
tetracheilostoma_status tetracheilostoma_run(const tetracheilostoma_config *config, const char *source);
/* Like tetracheilostoma_run, but accepts a named, non-NUL-terminated source span.
 * Embedded NUL bytes are rejected instead of silently truncating the program. */
tetracheilostoma_status tetracheilostoma_run_source(const tetracheilostoma_config *config,
                                                        const char *name, const char *source,
                                                        size_t length);

#endif
