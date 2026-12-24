// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef THUMBULATOR_NATIVE_PROCESS_SESSION_H
#define THUMBULATOR_NATIVE_PROCESS_SESSION_H

#include "process_child.h"
#include "process_transport.h"
#include "runtime.h"

typedef enum {
    THUMBULATOR_PROCESS_STARTING,
    THUMBULATOR_PROCESS_READY,
    THUMBULATOR_PROCESS_RUNNING,
    THUMBULATOR_PROCESS_FRAME_READY,
    THUMBULATOR_PROCESS_FINISHED,
    THUMBULATOR_PROCESS_STOPPING,
    THUMBULATOR_PROCESS_FAILED
} thumbulator_process_state;

typedef struct thumbulator_process_session thumbulator_process_session;

/* Returns errno or zero. Once a child exists, create returns it even if later
 * setup failed; pump reports that error and the caller must stop/reap/close.
 * The worker executable and scripts must be trusted; this is not a sandbox.
 * On failure before spawning, a non-NULL out is cleared. Calls must be serialized. */
int thumbulator_process_session_create(const char *worker, const thumbulator_process_start *start,
                                       thumbulator_process_session **out);
thumbulator_process_state thumbulator_process_session_state(const thumbulator_process_session *session);
/* Nonblocking; returns at most one frame, tone, or finish event. */
int thumbulator_process_session_pump(thumbulator_process_session *session,
                                    thumbulator_process_event *event, bool *available);
int thumbulator_process_session_resume(thumbulator_process_session *session, uint32_t buttons);
int thumbulator_process_session_stop(thumbulator_process_session *session);
int thumbulator_process_session_reap(thumbulator_process_session *session, bool *done, int *wait_status);
/* Blocking, potentially unbounded. Only call after stop or natural exit. */
int thumbulator_process_session_wait(thumbulator_process_session *session, int *wait_status);
int thumbulator_process_session_wait_timeout(thumbulator_process_session *session, unsigned timeout_ms,
                                             int *wait_status);
/* Requires a reaped child. ECHILD from stop/reap/wait also permits close. */
int thumbulator_process_session_close(thumbulator_process_session *session);
/* For final frontend teardown after bounded wait failure: sends SIGKILL if
 * needed, closes parent resources, and may leave the child for host reaping. */
int thumbulator_process_session_abandon(thumbulator_process_session *session);

#endif
