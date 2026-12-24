// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_SESSION_H
#define TETRACHEILOSTOMA_SESSION_H

#include "runtime.h"

typedef struct tetracheilostoma_session tetracheilostoma_session;

typedef struct {
    bool stop;
    uint32_t frequency_hz;
    uint32_t duration_ms;
} tetracheilostoma_session_tone;

typedef enum {
    TETRACHEILOSTOMA_SESSION_READY,
    TETRACHEILOSTOMA_SESSION_RUNNING,
    TETRACHEILOSTOMA_SESSION_FRAME,
    TETRACHEILOSTOMA_SESSION_FINISHED
} tetracheilostoma_session_state;

typedef enum {
    TETRACHEILOSTOMA_SESSION_OK,
    TETRACHEILOSTOMA_SESSION_INVALID_ARGUMENT,
    TETRACHEILOSTOMA_SESSION_OUT_OF_MEMORY,
    TETRACHEILOSTOMA_SESSION_WRONG_STATE,
    TETRACHEILOSTOMA_SESSION_SYSTEM_ERROR
} tetracheilostoma_session_status;

/* Calls on one session must be serialized by the host. The session owns copies
 * of name and source. A non-NULL output is cleared on failure.
 * Only trusted scripts may be executed. */
tetracheilostoma_session_status tetracheilostoma_session_create(const char *name, const char *source, size_t length,
                                                      tetracheilostoma_session **session);
/* Like create, also copying the optional 5x7 default font. */
tetracheilostoma_session_status tetracheilostoma_session_create_with_font(const char *name, const char *source, size_t length,
                                                                const uint8_t *font, size_t font_length,
                                                                tetracheilostoma_session **session);
/* Like create_with_font, also copying path-to-font mappings and their contents. */
tetracheilostoma_session_status tetracheilostoma_session_create_with_fonts(const char *name, const char *source, size_t length,
                                                                 const uint8_t *font, size_t font_length,
                                                                 const tetracheilostoma_font *fonts,
                                                                 size_t font_count,
                                                                 tetracheilostoma_session **session);
/* result is meaningful only in the FINISHED state. */
tetracheilostoma_session_status tetracheilostoma_session_state_get(tetracheilostoma_session *session,
                                                         tetracheilostoma_session_state *state,
                                                         tetracheilostoma_status *result);
tetracheilostoma_session_status tetracheilostoma_session_resume(tetracheilostoma_session *session, uint32_t buttons);
tetracheilostoma_session_status tetracheilostoma_session_take_frame(tetracheilostoma_session *session,
                                                          thumby_framebuffer *frame);
/* Take the oldest pending tone; available is false when the queue is empty.
 * The bounded queue fails the script rather than silently dropping tones. */
tetracheilostoma_session_status tetracheilostoma_session_take_tone(tetracheilostoma_session *session,
                                                         tetracheilostoma_session_tone *tone, bool *available);
/* Stop is cooperative; a script that catches interrupts or blocks in native
 * code may never finish. Destroy succeeds only after FINISHED. */
tetracheilostoma_session_status tetracheilostoma_session_stop(tetracheilostoma_session *session);
tetracheilostoma_session_status tetracheilostoma_session_destroy(tetracheilostoma_session *session);

#endif
