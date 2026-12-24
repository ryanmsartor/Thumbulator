// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_SESSION_H
#define THUMBULATOR_NATIVE_SESSION_H

#include "runtime.h"

typedef struct thumbulator_native_session thumbulator_native_session;

typedef struct {
    bool stop;
    uint32_t frequency_hz;
    uint32_t duration_ms;
} thumbulator_session_tone;

typedef enum {
    THUMBULATOR_SESSION_READY,
    THUMBULATOR_SESSION_RUNNING,
    THUMBULATOR_SESSION_FRAME,
    THUMBULATOR_SESSION_FINISHED
} thumbulator_session_state;

typedef enum {
    THUMBULATOR_SESSION_OK,
    THUMBULATOR_SESSION_INVALID_ARGUMENT,
    THUMBULATOR_SESSION_OUT_OF_MEMORY,
    THUMBULATOR_SESSION_WRONG_STATE,
    THUMBULATOR_SESSION_SYSTEM_ERROR
} thumbulator_session_status;

/* Calls on one session must be serialized by the host. The session owns copies
 * of name and source. A non-NULL output is cleared on failure.
 * Only trusted scripts may be executed. */
thumbulator_session_status thumbulator_session_create(const char *name, const char *source, size_t length,
                                                      thumbulator_native_session **session);
/* Like create, also copying the optional 5x7 default font. */
thumbulator_session_status thumbulator_session_create_with_font(const char *name, const char *source, size_t length,
                                                                const uint8_t *font, size_t font_length,
                                                                thumbulator_native_session **session);
/* Like create_with_font, also copying path-to-font mappings and their contents. */
thumbulator_session_status thumbulator_session_create_with_fonts(const char *name, const char *source, size_t length,
                                                                 const uint8_t *font, size_t font_length,
                                                                 const thumbulator_native_font *fonts,
                                                                 size_t font_count,
                                                                 thumbulator_native_session **session);
/* result is meaningful only in the FINISHED state. */
thumbulator_session_status thumbulator_session_state_get(thumbulator_native_session *session,
                                                         thumbulator_session_state *state,
                                                         thumbulator_native_status *result);
thumbulator_session_status thumbulator_session_resume(thumbulator_native_session *session, uint32_t buttons);
thumbulator_session_status thumbulator_session_take_frame(thumbulator_native_session *session,
                                                          thumby_framebuffer *frame);
/* Take the oldest pending tone; available is false when the queue is empty.
 * The bounded queue fails the script rather than silently dropping tones. */
thumbulator_session_status thumbulator_session_take_tone(thumbulator_native_session *session,
                                                         thumbulator_session_tone *tone, bool *available);
/* Stop is cooperative; a script that catches interrupts or blocks in native
 * code may never finish. Destroy succeeds only after FINISHED. */
thumbulator_session_status thumbulator_session_stop(thumbulator_native_session *session);
thumbulator_session_status thumbulator_session_destroy(thumbulator_native_session *session);

#endif
