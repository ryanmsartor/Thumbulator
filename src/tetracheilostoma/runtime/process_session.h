// Copyright (c) Ry
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef TETRACHEILOSTOMA_PROCESS_SESSION_H
#define TETRACHEILOSTOMA_PROCESS_SESSION_H

#include "process_child.h"
#include "process_transport.h"
#include "runtime.h"

typedef enum {
    TETRACHEILOSTOMA_PROCESS_STARTING,
    TETRACHEILOSTOMA_PROCESS_READY,
    TETRACHEILOSTOMA_PROCESS_RUNNING,
    TETRACHEILOSTOMA_PROCESS_FRAME_READY,
    TETRACHEILOSTOMA_PROCESS_FINISHED,
    TETRACHEILOSTOMA_PROCESS_STOPPING,
    TETRACHEILOSTOMA_PROCESS_FAILED
} tetracheilostoma_process_state;

typedef struct tetracheilostoma_process_session tetracheilostoma_process_session;

/* Returns errno or zero. Once a child exists, create returns it even if later
 * setup failed; pump reports that error and the caller must stop/reap/close.
 * The worker executable and scripts must be trusted; this is not a sandbox.
 * On failure before spawning, a non-NULL out is cleared. Calls must be serialized. */
int tetracheilostoma_process_session_create_with_saves(const char *worker, const tetracheilostoma_process_start *start,
                                                  const char *save_root, tetracheilostoma_process_session **out);
int tetracheilostoma_process_session_create(const char *worker, const tetracheilostoma_process_start *start,
                                       tetracheilostoma_process_session **out);
tetracheilostoma_process_state tetracheilostoma_process_session_state(const tetracheilostoma_process_session *session);
/* Nonblocking; returns at most one frame, tone, or finish event. */
int tetracheilostoma_process_session_pump(tetracheilostoma_process_session *session,
                                    tetracheilostoma_process_event *event, bool *available);
int tetracheilostoma_process_session_resume(tetracheilostoma_process_session *session, uint32_t buttons);
int tetracheilostoma_process_session_resume_at_rate(tetracheilostoma_process_session *session, uint32_t buttons,
                                                    uint32_t clock_rate);
/* Update the latest sampled input and rate, including while the worker runs. */
int tetracheilostoma_process_session_set_control(tetracheilostoma_process_session *session,
                                                uint32_t buttons, uint32_t clock_rate);
int tetracheilostoma_process_session_link_receive(tetracheilostoma_process_session *session,
                                                  const void *data, size_t length);
int tetracheilostoma_process_session_link_status(tetracheilostoma_process_session *session,
                                                 bool connected);
size_t tetracheilostoma_process_session_replay_size(
    const tetracheilostoma_process_session *session);
bool tetracheilostoma_process_session_replay_write(
    tetracheilostoma_process_session *session, void *data, size_t size);
bool tetracheilostoma_process_session_replay_restore(
    tetracheilostoma_process_session *session, const void *data, size_t size);
bool tetracheilostoma_process_session_replay_next(
    tetracheilostoma_process_session *session, uint32_t *buttons,
    uint32_t *clock_rate, bool *available);
bool tetracheilostoma_process_session_replay_exhausted(
    const tetracheilostoma_process_session *session);
uint64_t tetracheilostoma_process_session_replay_framebuffer_hash(
    const tetracheilostoma_process_session *session);
uint64_t tetracheilostoma_process_session_replay_audio_hash(
    const tetracheilostoma_process_session *session);
void tetracheilostoma_process_session_replay_finish(
    tetracheilostoma_process_session *session);
void tetracheilostoma_process_session_replay_set_hashes(
    tetracheilostoma_process_session *session, uint64_t framebuffer_hash,
    uint64_t audio_hash);
bool tetracheilostoma_process_session_checkpoint_capture(
    tetracheilostoma_process_session *session, uint8_t **data, size_t *length);
bool tetracheilostoma_process_session_checkpoint_restore(
    tetracheilostoma_process_session *session, const uint8_t *data, size_t length);
bool tetracheilostoma_process_session_replay_storage_matches(
    tetracheilostoma_process_session *session);
int tetracheilostoma_process_session_stop(tetracheilostoma_process_session *session);
int tetracheilostoma_process_session_reap(tetracheilostoma_process_session *session, bool *done, int *wait_status);
/* Blocking, potentially unbounded. Only call after stop or natural exit. */
int tetracheilostoma_process_session_wait(tetracheilostoma_process_session *session, int *wait_status);
int tetracheilostoma_process_session_wait_timeout(tetracheilostoma_process_session *session, unsigned timeout_ms,
                                             int *wait_status);
/* Requires a reaped child. ECHILD from stop/reap/wait also permits close. */
int tetracheilostoma_process_session_close(tetracheilostoma_process_session *session);
/* For final frontend teardown after bounded wait failure: sends SIGKILL if
 * needed, closes parent resources, and may leave the child for host reaping. */
int tetracheilostoma_process_session_abandon(tetracheilostoma_process_session *session);

#endif
